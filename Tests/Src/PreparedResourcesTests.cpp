#include "Graphics/Core/PreparedResources.h"
#include "Graphics/Core/ShaderCache.h"
#include "Graphics/Core/ShaderCompiler.h"
#include "Error/ErrorHandler.h"
#include "Macros/ErrorMacros.h"
#include "Scene/Material.h"
#include "System/ContentPaths.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <process.h>
#include <semaphore>

namespace
{
	struct TempShaderFolders
	{
		std::filesystem::path root = std::filesystem::temp_directory_path() / std::format("TeleiosShaderCache-{}", _getpid());
		const std::string shaderFolder = ContentPaths::GetShaderFolder();
		const std::string cacheFolder = ContentPaths::GetShaderCacheFolder();

		TempShaderFolders()
		{
			std::filesystem::remove_all(root);
			std::filesystem::create_directories(root / "shaders");

			ContentPaths::SetShaderFolder((root / "shaders").string());
			ContentPaths::SetShaderCacheFolder((root / "cache").string());

			Write("Main.hlsl", "#include \"Common.hlsli\"\nfloat4 PSMain() : SV_Target\n{\n    return GetColor();\n}\n");
			WriteInclude("0.25");
		}

		~TempShaderFolders()
		{
			ContentPaths::SetShaderFolder(shaderFolder);
			ContentPaths::SetShaderCacheFolder(cacheFolder);

			std::error_code error;
			std::filesystem::remove_all(root, error);
		}

		void Write(const char* name, const std::string& text) const
		{
			std::ofstream(root / "shaders" / name, std::ios::binary | std::ios::trunc) << text;
		}

		void WriteInclude(const std::string& red) const
		{
			Write("Common.hlsli", "#ifndef BLUE\n#define BLUE 0\n#endif\nfloat4 GetColor()\n{\n    return float4(" + red + ", 0, BLUE, 1);\n}\n");
		}

		std::vector<std::filesystem::path> GetEntries() const
		{
			std::vector<std::filesystem::path> result;

			if (std::filesystem::is_directory(root / "cache"))
				for (const auto& entry : std::filesystem::directory_iterator(root / "cache"))
					result.push_back(entry.path());

			return result;
		}
	};

	CompiledShader Compile(const std::vector<DxcDefine>& macros = {})
	{
		return ShaderCompiler::Compile(L"Main.hlsl", ShaderType::PixelShader, macros);
	}

	struct FakeResource {};
}

TEST_SUITE("ShaderCache")
{
	TEST_CASE("A compiled shader is taken from the cache")
	{
		const TempShaderFolders folders;

		const CompiledShader first = Compile();
		const CompiledShader second = Compile();

		CHECK_FALSE(first.isFromCache);
		CHECK(second.isFromCache);
		CHECK(first.bytecode == second.bytecode);
		CHECK(first.reflection == second.reflection);
		CHECK(first.debugData == second.debugData);
		CHECK(folders.GetEntries().size() == 1);
	}

	TEST_CASE("A changed file or include is compiled again")
	{
		const TempShaderFolders folders;

		const CompiledShader first = Compile();

		folders.Write("Main.hlsl", "#include \"Common.hlsli\"\nfloat4 PSMain() : SV_Target\n{\n    return GetColor() * 0.5;\n}\n");
		const CompiledShader changedFile = Compile();

		CHECK_FALSE(changedFile.isFromCache);
		CHECK(changedFile.bytecode != first.bytecode);
		CHECK(Compile().isFromCache);

		folders.WriteInclude("0.75");
		const CompiledShader changedInclude = Compile();

		CHECK_FALSE(changedInclude.isFromCache);
		CHECK(changedInclude.bytecode != changedFile.bytecode);
		CHECK(Compile().isFromCache);
	}

	TEST_CASE("Other macros have an entry of their own")
	{
		const TempShaderFolders folders;

		const CompiledShader plain = Compile();
		const CompiledShader blue = Compile({ DxcDefine{ L"BLUE", L"1" } });

		CHECK_FALSE(blue.isFromCache);
		CHECK(blue.bytecode != plain.bytecode);
		CHECK(Compile().isFromCache);
		CHECK(Compile({ DxcDefine{ L"BLUE", L"1" } }).isFromCache);
		CHECK_FALSE(Compile({ DxcDefine{ L"BLUE", L"0.5" } }).isFromCache);
		CHECK(folders.GetEntries().size() == 3);
	}

	TEST_CASE("A damaged entry is compiled again")
	{
		const TempShaderFolders folders;

		const CompiledShader first = Compile();
		REQUIRE(folders.GetEntries().size() == 1);
		const std::filesystem::path entry = folders.GetEntries().front();
		const auto size = std::filesystem::file_size(entry);

		SUBCASE("a changed byte")
		{
			std::fstream file(entry, std::ios::binary | std::ios::in | std::ios::out);
			file.seekg(static_cast<std::streamoff>(size / 2));
			const char value = static_cast<char>(file.get() + 1);
			file.seekp(static_cast<std::streamoff>(size / 2));
			file.put(value);
		}

		SUBCASE("cut off")
		{
			std::filesystem::resize_file(entry, size / 2);
		}

		SUBCASE("empty")
		{
			std::filesystem::resize_file(entry, 0);
		}

		const CompiledShader again = Compile();

		CHECK_FALSE(again.isFromCache);
		CHECK(again.bytecode.size() == first.bytecode.size());
		CHECK(Compile().isFromCache);
	}

	TEST_CASE("A folder which can't be written only means compiling")
	{
		const TempShaderFolders folders;

		// a file where the folder should be
		std::ofstream(folders.root / "cache") << "x";

		CHECK_FALSE(Compile().isFromCache);
		CHECK_FALSE(Compile().isFromCache);
		CHECK_FALSE(Compile().bytecode.empty());
	}

	TEST_CASE("A shader which doesn't compile throws and is not kept")
	{
		const TempShaderFolders folders;
		folders.Write("Main.hlsl", "float4 PSMain() : SV_Target\n{\n    return missing;\n}\n");

		CHECK_THROWS_AS(Compile(), ErrorHandler::Exception);
		CHECK(folders.GetEntries().empty());
	}
}

