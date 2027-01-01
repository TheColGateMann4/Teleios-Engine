#pragma once
#include "Assets/AssetList.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <string>
#include <vector>

// a texture which a model or a tile of terrain uses
struct ModelTexture
{
	std::string path; // relative to the root, may lead out of it or name an embedded texture
	bool isData = false; // otherwise it is a color image
};

struct ImportOutput
{
	std::vector<std::byte> content; // of the imported file
	std::vector<ModelTexture> textures; // only of models and terrain
};

// how one type of asset is imported. Called from several jobs at once
struct TypeImporter
{
	AssetType type;
	std::uint32_t importerVersion; // raise it when the same source gives another content
	std::uint32_t typeVersion; // of the content

	// files besides the source which change the result, relative to the root. They don't have to exist
	std::vector<std::string> (*findDependencies)(const std::filesystem::path& root, const AssetListEntry& entry);

	ImportOutput (*import)(const std::filesystem::path& root, const AssetListEntry& entry);
};

extern const TypeImporter modelImporter;
extern const TypeImporter textureImporter;
extern const TypeImporter audioImporter;

// a kind of source which is already in the form of an imported file, as the engine saves it
struct ObjectSource
{
	std::string_view extension; // in lower case
	TypeImporter importer;
};

std::span<const ObjectSource> GetObjectSources();
