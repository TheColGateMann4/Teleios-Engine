#pragma once
#include "Assets/AssetLibrary.h"
#include "Macros/ErrorMacros.h"
#include "Serialization/TypeDescription.h"

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

// a field of a described type which refers to an asset of one type
template<AssetType type>
struct AssetReference
{
	std::uint64_t id = 0; // of the asset, 0 is none. A plain number, so that it can be described

	bool operator==(const AssetReference&) const = default;

	bool IsSet() const
	{
		return id != 0;
	}

	AssetId GetId() const
	{
		return AssetId(id);
	}

	// throws if the source isn't imported. The settings are those of the entry in the asset list
	static AssetReference FromPath(const AssetLibrary& library, std::string_view path, const AssetSettings& settings = {})
	{
		return { library.Require(path, type, settings).GetValue() };
	}

	static AssetReference FromPath(std::string_view path, const AssetSettings& settings = {})
	{
		return FromPath(AssetLibrary::GetShared(), path, settings);
	}

	// of the source. Throws if the reference is not set or there is no such asset
	const std::string& GetPath(const AssetLibrary& library) const
	{
		THROW_INTERNAL_ERROR_IF(std::format("A reference to a {} is not set", GetAssetTypeName(type)).c_str(), !IsSet());

		// throws for a missing asset or one of another type
		(void)library.GetFilePath(GetId(), type);

		return library.GetInfo(GetId())->path;
	}

	const std::string& GetPath() const
	{
		return GetPath(AssetLibrary::GetShared());
	}
};

// named after the asset type, so that an editor can tell which files to offer
template<AssetType type>
void Describe(TypeBuilder<AssetReference<type>>& builder)
{
	builder.SetName(std::string(GetAssetTypeName(type)) + " reference");
	builder.Field("id", &AssetReference<type>::id);
}
