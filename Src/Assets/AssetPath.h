#pragma once
#include "Assets/AssetLibrary.h"
#include "Serialization/TypeDescription.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// an asset as files refer to it: the id finds it after it was moved, the path if the id is unknown
struct AssetPath
{
	std::uint64_t id = 0; // 0 is none
	std::string path; // of the source
};

void Describe(TypeBuilder<AssetPath>& type);

namespace AssetPaths
{
	// the library, or the shared one. nullptr if the assets were not imported
	const AssetLibrary* GetLibrary(const AssetLibrary* library = nullptr);

	// without a library, or for an asset which it doesn't have, the id is 0
	AssetPath Make(const AssetLibrary* library, std::string_view path, AssetType type, const AssetSettings& settings = {});

	// the path under which the asset can be loaded now, nullopt if neither id nor path are known.
	// The saved path stays as it is written while it names the same asset
	std::optional<std::string> Resolve(const AssetLibrary* library, const AssetPath& asset, AssetType type, const AssetSettings& settings = {});
}