TEST_SUITE("PreparedResources")
{
	TEST_CASE("A resource is prepared once and taken once")
	{
		JobSystem jobs(2);
		PreparedResources prepared;
		std::atomic<int> runs = 0;

		const auto work = [&runs]() { runs++; return 5; };

		PreparedHandle first = prepared.Prepare<FakeResource, int>("a", jobs, JobPriority::Background, work);
		PreparedHandle second = prepared.Prepare<FakeResource, int>("a", jobs, JobPriority::Background, work);

		CHECK(prepared.Take<FakeResource, int>("a") == 5);
		CHECK_FALSE(prepared.Take<FakeResource, int>("a").has_value());
		CHECK_FALSE(prepared.Take<FakeResource, int>("b").has_value());
		CHECK(runs == 1);
		CHECK(first.IsDone());
		CHECK(second.IsDone());
		CHECK_FALSE(first.HasFailed());
	}

	TEST_CASE("A failure is reported and the constructor works itself")
	{
		JobSystem jobs(1);
		PreparedResources prepared;

		PreparedHandle handle = prepared.Prepare<FakeResource, int>("a", jobs, JobPriority::Normal, []() -> int { THROW_INTERNAL_ERROR("broken"); });

		CHECK_FALSE(prepared.Take<FakeResource, int>("a").has_value());
		CHECK(handle.IsDone());
		CHECK(handle.HasFailed());
	}

	TEST_CASE("Dropping the handle frees the result")
	{
		JobSystem jobs(1);
		PreparedResources prepared;
		std::weak_ptr<int> result;

		{
			PreparedHandle handle = prepared.Prepare<FakeResource, std::shared_ptr<int>>("a", jobs, JobPriority::Normal, [&result]()
				{
					auto value = std::make_shared<int>(1);
					result = value;
					return value;
				});

			// a job after it, so that it is done
			jobs.Run([]() {}).Wait();

			while (!handle.IsDone())
				std::this_thread::yield();

			CHECK_FALSE(result.expired());
		}

		CHECK(result.expired());
		CHECK_FALSE(prepared.Take<FakeResource, std::shared_ptr<int>>("a").has_value());
	}

	TEST_CASE("Dropping halfway cancels or frees after the job")
	{
		std::binary_semaphore started(0);
		std::binary_semaphore release(0);
		std::weak_ptr<int> result;
		std::atomic<bool> hasQueuedRun = false;

		{
			JobSystem jobs(1);
			PreparedResources prepared;

			{
				PreparedHandle running = prepared.Prepare<FakeResource, std::shared_ptr<int>>("running", jobs, JobPriority::Normal, [&]()
					{
						started.release();
						release.acquire();
						auto value = std::make_shared<int>(1);
						result = value;
						return value;
					});

				PreparedHandle queued = prepared.Prepare<FakeResource, int>("queued", jobs, JobPriority::Normal, [&]() { hasQueuedRun = true; return 1; });

				started.acquire();
			}

			release.release();
		}

		CHECK(result.expired());
		CHECK_FALSE(hasQueuedRun);
	}

	TEST_CASE("Taking runs a job which has not started on the calling thread")
	{
		std::binary_semaphore release(0);
		JobSystem jobs(1);
		PreparedResources prepared;

		const Job<void> blocker = jobs.Run([&release]() { release.acquire(); });
		PreparedHandle handle = prepared.Prepare<FakeResource, std::thread::id>("a", jobs, JobPriority::Normal, []() { return std::this_thread::get_id(); });

		CHECK(prepared.Take<FakeResource, std::thread::id>("a") == std::this_thread::get_id());

		release.release();
	}
}

