#include "SceneAssets.h"

#include "Scene/Material.h"

namespace
{
	// the albedo comes first, it is the only map with colors
	constexpr std::string MaterialProperties::MaterialProperties::* materialMaps[] =
	{
		&MaterialProperties::MaterialProperties::albedoMapPath,
		&MaterialProperties::MaterialProperties::normalMapPath,
		&MaterialProperties::MaterialProperties::specularMetalnessMapPath,
		&MaterialProperties::MaterialProperties::glosinessRoughnessMapPath,
		&MaterialProperties::MaterialProperties::ambientMapPath
	};

	// the same settings as the importer gives textures of models
	AssetSettings GetMapSettings(size_t map)
	{
		return map == 0 ? AssetSettings{} : AssetSettings{ { "usage", "data" } };
	}
}

SceneAssets::SceneAssets(const AssetLibrary* library)
	:
	m_pLibrary(library),
	m_isLibraryOpened(library != nullptr)
{

}

const AssetLibrary* SceneAssets::GetLibrary()
{
	if (!m_isLibraryOpened)
	{
		m_pLibrary = AssetPaths::GetLibrary();
		m_isLibraryOpened = true;
	}

	return m_pLibrary;
}

AssetPath SceneAssets::Save(const std::string& path, AssetType type, const AssetSettings& settings)
{
	if (path.empty())
		return {};

	return AssetPaths::Make(GetLibrary(), path, type, settings);
}

std::optional<std::string> SceneAssets::Find(const AssetPath& asset, AssetType type, const AssetSettings& settings)
{
	if (asset.path.empty() && asset.id == 0)
		return std::nullopt;

	return AssetPaths::Resolve(GetLibrary(), asset, type, settings);
}

std::string SceneAssets::Resolve(const AssetPath& asset, AssetType type, const AssetSettings& settings)
{
	return Find(asset, type, settings).value_or(asset.path);
}

std::vector<AssetPath> SceneAssets::SaveTextures(const MaterialData& material)
{
	std::vector<AssetPath> result;

	for (const auto map : materialMaps)
	{
		const std::string& path = material.properties.*map;

		if (path.empty())
			result.emplace_back();
		else
			result.push_back(Save(material.filePath + path, AssetType::Texture, GetMapSettings(result.size())));
	}

	return result;
}

void SceneAssets::ResolveTextures(const std::vector<AssetPath>& textures, MaterialData& material)
{
	if (textures.size() != std::size(materialMaps))
		return;

	std::vector<std::string> paths(textures.size());
	bool isMoved = false;

	for (size_t i = 0; i < textures.size(); i++)
	{
		if (textures[i].path.empty())
			continue;

		paths[i] = Resolve(textures[i], AssetType::Texture, GetMapSettings(i));
		isMoved |= paths[i] != textures[i].path;
	}

	if (!isMoved)
		return;

	// one folder stands before all maps, so all of them get their whole path
	material.filePath.clear();

	for (size_t i = 0; i < textures.size(); i++)
		if (!paths[i].empty())
			material.properties.*materialMaps[i] = paths[i];
}
