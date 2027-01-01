#pragma once

#include "Includes/CppIncludes.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

// the numbers are written into files: never change them, add new types at the end
enum class AssetType : std::uint32_t
{
	Model = 1,
	Texture = 2,
	Audio = 3,
	Scene = 4,
	Prefab = 5,
	Data = 6,
	Terrain = 7
};

// how a source is imported, by name. The same file with other settings is another asset
using AssetSettings = std::map<std::string, std::string>;

// empty for a number which is no type
constexpr std::string_view GetAssetTypeName(AssetType type)
{
	switch (type)
	{
		case AssetType::Model: return "model";
		case AssetType::Texture: return "texture";
		case AssetType::Audio: return "audio";
		case AssetType::Scene: return "scene";
		case AssetType::Prefab: return "prefab";
		case AssetType::Data: return "data";
		case AssetType::Terrain: return "terrain";
	}

	return {};
}

constexpr std::optional<AssetType> FindAssetType(std::string_view name)
{
	for (const AssetType type : { AssetType::Model, AssetType::Texture, AssetType::Audio, AssetType::Scene, AssetType::Prefab, AssetType::Data, AssetType::Terrain })
		if (GetAssetTypeName(type) == name)
			return type;

	return std::nullopt;
}

// with forward slashes, as asset paths are stored
inline std::string NormalizeAssetPath(std::string_view path)
{
	std::string result(path);
	std::replace(result.begin(), result.end(), '\\', '/');

	return result;
}

// what paths are compared by: as Windows does, the case of ASCII letters doesn't matter
inline std::string GetAssetPathKey(std::string_view path)
{
	std::string result = NormalizeAssetPath(path);

	for (char& character : result)
		if (character >= 'A' && character <= 'Z')
			character += 'a' - 'A';

	return result;
}