namespace
{
	using MaterialProperties::MaterialWorkflow;

	struct Expected
	{
		std::vector<std::pair<std::string, TextureType>> textures;
		std::vector<std::wstring> pixelMacros;
		std::vector<std::wstring> vertexMacros;
	};

	// what the constructor of Material did before it used GetResources, in its order
	Expected GetBefore(const std::string& filePath, const MaterialProperties::MaterialProperties& properties, bool isSkinned, bool isViewModel)
	{
		Expected result;
		std::vector<std::wstring> macros;

		if (properties.materialWorkflow == MaterialWorkflow::metalnessRoughness)
			macros.push_back(L"METALNESS_PIPELINE");
		else if (properties.materialWorkflow == MaterialWorkflow::specularGlossiness)
			macros.push_back(L"SPECULAR_PIPELINE");

		const auto addTexture = [&](const std::string& path, TextureType type) { result.textures.emplace_back(filePath + path, type); };

		if (properties.hasAnyMap)
		{
			if (properties.ignoreDiffseAlpha)
				macros.push_back(L"IGNORE_DIFFUSE_ALPHA");

			macros.push_back(L"TEXTURE_ANY");
			macros.push_back(L"INPUT_TEXCCORDS");

			if (properties.renderTexture)
				macros.push_back(L"TEXTURE_DIFFUSE");
			else if (properties.hasAlbedoMap)
			{
				addTexture(properties.albedoMapPath, TextureType::texture_albedo);
				macros.push_back(L"TEXTURE_DIFFUSE");
			}

			if (properties.hasNormalMap)
			{
				addTexture(properties.normalMapPath, TextureType::texture_normal);
				macros.push_back(L"TEXTURE_NORMAL");
				macros.push_back(L"INPUT_TANGENT");
				macros.push_back(L"INPUT_BITANGENT");
			}

			if (properties.materialWorkflow == MaterialWorkflow::metalnessRoughness)
			{
				if (properties.roughnessMetalnessInOneTexture)
				{
					macros.push_back(L"METALNESS_ROUGHNESS_ONE_TEXTURE");
					addTexture(properties.specularMetalnessMapPath, TextureType::texture_metalness_roughness);
				}
				else
				{
					if (properties.hasMetalnessMap)
					{
						addTexture(properties.specularMetalnessMapPath, TextureType::texture_metalness);
						macros.push_back(L"TEXTURE_METALNESS");
					}

					if (properties.hasRoughnessMap)
					{
						addTexture(properties.glosinessRoughnessMapPath, TextureType::texture_roughness);
						macros.push_back(L"TEXTURE_ROUGHNESS");
					}
				}
			}
			else if (properties.materialWorkflow == MaterialWorkflow::specularGlossiness)
			{
				if (properties.hasSpecularMap)
				{
					addTexture(properties.specularMetalnessMapPath, TextureType::texture_specular);
					macros.push_back(L"TEXTURE_SPECULAR");
				}

				if (properties.hasGlosinessMap)
				{
					addTexture(properties.glosinessRoughnessMapPath, TextureType::texture_glosiness);
					macros.push_back(L"TEXTURE_GLOSINESS");
				}
			}

			if (properties.hasAmbientMap)
			{
				addTexture(properties.ambientMapPath, TextureType::texture_ambient);
				macros.push_back(L"TEXTURE_AMBIENT");
			}
		}

		macros.push_back(L"INPUT_NORMAL");

		const bool isForwardLit = properties.isTransparent || isViewModel;

		result.pixelMacros = macros;

		if (isForwardLit)
			result.pixelMacros.push_back(L"FORWARD_LIT");

		if (properties.isTransparent)
			result.pixelMacros.push_back(L"TRANSPARENT");

		if (properties.isUnlit)
			result.pixelMacros.push_back(L"UNLIT");

		if (properties.isTextureMirrored)
			result.pixelMacros.push_back(L"FLIP_TEXTURE_U");

		if (isForwardLit)
			macros.push_back(L"OUTPUT_CAMAERAPOS");

		if (isSkinned)
			macros.push_back(L"INPUT_SKINNING");

		result.vertexMacros = macros;

		return result;
	}

