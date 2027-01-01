// imported files and the importer which writes them, in temporary folders. None of it needs a GPU
#include "Importer/AssetImport.h"
#include "Importer/ContentLock.h"
#include "Importer/ImportState.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Assets/AssetReference.h"
#include "Assets/AudioFile.h"
#include "Assets/DataFile.h"
#include "Assets/ModelContent.h"
#include "Assets/TextureFile.h"
#include "Error/ErrorHandler.h"
#include "Serialization/ObjectWriter.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "Importer/ModelReader.h"
#include "Importer/TextureProcessor.h"

#include <doctest/doctest.h>

#include <DirectXTex.h>
#include <wincodec.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
	// saved under the name of the models
	struct EmptyModel
	{
		std::uint32_t unused = 0;
	};

	void Describe(TypeBuilder<EmptyModel>& type)
	{
		type.SetName("Model");
		type.Field("unused", &EmptyModel::unused);
	}

	struct Wave
	{
		int enemies = 1;
	};

	void Describe(TypeBuilder<Wave>& type)
	{
		type.SetName("TestWave");
		type.Field("enemies", &Wave::enemies).SetLimits(0.0, 100.0);
	}

	namespace fs = std::filesystem;

	struct TemporaryProject
	{
		fs::path root;
		fs::path content;
		AssetImport::Options options;
		std::vector<std::string> lines;

		TemporaryProject()
		{
			static unsigned int counter = 0;

			root = fs::temp_directory_path() /
				("TeleiosImporter_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));
			content = root / "Build" / "Content";

			fs::create_directories(root / "Assets");

			options.root = root;
			options.contentFolder = content;
			options.log = [this](const std::string& line) { lines.push_back(line); };
		}

		~TemporaryProject()
		{
			std::error_code error;
			fs::remove_all(root, error);
		}

		// a model of the repository, in Assets/<name>/
		std::string CopyModel(const std::string& name)
		{
			fs::copy("../../Assets/Models/glTF/" + name + "/glTF", root / "Assets" / name);

			return "Assets/" + name + "/" + name + ".gltf";
		}

		AssetList GetList() const
		{
			return AssetList::Load(root / AssetImport::listPath);
		}

		fs::path GetImported(const std::string& path, AssetType type, const AssetSettings& settings = {}) const
		{
			const AssetLibrary library(content);
			const AssetInfo* info = library.GetInfo(library.Find(path, type, settings));

			return info == nullptr ? fs::path() : content / info->fileName;
		}

		bool HasError(const std::string& first, const std::string& second, const AssetImport::Result& result) const
		{
			return std::ranges::any_of(result.errors, [&](const std::string& error)
				{
					return error.find(first) != std::string::npos && error.find(second) != std::string::npos;
				});
		}
	};

	std::vector<std::byte> ReadBytes(const fs::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		const std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
		const auto bytes = std::as_bytes(std::span(text));

		return { bytes.begin(), bytes.end() };
	}

	void WriteBytes(const fs::path& path, std::span<const std::byte> bytes)
	{
		std::ofstream(path, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}

	// moves the write time, as the clock of files may not have moved since the last write
	void Touch(const fs::path& path)
	{
		fs::last_write_time(path, fs::last_write_time(path) + std::chrono::seconds(5));
	}

	// changes one byte and keeps the size
	void ChangeByte(const fs::path& path, size_t fromEnd)
	{
		std::vector<std::byte> bytes = ReadBytes(path);
		REQUIRE(bytes.size() > fromEnd);

		bytes[bytes.size() - 1 - fromEnd] ^= std::byte{ 1 };
		WriteBytes(path, bytes);
		Touch(path);
	}

	void WriteImage(const fs::path& path, uint8_t shade, size_t size = 16)
	{
		const ComScope com;

		DirectX::ScratchImage image;
		REQUIRE(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, size, size, 1, 1)));

		for (size_t i = 0; i < image.GetPixelsSize(); i++)
			image.GetPixels()[i] = i % 4 == 3 ? uint8_t{ 255 } : static_cast<uint8_t>(shade + i);

		REQUIRE(SUCCEEDED(DirectX::SaveToWICFile(*image.GetImage(0, 0, 0), DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), path.c_str())));
	}

	template<class T>
	bool IsSameBytes(const std::vector<T>& a, const std::vector<T>& b)
	{
		return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
	}

	template<class T>
	bool IsSameValue(const T& a, const T& b)
	{
		return std::memcmp(&a, &b, sizeof(T)) == 0;
	}

	template<class T>
	void CheckKeys(const AnimationKeys<T>& a, const AnimationKeys<T>& b)
	{
		CHECK(a.interpolation == b.interpolation);
		CHECK(IsSameBytes(a.times, b.times));
		CHECK(IsSameBytes(a.values, b.values));
		CHECK(IsSameBytes(a.inTangents, b.inTangents));
		CHECK(IsSameBytes(a.outTangents, b.outTangents));
	}

	void CheckProperties(const MaterialProperties::MaterialProperties& a, const MaterialProperties::MaterialProperties& b)
	{
		CHECK(a.hasAnyMap == b.hasAnyMap);
		CHECK(a.hasAlbedoMap == b.hasAlbedoMap);
		CHECK(a.hasNormalMap == b.hasNormalMap);
		CHECK(a.hasSpecularMap == b.hasSpecularMap);
		CHECK(a.hasGlosinessMap == b.hasGlosinessMap);
		CHECK(a.hasMetalnessMap == b.hasMetalnessMap);
		CHECK(a.hasRoughnessMap == b.hasRoughnessMap);
		CHECK(a.hasAmbientMap == b.hasAmbientMap);
		CHECK(a.materialWorkflow == b.materialWorkflow);
		CHECK(a.albedoMapPath == b.albedoMapPath);
		CHECK(a.normalMapPath == b.normalMapPath);
		CHECK(a.specularMetalnessMapPath == b.specularMetalnessMapPath);
		CHECK(a.glosinessRoughnessMapPath == b.glosinessRoughnessMapPath);
		CHECK(a.ambientMapPath == b.ambientMapPath);
		CHECK(IsSameValue(a.albedo, b.albedo));
		CHECK(IsSameValue(a.ambient, b.ambient));
		CHECK(IsSameValue(a.specularColor, b.specularColor));
		CHECK(IsSameValue(a.reflective, b.reflective));
		CHECK(a.specularOneChannelOnly == b.specularOneChannelOnly);
		CHECK(a.ignoreDiffseAlpha == b.ignoreDiffseAlpha);
		CHECK(a.twoSided == b.twoSided);
		CHECK(a.isTransparent == b.isTransparent);
		CHECK(a.roughnessMetalnessInOneTexture == b.roughnessMetalnessInOneTexture);
		CHECK(a.renderTexture == b.renderTexture);
		CHECK(a.isUnlit == b.isUnlit);
		CHECK(a.isTextureMirrored == b.isTextureMirrored);
		CHECK(a.specular == b.specular);
		CHECK(a.glosiness == b.glosiness);
		CHECK(a.metalness == b.metalness);
		CHECK(a.roughness == b.roughness);
		CHECK(a.opacity == b.opacity);
	}

	void CheckModels(const ModelData& a, const ModelData& b)
	{
		REQUIRE(a.meshes.size() == b.meshes.size());

		for (size_t i = 0; i < a.meshes.size(); i++)
		{
			const MeshData& x = a.meshes[i];
			const MeshData& y = b.meshes[i];

			CHECK(x.name == y.name);
			CHECK(x.material == y.material);
			CHECK(IsSameBytes(x.positions, y.positions));
			CHECK(IsSameBytes(x.normals, y.normals));
			CHECK(IsSameBytes(x.tangents, y.tangents));
			CHECK(IsSameBytes(x.bitangents, y.bitangents));
			CHECK(IsSameBytes(x.textureCoords, y.textureCoords));
			CHECK(IsSameBytes(x.colors, y.colors));
			CHECK(IsSameBytes(x.indices, y.indices));
		}

		REQUIRE(a.materials.size() == b.materials.size());

		for (size_t i = 0; i < a.materials.size(); i++)
		{
			CHECK(a.materials[i].name == b.materials[i].name);
			CheckProperties(a.materials[i].properties, b.materials[i].properties);
		}

		REQUIRE(a.nodes.size() == b.nodes.size());

		for (size_t i = 0; i < a.nodes.size(); i++)
		{
			CHECK(a.nodes[i].name == b.nodes[i].name);
			CHECK(a.nodes[i].parent == b.nodes[i].parent);
			CHECK(IsSameValue(a.nodes[i].transform, b.nodes[i].transform));
			CHECK(a.nodes[i].meshes == b.nodes[i].meshes);
		}

		CHECK(IsSameBytes(a.pointLights, b.pointLights));
		CHECK(IsSameBytes(a.cameras, b.cameras));

		REQUIRE((a.animations != nullptr) == (b.animations != nullptr));

		if (a.animations)
		{
			CHECK(a.animations->scale == b.animations->scale);

			const std::vector<Joint>& joints = a.animations->skeleton.GetJoints();
			REQUIRE(joints.size() == b.animations->skeleton.GetJointCount());

			for (size_t i = 0; i < joints.size(); i++)
			{
				const Joint& other = b.animations->skeleton.GetJoints()[i];

				CHECK(joints[i].name == other.name);
				CHECK(joints[i].parent == other.parent);
				CHECK(IsSameValue(joints[i].bindTransform, other.bindTransform));
			}

			REQUIRE(a.animations->clips.size() == b.animations->clips.size());

			for (size_t i = 0; i < a.animations->clips.size(); i++)
			{
				const AnimationClip& x = a.animations->clips[i];
				const AnimationClip& y = b.animations->clips[i];

				CHECK(x.name == y.name);
				CHECK(x.duration == y.duration);
				REQUIRE(x.tracks.size() == y.tracks.size());

				for (size_t track = 0; track < x.tracks.size(); track++)
				{
					CHECK(x.tracks[track].joint == y.tracks[track].joint);
					CheckKeys(x.tracks[track].positions, y.tracks[track].positions);
					CheckKeys(x.tracks[track].rotations, y.tracks[track].rotations);
					CheckKeys(x.tracks[track].scales, y.tracks[track].scales);
				}
			}
		}

		REQUIRE(a.skins.size() == b.skins.size());

		for (const auto& [node, skin] : a.skins)
		{
			REQUIRE(b.skins.contains(node));
			const SkinData& other = b.skins.at(node);

			CHECK(IsSameBytes(skin.palette, other.palette));
			REQUIRE(skin.jointBounds.size() == other.jointBounds.size());

			for (size_t i = 0; i < skin.jointBounds.size(); i++)
			{
				CHECK(IsSameValue(skin.jointBounds[i].min, other.jointBounds[i].min));
				CHECK(IsSameValue(skin.jointBounds[i].max, other.jointBounds[i].max));
			}

			REQUIRE(skin.meshes.size() == other.meshes.size());

			for (size_t i = 0; i < skin.meshes.size(); i++)
				CHECK(IsSameBytes(skin.meshes[i], other.meshes[i]));
		}
	}

	// cut at many places and with changed bytes. Reading either works or throws an engine exception
	template<class Read>
	void CheckDamaged(const std::vector<std::byte>& content, Read read)
	{
		const auto tryRead = [&read](std::span<const std::byte> data)
			{
				try
				{
					read(data);
					return true;
				}
				catch (const ErrorHandler::Exception&)
				{
					return false;
				}
			};

		REQUIRE(tryRead(content));

		const size_t step = content.size() / 97 + 1;

		for (size_t size = 0; size < content.size(); size += size < 64 ? 1 : step)
			CHECK_FALSE(tryRead(std::span(content).first(size)));

		std::vector<std::byte> damaged = content;

		for (size_t i = 0; i < content.size(); i += i < 256 ? 1 : step)
			for (const std::byte value : { std::byte{ 0 }, std::byte{ 0xFF }, content[i] ^ std::byte{ 1 } })
			{
				damaged[i] = value;
				(void)tryRead(damaged);
				damaged[i] = content[i];
			}
	}

	ModelData ReadModel(const std::string& name)
	{
		return ModelReader::Read(fs::absolute("../../Assets/Models/glTF/" + name + "/glTF/" + name + ".gltf").string());
	}
}

