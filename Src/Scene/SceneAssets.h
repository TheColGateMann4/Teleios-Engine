#pragma once
#include "Assets/AssetPath.h"
#include "Includes/CppIncludes.h"

struct MaterialData;

// the asset references of one save or load, which holds the library for all of them. The shared one is only opened
// once something refers to an asset, so that scenes without assets need no content
class SceneAssets
{
public:
	// without a library the shared one is used, if the assets were imported
	explicit SceneAssets(const AssetLibrary* library = nullptr);

public:
	// nullptr if the assets were not imported
	const AssetLibrary* GetLibrary();

	AssetPath Save(const std::string& path, AssetType type, const AssetSettings& settings = {});

	// see AssetPaths::Resolve, nullopt if neither id nor path are known
	std::optional<std::string> Find(const AssetPath& asset, AssetType type, const AssetSettings& settings = {});

	// the same, but an asset which isn't known keeps its path, so that loading it says what is missing
	std::string Resolve(const AssetPath& asset, AssetType type, const AssetSettings& settings = {});

public: // the maps of a material, which are textures
	std::vector<AssetPath> SaveTextures(const MaterialData& material);

	// for what SaveTextures returned. Only changes the material if a map was moved
	void ResolveTextures(const std::vector<AssetPath>& textures, MaterialData& material);

private:
	const AssetLibrary* m_pLibrary = nullptr;
	bool m_isLibraryOpened = false;
};