	std::vector<std::wstring> GetNames(const std::vector<ShaderMacro>& macros)
	{
		std::vector<std::wstring> result;

		for (const ShaderMacro& macro : macros)
		{
			CHECK(macro.val == nullptr);
			result.push_back(macro.macro);
		}

		return result;
	}

	bool IsSame(const MaterialResources& resources, const Expected& expected)
	{
		if (resources.textures.size() != expected.textures.size() || resources.shaders.size() != 2)
			return false;

		for (size_t i = 0; i < expected.textures.size(); i++)
			if (resources.textures[i].path != expected.textures[i].first || resources.textures[i].type != expected.textures[i].second)
				return false;

		return std::wstring(resources.shaders[0].name) == L"PS_GBuffer" && resources.shaders[0].type == ShaderType::PixelShader
			&& std::wstring(resources.shaders[1].name) == L"VS" && resources.shaders[1].type == ShaderType::VertexShader
			&& GetNames(resources.shaders[0].macros) == expected.pixelMacros && GetNames(resources.shaders[1].macros) == expected.vertexMacros;
	}
}

TEST_SUITE("MaterialResources")
{
	TEST_CASE("The list of a material is what the constructor created before")
	{
		size_t differences = 0;
		size_t combinations = 0;

		// every flag which changes the list, for each workflow
		for (const MaterialWorkflow workflow : { MaterialWorkflow::none, MaterialWorkflow::metalnessRoughness, MaterialWorkflow::specularGlossiness })
			for (unsigned int bits = 0; bits < (1u << 16); bits++)
			{
				MaterialProperties::MaterialProperties properties;
				properties.materialWorkflow = workflow;
				properties.albedoMapPath = "albedo.png";
				properties.normalMapPath = "normal.png";
				properties.specularMetalnessMapPath = "metal.png";
				properties.glosinessRoughnessMapPath = "rough.png";
				properties.ambientMapPath = "ambient.png";

				unsigned int bit = 0;
				const auto next = [&]() { return (bits >> bit++ & 1) != 0; };

				properties.hasAnyMap = next();
				properties.hasAlbedoMap = next();
				properties.hasNormalMap = next();
				properties.hasSpecularMap = next();
				properties.hasGlosinessMap = next();
				properties.hasMetalnessMap = next();
				properties.hasRoughnessMap = next();
				properties.hasAmbientMap = next();
				properties.roughnessMetalnessInOneTexture = next();
				properties.ignoreDiffseAlpha = next();
				properties.isTransparent = next();
				properties.isUnlit = next();
				properties.isTextureMirrored = next();

				const bool isSkinned = next();
				const bool isViewModel = next();

				// never dereferenced, only whether there is one matters
				if (next())
					properties.renderTexture = std::shared_ptr<RenderTexture>(std::shared_ptr<int>(), reinterpret_cast<RenderTexture*>(1));

				combinations++;

				if (!IsSame(Material::GetResources("folder/", properties, isSkinned, isViewModel), GetBefore("folder/", properties, isSkinned, isViewModel)))
					differences++;
			}

		CHECK(combinations == 3 * 65536);
		CHECK(differences == 0);
	}

	TEST_CASE("A textured material with all maps")
	{
		MaterialProperties::MaterialProperties properties;
		properties.hasAnyMap = true;
		properties.hasAlbedoMap = true;
		properties.hasNormalMap = true;
		properties.roughnessMetalnessInOneTexture = true;
		properties.albedoMapPath = "a.png";
		properties.normalMapPath = "n.png";
		properties.specularMetalnessMapPath = "orm.png";

		const MaterialResources resources = Material::GetResources("m/", properties);

		REQUIRE(resources.textures.size() == 3);
		CHECK(resources.textures[0].path == "m/a.png");
		CHECK(resources.textures[2].type == TextureType::texture_metalness_roughness);
		REQUIRE(resources.shaders.size() == 2);
		CHECK(GetNames(resources.shaders[1].macros) == std::vector<std::wstring>{ L"METALNESS_PIPELINE", L"TEXTURE_ANY", L"INPUT_TEXCCORDS", L"TEXTURE_DIFFUSE",
			L"TEXTURE_NORMAL", L"INPUT_TANGENT", L"INPUT_BITANGENT", L"METALNESS_ROUGHNESS_ONE_TEXTURE", L"INPUT_NORMAL" });
	}
}