TEST_SUITE("Importer")
{
	TEST_CASE("Model content keeps every field")
	{
		// static, skinned and with cubic splines
		for (const char* name : { "DamagedHelmet", "Fox", "CesiumMan", "InterpolationTest", "RecursiveSkeletons" })
		{
			CAPTURE(name);

			ModelData model = ReadModel(name);

			// lights, cameras and the rare properties are in none of these files
			model.pointLights.push_back({ { 1.0f, 2.0f, 3.0f }, { 4.0f, 5.0f, 6.0f } });
			model.cameras.push_back({ { 1.0f, 2.0f, 3.0f }, { 4.0f, 5.0f, 6.0f }, 7.0f, 8.0f, 9.0f, 10.0f });
			model.materials.front().properties.isUnlit = true;
			model.materials.front().properties.isTextureMirrored = true;
			model.materials.front().properties.specularColor = { 0.25f, 0.5f, 0.75f };
			model.meshes.front().colors.assign(model.meshes.front().positions.size(), { 0.1f, 0.2f, 0.3f, 0.4f });

			const std::vector<std::byte> content = ModelContent::Write(model);

			CheckModels(model, ModelContent::Read(content));
		}
	}

	TEST_CASE("Damaged model content throws")
	{
		for (const char* name : { "BoxTextured", "SimpleSkin" })
		{
			CAPTURE(name);
			CheckDamaged(ModelContent::Write(ReadModel(name)), [](std::span<const std::byte> data) { (void)ModelContent::Read(data); });
		}
	}

	TEST_CASE("A model without nodes is refused, also when it is read")
	{
		ModelData model = ReadModel("BoxTextured");
		model.nodes.clear();
		CHECK_THROWS(ModelContent::Write(model));

		// a file which has none of the fields of a model, so also no nodes
		ObjectWriter writer;
		writer.Write(EmptyModel{});

		std::string message;

		try
		{
			(void)ModelContent::Read(writer.Finish());
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			message = exception.GetErrorString();
		}

		CHECK(message.find("without nodes") != std::string::npos);
	}

	TEST_CASE("Models which can't be saved throw")
	{
		ModelData model = ReadModel("BoxTextured");

		ModelData outOfRange = model;
		outOfRange.meshes.front().indices.front() = 100000;
		CHECK_THROWS(ModelContent::Write(outOfRange));

		// only the pointer is looked at
		model.materials.front().properties.renderTexture = std::shared_ptr<RenderTexture>(std::shared_ptr<int>(), reinterpret_cast<RenderTexture*>(&model));
		CHECK_THROWS(ModelContent::Write(model));
	}

	TEST_CASE("Texture content keeps every field and damaged content throws")
	{
		DirectX::ScratchImage image;
		REQUIRE(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_BC1_UNORM_SRGB, 16, 16, 1, 5)));
		std::memset(image.GetPixels(), 0x5A, image.GetPixelsSize());

		DirectX::Blob dds;
		REQUIRE(SUCCEEDED(DirectX::SaveToDDSMemory(image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::DDS_FLAGS_FORCE_DX10_EXT, dds)));

		const std::byte* begin = static_cast<const std::byte*>(static_cast<const void*>(dds.GetBufferPointer()));

		TextureContent texture;
		texture.format = DXGI_FORMAT_BC1_UNORM_SRGB;
		texture.originalFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		texture.isAlphaOpaque = true;
		texture.dds.assign(begin, begin + dds.GetBufferSize());

		const std::vector<std::byte> content = TextureFile::Write(texture);
		const TextureContent read = TextureFile::Read(content);

		CHECK(read.format == texture.format);
		CHECK(read.originalFormat == texture.originalFormat);
		CHECK(read.isAlphaOpaque == texture.isAlphaOpaque);
		CHECK(read.dds == texture.dds);

		CheckDamaged(content, [](std::span<const std::byte> data) { (void)TextureFile::Read(data); });
	}

	TEST_CASE("Settings of textures")
	{
		const TextureSettings color = TextureFile::GetSettings({});
		CHECK(color.srgb);
		CHECK(color.alphaMatters);
		CHECK(color.mips);
		CHECK(color.compression);

		const AssetSettings all = { { "usage", "data" }, { "mips", "no" }, { "compression", "no" } };
		const TextureSettings data = TextureFile::GetSettings(all);
		CHECK_FALSE(data.srgb);
		CHECK_FALSE(data.alphaMatters);
		CHECK_FALSE(data.mips);
		CHECK_FALSE(data.compression);

		CHECK(TextureFile::MakeAssetSettings(data) == all);
		CHECK(TextureFile::MakeAssetSettings(color).empty());

		CHECK_THROWS(TextureFile::GetSettings({ { "usage", "color" } }));
		CHECK_THROWS(TextureFile::GetSettings({ { "size", "2" } }));
	}

	TEST_CASE("Only what changed is imported")
	{
		TemporaryProject project;

		const std::string model = project.CopyModel("BoxTextured");
		const std::string texture = "Assets/BoxTextured/CesiumLogoFlat.png";
		const fs::path binary = project.root / "Assets" / "BoxTextured" / "BoxTextured0.bin";

		CHECK(AssetImport::Add(project.options, model));
		CHECK_FALSE(AssetImport::Add(project.options, model));

		AssetImport::Result result = AssetImport::Import(project.options);
		REQUIRE(result.errors.empty());
		CHECK(result.imported == 2);

		// the texture of the model is in the list and in the library, which can read both
		REQUIRE(project.GetList().Find(texture, AssetType::Texture) != nullptr);
		{
			const AssetLibrary library(project.content);
			(void)ModelContent::Read(library.Load(library.Find(model, AssetType::Model), AssetType::Model, ModelContent::version));

			const TextureContent content = TextureFile::Read(library.Load(library.Find(texture, AssetType::Texture), AssetType::Texture, TextureFile::version));
			CHECK(DirectX::IsSRGB(content.format));
		}

		const fs::path listFile = project.root / AssetImport::listPath;
		const auto listTime = fs::last_write_time(listFile);
		const auto indexTime = fs::last_write_time(project.content / AssetIndex::fileName);
		const auto stateTime = fs::last_write_time(project.content / ImportState::fileName);

		const auto run = [&project](size_t imported)
			{
				const AssetImport::Result result = AssetImport::Import(project.options);

				CHECK(result.errors.empty());
				CHECK(result.imported == imported);
			};

		run(0);
		CHECK(fs::last_write_time(listFile) == listTime);
		CHECK(fs::last_write_time(project.content / AssetIndex::fileName) == indexTime);
		CHECK(fs::last_write_time(project.content / ImportState::fileName) == stateTime);

		// touched only
		Touch(project.root / texture);
		Touch(binary);
		run(0);

		// changed dependency, then changed source
		ChangeByte(binary, 0);
		run(1);

		WriteImage(project.root / texture, 40);
		run(1);

		// changed settings
		{
			AssetList list = project.GetList();
			AssetListEntry entry = *list.Find(texture, AssetType::Texture);
			list.Remove(entry.id);
			entry.settings = { { "mips", "no" } };
			list.Add(entry);
			list.Save(listFile);
		}

		// the model adds its texture without settings again
		result = AssetImport::Import(project.options);
		CHECK(result.errors.empty());
		CHECK(result.imported == 2);
		CHECK(project.GetList().GetEntries().size() == 3);

		// damaged imported file, deleted state and deleted index
		ChangeByte(project.GetImported(model, AssetType::Model), 0);
		run(1);

		fs::remove(project.content / ImportState::fileName);
		run(3);

		WriteBytes(project.content / AssetIndex::fileName, {});
		run(3);

		fs::remove(project.GetImported(model, AssetType::Model));
		run(1);

		project.options.force = true;
		run(3);
	}

	TEST_CASE("Sources which are gone and foreign files")
	{
		TemporaryProject project;

		WriteImage(project.root / "Assets" / "first.png", 1);
		WriteImage(project.root / "Assets" / "second.png", 2);
		AssetImport::Add(project.options, "Assets/first.png");
		AssetImport::Add(project.options, "Assets/second.png");
		REQUIRE(AssetImport::Import(project.options).errors.empty());

		const fs::path removed = project.GetImported("Assets/first.png", AssetType::Texture);
		const fs::path leftover = project.content / "00000000000000a1.asset";
		const std::vector<fs::path> foreign = { project.content / "notes.txt", project.content / "0000000000000XYZ.asset", project.content / "00000000000000a1.assets" };

		for (const fs::path& path : foreign)
			WriteBytes(path, {});

		WriteBytes(leftover, {});
		fs::remove(project.root / "Assets" / "first.png");

		const AssetImport::Result result = AssetImport::Import(project.options);
		CHECK(result.errors.empty());
		CHECK(result.removed == 1);
		CHECK(result.imported == 0);
		CHECK(project.GetList().GetEntries().size() == 1);
		CHECK(std::ranges::any_of(project.lines, [](const std::string& line) { return line.starts_with("removed") && line.find("first.png") != std::string::npos; }));

		CHECK_FALSE(fs::exists(removed));
		CHECK_FALSE(fs::exists(leftover));

		for (const fs::path& path : foreign)
			CHECK(fs::exists(path));

		CHECK(AssetLibrary(project.content).Find("Assets/first.png", AssetType::Texture) == AssetId());
	}

	TEST_CASE("Without any of the listed files the list is not changed")
	{
		TemporaryProject project;

		WriteImage(project.root / "Assets" / "first.png", 1);
		WriteImage(project.root / "Assets" / "second.png", 2);
		AssetImport::Add(project.options, "Assets/first.png");
		AssetImport::Add(project.options, "Assets/second.png");
		REQUIRE(AssetImport::Import(project.options).errors.empty());

		const std::vector<std::byte> list = ReadBytes(project.root / AssetImport::listPath);

		fs::remove(project.root / "Assets" / "first.png");
		fs::remove(project.root / "Assets" / "second.png");

		CHECK_THROWS(AssetImport::Import(project.options));
		CHECK(ReadBytes(project.root / AssetImport::listPath) == list);
		CHECK(AssetLibrary(project.content).Find("Assets/first.png", AssetType::Texture).IsValid());
	}

	TEST_CASE("Missing textures and broken files")
	{
		TemporaryProject project;

		const std::string model = project.CopyModel("BoxTextured");
		const fs::path texture = project.root / "Assets" / "BoxTextured" / "CesiumLogoFlat.png";
		const std::vector<std::byte> textureBytes = ReadBytes(texture);
		fs::remove(texture);

		WriteImage(project.root / "Assets" / "good.png", 1);
		WriteImage(project.root / "Assets" / "broken.png", 2);
		AssetImport::Add(project.options, model);
		AssetImport::Add(project.options, "Assets/good.png");
		AssetImport::Add(project.options, "Assets/broken.png");
		WriteBytes(project.root / "Assets" / "broken.png", std::span(textureBytes).first(20));

		AssetImport::Result result = AssetImport::Import(project.options);
		CHECK(result.imported == 2);
		CHECK(result.errors.size() == 2);
		CHECK(project.HasError("BoxTextured.gltf", "CesiumLogoFlat.png", result));
		CHECK(project.HasError("broken.png", "", result));

		CHECK(fs::exists(project.GetImported(model, AssetType::Model)));
		CHECK(fs::exists(project.GetImported("Assets/good.png", AssetType::Texture)));
		CHECK(project.GetImported("Assets/broken.png", AssetType::Texture).empty());

		// the missing texture stays an error while the model doesn't change
		result = AssetImport::Import(project.options);
		CHECK(result.imported == 0);
		CHECK(project.HasError("BoxTextured.gltf", "is missing", result));

		WriteBytes(texture, textureBytes);
		WriteImage(project.root / "Assets" / "broken.png", 3);
		result = AssetImport::Import(project.options);
		CHECK(result.errors.empty());
		CHECK(result.imported == 2);

		// an older imported file stays while its source is broken
		const fs::path imported = project.GetImported("Assets/good.png", AssetType::Texture);
		const std::vector<std::byte> oldContent = ReadBytes(imported);
		WriteBytes(project.root / "Assets" / "good.png", std::span(textureBytes).first(20));

		for (int i = 0; i < 2; i++)
		{
			result = AssetImport::Import(project.options);
			CHECK(result.errors.size() == 1);
			CHECK(project.GetImported("Assets/good.png", AssetType::Texture) == imported);
			CHECK(ReadBytes(imported) == oldContent);
		}
	}

	TEST_CASE("An OBJ model keeps its shape")
	{
		TemporaryProject project;

		// walls without floor and a roof, whose top is off the middle so that a mirrored one shows
		const std::string materials = "newmtl wall\nKd 0.8 0.7 0.6\nnewmtl roof\nKd 0.7 0.1 0.1\n";
		const std::string model =
			"mtllib house.mtl\n"
			"v -1 0 -1\nv 1 0 -1\nv 1 0 1\nv -1 0 1\nv -1 1.5 -1\nv 1 1.5 -1\nv 1 1.5 1\nv -1 1.5 1\nv 0.5 2.5 0.25\n"
			"vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
			"o walls\nusemtl wall\nf 1/1 5/4 6/3 2/2\nf 2/1 6/4 7/3 3/2\nf 3/1 7/4 8/3 4/2\nf 4/1 8/4 5/3 1/2\n"
			"o roof\nusemtl roof\nf 5/1 9/3 6/2\nf 6/1 9/3 7/2\nf 7/1 9/3 8/2\nf 8/1 9/3 5/2\n";

		WriteBytes(project.root / "Assets" / "house.mtl", std::as_bytes(std::span(materials)));
		WriteBytes(project.root / "Assets" / "house.obj", std::as_bytes(std::span(model)));

		REQUIRE(AssetImport::Add(project.options, "Assets/house.obj"));
		REQUIRE(AssetImport::Import(project.options).errors.empty());

		const fs::path imported = project.GetImported("Assets/house.obj", AssetType::Model);
		const ModelData read = ModelContent::Read(AssetFile::Read(imported, AssetType::Model, ModelContent::version));

		size_t triangles = 0;
		size_t outwards = 0;
		float top = 0.0f;
		DirectX::XMFLOAT3 peak = {};
		DirectX::XMFLOAT3 low = { 10.0f, 10.0f, 10.0f };
		DirectX::XMFLOAT3 high = { -10.0f, -10.0f, -10.0f };

		for (const ModelNodeData& node : read.nodes)
			for (const std::uint32_t index : node.meshes)
			{
				const MeshData& mesh = read.meshes[index];

				CHECK(mesh.normals.size() == mesh.positions.size());
				CHECK(mesh.textureCoords.size() == mesh.positions.size());

				for (const DirectX::XMFLOAT3& position : mesh.positions)
				{
					low = { (std::min)(low.x, position.x), (std::min)(low.y, position.y), (std::min)(low.z, position.z) };
					high = { (std::max)(high.x, position.x), (std::max)(high.y, position.y), (std::max)(high.z, position.z) };

					if (position.y > top)
					{
						top = position.y;
						peak = position;
					}
				}

				for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
				{
					const DirectX::XMVECTOR a = DirectX::XMLoadFloat3(&mesh.positions[mesh.indices[i]]);
					const DirectX::XMVECTOR b = DirectX::XMLoadFloat3(&mesh.positions[mesh.indices[i + 1]]);
					const DirectX::XMVECTOR c = DirectX::XMLoadFloat3(&mesh.positions[mesh.indices[i + 2]]);

					const DirectX::XMVECTOR normal = DirectX::XMVector3Cross(DirectX::XMVectorSubtract(b, a), DirectX::XMVectorSubtract(c, a));
					const DirectX::XMVECTOR fromInside = DirectX::XMVectorSubtract(a, DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));

					triangles++;
					outwards += DirectX::XMVectorGetX(DirectX::XMVector3Dot(normal, fromInside)) > 0.0f;
				}
			}

		CHECK(read.materials.size() >= 2);
		CHECK(triangles == 12);
		CHECK(outwards == triangles);

		// z points the other way in the engine
		CHECK(peak.x == doctest::Approx(0.5f));
		CHECK(peak.y == doctest::Approx(2.5f));
		CHECK(peak.z == doctest::Approx(-0.25f));
		CHECK(low.x == doctest::Approx(-1.0f));
		CHECK(low.y == doctest::Approx(0.0f));
		CHECK(high.x == doctest::Approx(1.0f));
		CHECK(high.z == doctest::Approx(1.0f));
	}

	TEST_CASE("Usage of textures of models")
	{
		TemporaryProject project;

		const std::string model = project.CopyModel("DamagedHelmet");
		AssetImport::Add(project.options, model);

		REQUIRE(AssetImport::Import(project.options).errors.empty());

		const AssetList list = project.GetList();
		const AssetSettings data = { { "usage", "data" } };

		// the occlusion map is not read by ModelReader, and emissive ones neither
		CHECK(list.GetEntries().size() == 4);
		CHECK(list.Find("Assets/DamagedHelmet/Default_albedo.jpg", AssetType::Texture) != nullptr);

		for (const std::string name : { "Default_normal.jpg", "Default_metalRoughness.jpg" })
		{
			CAPTURE(name);
			CHECK(list.Find("Assets/DamagedHelmet/" + name, AssetType::Texture, data) != nullptr);
		}
	}

	TEST_CASE("One image as color and as data, and what can't be imported")
	{
		TemporaryProject project;

		const AssetSettings data = { { "usage", "data" } };

		WriteImage(project.root / "Assets" / "image.png", 1);
		CHECK(AssetImport::Add(project.options, "Assets/image.png"));
		CHECK(AssetImport::Add(project.options, "Assets/image.png", data));
		CHECK_THROWS(AssetImport::Add(project.options, "Assets/image.png", { { "usage", "other" } }));
		CHECK_THROWS(AssetImport::Add(project.options, "Assets/missing.png"));

		WriteBytes(project.root / "Assets" / "notes.txt", {});
		CHECK_THROWS(AssetImport::Add(project.options, "Assets/notes.txt"));

		REQUIRE(AssetImport::Import(project.options).errors.empty());

		const fs::path color = project.GetImported("Assets/image.png", AssetType::Texture);
		const fs::path linear = project.GetImported("Assets/image.png", AssetType::Texture, data);
		CHECK(color != linear);
		CHECK(DirectX::IsSRGB(TextureFile::Read(AssetFile::Read(color, AssetType::Texture, TextureFile::version)).format));
		CHECK_FALSE(DirectX::IsSRGB(TextureFile::Read(AssetFile::Read(linear, AssetType::Texture, TextureFile::version)).format));

		// a file which is no prefab
		WriteBytes(project.root / "Assets" / "level.prefab", {});
		CHECK(AssetImport::Add(project.options, "Assets/level.prefab"));

		const AssetImport::Result result = AssetImport::Import(project.options);
		CHECK(project.HasError("level.prefab", "", result));
	}

	TEST_CASE("A definition is imported, shared while it is held and released")
	{
		TemporaryProject project;
		const std::string path = "Assets/Waves/first.data";

		DataFile::Save(project.root / path, Wave{ 5 });
		CHECK_THROWS(AssetImport::Add(project.options, path, { { "usage", "data" } }));
		CHECK(AssetImport::Add(project.options, path));
		CHECK_FALSE(AssetImport::Add(project.options, path));

		AssetImport::Result result = AssetImport::Import(project.options);
		REQUIRE(result.errors.empty());
		CHECK(result.imported == 1);
		CHECK(AssetImport::Import(project.options).unchanged == 1);

		const AssetLibrary library(project.content);

		std::shared_ptr<const Wave> first = DataFile::Load<Wave>(library, path);
		CHECK(first->enemies == 5);

		const AssetId id = library.Require(path, AssetType::Data);
		CHECK(DataFile::Load<Wave>(library, id) == first);
		CHECK(first.use_count() == 1);

		// a held definition stays as it is, also after another import
		DataFile::Save(project.root / path, Wave{ 9 });
		Touch(project.root / path);
		REQUIRE(AssetImport::Import(project.options).imported == 1);

		const AssetLibrary reimported(project.content);
		CHECK(DataFile::Load<Wave>(reimported, id) == first);
		CHECK(first->enemies == 5);

		const std::weak_ptr<const Wave> released = first;
		first.reset();
		CHECK(released.expired());
		CHECK(DataFile::Load<Wave>(reimported, id)->enemies == 9);

		CHECK_THROWS(DataFile::Load<Wave>(library, AssetId(id.GetValue() + 1)));

		// out of its limits: imported, since only the game knows them, and refused by the load
		TypeDescription unlimited;
		{
			TypeBuilder<Wave> builder(unlimited);
			builder.SetName("TestWave");
			builder.Field("enemies", &Wave::enemies);
		}

		const Wave tooMany = { 500 };
		DataFile::Save(project.root / path, unlimited, &tooMany);
		Touch(project.root / path);
		REQUIRE(AssetImport::Import(project.options).errors.empty());
		CHECK_THROWS(DataFile::Load<Wave>(library, id));
	}

	TEST_CASE("A damaged definition fails its import and the others are imported")
	{
		TemporaryProject project;

		DataFile::Save(project.root / "Assets" / "good.data", Wave{ 2 });
		DataFile::Save(project.root / "Assets" / "broken.data", Wave{ 3 });
		DataFile::Save(project.root / "Assets" / "short.data", Wave{ 4 });
		WriteImage(project.root / "Assets" / "image.png", 1);

		for (const std::string name : { "good.data", "broken.data", "short.data", "image.png" })
			CHECK(AssetImport::Add(project.options, "Assets/" + name));

		ChangeByte(project.root / "Assets" / "broken.data", 0);

		// a whole container whose content ends too early
		const std::vector<std::byte> content = DataFile::Write(Wave{ 4 });
		AssetFile::Write(project.root / "Assets" / "short.data", AssetType::Data, DataFile::version, std::span(content).first(content.size() - 1));

		const AssetImport::Result result = AssetImport::Import(project.options);
		CHECK(result.errors.size() == 2);
		CHECK(result.imported == 2);
		CHECK(project.HasError("broken.data", "damaged", result));
		CHECK(project.HasError("short.data", "damaged", result));
		CHECK_FALSE(project.GetImported("Assets/good.data", AssetType::Data).empty());
		CHECK_FALSE(project.GetImported("Assets/image.png", AssetType::Texture).empty());
		CHECK(project.GetImported("Assets/broken.data", AssetType::Data).empty());
	}

	TEST_CASE("A reference follows its asset when the source is moved")
	{
		TemporaryProject project;
		const std::string oldPath = "Assets/old.data";
		const std::string newPath = "Assets/Moved/new.data";

		DataFile::Save(project.root / oldPath, Wave{ 6 });
		AssetImport::Add(project.options, oldPath);
		REQUIRE(AssetImport::Import(project.options).errors.empty());

		AssetReference<AssetType::Data> reference;
		{
			const AssetLibrary library(project.content);
			reference = AssetReference<AssetType::Data>::FromPath(library, oldPath);

			CHECK(reference.IsSet());
			CHECK(reference.GetPath(library) == oldPath);
			CHECK_THROWS(AssetReference<AssetType::Data>::FromPath(library, newPath));
			CHECK_THROWS(AssetReference<AssetType::Model>{ reference.id }.GetPath(library));
			CHECK_THROWS(AssetReference<AssetType::Data>{ reference.id + 1 }.GetPath(library));
		}

		fs::create_directories(project.root / "Assets" / "Moved");
		fs::rename(project.root / oldPath, project.root / newPath);

		AssetList list = project.GetList();
		AssetListEntry entry = *list.Find(oldPath, AssetType::Data);
		list.Remove(entry.id);
		entry.path = newPath;
		list.Add(entry);
		list.Save(project.root / AssetImport::listPath);

		REQUIRE(AssetImport::Import(project.options).errors.empty());

		const AssetLibrary library(project.content);
		CHECK(reference.GetPath(library) == newPath);
		CHECK(DataFile::Load<Wave>(library, reference.GetId())->enemies == 6);
	}

	TEST_CASE("Audio files are stored with their facts and unchanged bytes")
	{
		TemporaryProject project;

		struct File
		{
			const char* name;
			std::uint32_t channelCount;
			std::uint64_t minimumFrames;
			std::uint64_t maximumFrames;
		};

		// values taken from the headers of the files, encoders pad MP3
		const File files[] = { { "Clap.wav", 1, 12000, 12000 }, { "Melody.wav", 2, 192000, 192000 },
			{ "Melody.flac", 2, 192000, 192000 }, { "Melody.mp3", 2, 192000, 196800 },
			{ "Melody.ogg", 2, 192000, 192000 } };

		for (const File& file : files)
		{
			fs::copy("../../Assets/Audio/" + std::string(file.name), project.root / "Assets" / file.name);
			CHECK(AssetImport::Add(project.options, "Assets/" + std::string(file.name)));
		}

		const AssetImport::Result result = AssetImport::Import(project.options);
		REQUIRE(result.errors.empty());
		CHECK(result.imported == 5);

		for (const File& file : files)
		{
			CAPTURE(file.name);

			const fs::path imported = project.GetImported("Assets/" + std::string(file.name), AssetType::Audio);
			const AudioContent audio = AudioFile::Read(AssetFile::Read(imported, AssetType::Audio, AudioFile::version));

			CHECK(audio.format.channelCount == file.channelCount);
			CHECK(audio.format.sampleRate == 48000);
			CHECK(audio.format.frameCount >= file.minimumFrames);
			CHECK(audio.format.frameCount <= file.maximumFrames);
			CHECK(audio.source == ReadBytes(project.root / "Assets" / file.name));
		}

		CHECK(AssetImport::Import(project.options).unchanged == 5);
	}

	TEST_CASE("Audio which can't be used is refused with the reason")
	{
		TemporaryProject project;

		// a 16 bit PCM file
		const auto writeWave = [&project](const char* name, std::uint16_t channelCount, std::uint32_t frameCount)
			{
				const std::uint32_t dataSize = frameCount * channelCount * sizeof(std::int16_t);
				std::vector<std::byte> bytes;

				const auto add = [&bytes](const void* data, size_t size)
					{
						const std::byte* begin = static_cast<const std::byte*>(data);
						bytes.insert(bytes.end(), begin, begin + size);
					};
				const auto add16 = [&add](std::uint16_t value) { add(&value, sizeof(value)); };
				const auto add32 = [&add](std::uint32_t value) { add(&value, sizeof(value)); };

				add("RIFF", 4);
				add32(36 + dataSize);
				add("WAVEfmt ", 8);
				add32(16);
				add16(1); // PCM
				add16(channelCount);
				add32(48000);
				add32(48000 * channelCount * sizeof(std::int16_t));
				add16(static_cast<std::uint16_t>(channelCount * sizeof(std::int16_t)));
				add16(16);
				add("data", 4);
				add32(dataSize);
				bytes.resize(bytes.size() + dataSize);

				WriteBytes(project.root / "Assets" / name, bytes);
			};

		const auto writeText = [&project](const char* name, const std::string& text)
			{
				WriteBytes(project.root / "Assets" / name, std::as_bytes(std::span(text)));
			};

		const std::string text = "this is not a sound file, only some text which is long enough to hold a header";

		writeText("text.wav", text);
		writeText("text.ogg", text);
		writeText("garbage.ogg", "OggS" + text);
		writeText("empty.flac", "");
		writeWave("channels.wav", 9, 100);
		writeWave("silent.wav", 1, 0);
		writeWave("eight.wav", 8, 100);

		for (const char* name : { "text.wav", "text.ogg", "garbage.ogg", "empty.flac", "channels.wav", "silent.wav", "eight.wav" })
			CHECK(AssetImport::Add(project.options, "Assets/" + std::string(name)));

		CHECK_THROWS(AssetImport::Add(project.options, "Assets/eight.wav", { { "usage", "data" } }));

		AssetImport::Result result = AssetImport::Import(project.options);

		CHECK(result.errors.size() == 6);
		CHECK(result.imported == 1);
		CHECK(project.HasError("text.wav", "can't be decoded", result));
		CHECK(project.HasError("text.ogg", "can't be decoded", result));
		CHECK(project.HasError("garbage.ogg", "can't be decoded", result));
		CHECK(project.HasError("empty.flac", "can't be decoded", result));
		CHECK(project.HasError("channels.wav", "more than 8 channels", result));
		CHECK(project.HasError("silent.wav", "no samples", result));

		// settings which were written into the list by hand
		AssetList list = project.GetList();
		list.Add("Assets/eight.wav", AssetType::Audio, { { "usage", "data" } });
		list.Save(project.root / AssetImport::listPath);

		result = AssetImport::Import(project.options);
		CHECK(project.HasError("eight.wav", "no settings", result));
	}

	TEST_CASE("Two imports on one folder")
	{
		TemporaryProject project;

		for (int i = 0; i < 4; i++)
		{
			const std::string name = "image" + std::to_string(i) + ".png";
			WriteImage(project.root / "Assets" / name, static_cast<uint8_t>(i), 64);
			AssetImport::Add(project.options, "Assets/" + name);
		}

		std::mutex mutex;
		bool hasWaited = false;
		project.options.log = [&](const std::string& line)
			{
				const std::scoped_lock lock(mutex);
				hasWaited |= line.starts_with("waiting");
			};

		std::array<AssetImport::Result, 2> results;
		std::array<std::thread, 2> threads;

		{
			// both start while the folder is taken, so they have to wait
			const ContentLock lock(project.content, nullptr);

			for (size_t i = 0; i < threads.size(); i++)
				threads[i] = std::thread([&project, &results, i] { results[i] = AssetImport::Import(project.options); });

			std::this_thread::sleep_for(std::chrono::milliseconds(200));
		}

		for (std::thread& thread : threads)
			thread.join();

		CHECK(hasWaited);
		CHECK(results[0].errors.empty());
		CHECK(results[1].errors.empty());
		CHECK(results[0].imported + results[1].imported == 4);
		CHECK(results[0].unchanged + results[1].unchanged == 4);
	}
}
