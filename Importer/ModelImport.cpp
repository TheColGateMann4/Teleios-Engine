#include "TypeImporter.h"
#include "Assets/ModelContent.h"
#include "AnimationImporter.h"
#include "GltfFile.h"
#include "Macros/ErrorMacros.h"
#include "ModelReader.h"

#include <algorithm>
#include <fstream>
#include <set>

namespace
{
	constexpr std::uint32_t importerVersion = 1;

	// %20 and the like of the URIs of glTF
	std::string DecodeUri(const std::string& uri)
	{
		const auto isHex = [](char character) { return std::isxdigit(static_cast<unsigned char>(character)) != 0; };

		std::string result;

		for (size_t i = 0; i < uri.size(); i++)
		{
			if (uri[i] == '%' && i + 2 < uri.size() && isHex(uri[i + 1]) && isHex(uri[i + 2]))
			{
				result += static_cast<char>(std::stoi(uri.substr(i + 1, 2), nullptr, 16));
				i += 2;
			}
			else
				result += uri[i];
		}

		return result;
	}

	std::vector<std::string> FindDependencies(const std::filesystem::path& root, const AssetListEntry& entry)
	{
		const std::filesystem::path source = root / entry.path;
		const std::filesystem::path folder = std::filesystem::path(entry.path).parent_path();
		const std::string extension = ModelFile::GetExtension(entry.path);

		// events of the animations, the file is optional
		std::vector<std::string> result = { entry.path + AnimationEvents::fileSuffix };

		const auto add = [&](const std::filesystem::path& file)
			{
				result.push_back((folder / file).lexically_normal().generic_string());
			};

		if (extension == ".gltf")
		{
			const GltfFile file(source);
			const rapidjson::Value& document = file.GetRoot();

			if (document.HasMember("buffers") && document["buffers"].IsArray())
				for (const rapidjson::Value& buffer : document["buffers"].GetArray())
				{
					const std::string uri = buffer.IsObject() ? GltfJson::GetStringOr(buffer, "uri", "") : std::string();

					if (!uri.empty() && !uri.starts_with("data:"))
					{
						const std::string decoded = DecodeUri(uri);
						add(std::u8string(decoded.begin(), decoded.end()));
					}
				}
		}
		else if (extension == ".obj")
		{
			std::ifstream file(source, std::ios::binary);

			for (std::string line; std::getline(file, line);)
			{
				if (!line.starts_with("mtllib "))
					continue;

				const size_t begin = line.find_first_not_of(" \t", 7);
				const size_t end = line.find_last_not_of(" \t\r");

				if (begin != std::string::npos && end >= begin)
					add(line.substr(begin, end - begin + 1));
			}
		}

		return result;
	}

	// paths of materials are relative to the folder of the model
	std::string ResolveTexture(const std::filesystem::path& root, const std::filesystem::path& modelFolder, const std::string& mapPath)
	{
		if (mapPath.starts_with('*'))
			return mapPath;

		std::filesystem::path texture = NormalizeAssetPath(mapPath);

		if (texture.has_root_path())
		{
			const std::filesystem::path relative = texture.lexically_normal().lexically_relative(root);

			return (relative.empty() ? texture : relative).generic_string();
		}

		return (modelFolder / texture).lexically_normal().generic_string();
	}

	void ApplyEvents(const std::filesystem::path& path, ModelData& model)
	{
		std::ifstream file(path, std::ios::binary);

		if (!file)
			return;

		const std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

		THROW_INTERNAL_ERROR_IF("A model without animations can't have events", !model.animations);

		auto animations = std::make_shared<AnimationSet>(*model.animations);
		AnimationEvents::Apply(*animations, AnimationEvents::Parse(text));
		model.animations = std::move(animations);
	}

	ImportOutput Import(const std::filesystem::path& root, const AssetListEntry& entry)
	{
		THROW_INTERNAL_ERROR_IF("Models have no settings", !entry.settings.empty());

		ModelData model = ModelReader::Read((root / entry.path).string());
		ApplyEvents(root / (entry.path + AnimationEvents::fileSuffix), model);

		ImportOutput result;
		result.content = ModelContent::Write(model);

		const std::filesystem::path folder = std::filesystem::path(entry.path).parent_path();
		std::set<std::pair<std::string, bool>> textures;

		// the usage follows the texture types which Material chooses
		for (const ModelMaterialData& material : model.materials)
		{
			const MaterialProperties::MaterialProperties& properties = material.properties;

			const auto add = [&](bool hasMap, const std::string& path, bool isData)
				{
					if (hasMap)
						textures.emplace(ResolveTexture(root, folder, path), isData);
				};

			add(properties.hasAlbedoMap, properties.albedoMapPath, false);
			add(properties.hasNormalMap, properties.normalMapPath, true);
			add(properties.hasSpecularMap || properties.hasMetalnessMap, properties.specularMetalnessMapPath, true);
			add(properties.hasGlosinessMap || properties.hasRoughnessMap, properties.glosinessRoughnessMapPath, true);
			add(properties.hasAmbientMap, properties.ambientMapPath, true);
		}

		for (const auto& [path, isData] : textures)
			result.textures.push_back({ path, isData });

		return result;
	}
}

const TypeImporter modelImporter = { AssetType::Model, importerVersion, ModelContent::version, FindDependencies, Import };
