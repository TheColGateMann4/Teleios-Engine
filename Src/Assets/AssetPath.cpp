#include "AssetPath.h"

#include "Error/ErrorHandler.h"

void Describe(TypeBuilder<AssetPath>& type)
{
	type.SetName("AssetPath");
	type.Field("id", &AssetPath::id);
	type.Field("path", &AssetPath::path);
}

const AssetLibrary* AssetPaths::GetLibrary(const AssetLibrary* library)
{
	if (library != nullptr)
		return library;

	// a program may run without imported assets
	try
	{
		return &AssetLibrary::GetShared();
	}
	catch (const ErrorHandler::InternalException&)
	{
		return nullptr;
	}
}

AssetPath AssetPaths::Make(const AssetLibrary* library, std::string_view path, AssetType type, const AssetSettings& settings)
{
	AssetPath asset;
	asset.path = path;

	if (library != nullptr)
		asset.id = library->Find(path, type, settings).GetValue();

	return asset;
}

std::optional<std::string> AssetPaths::Resolve(const AssetLibrary* library, const AssetPath& asset, AssetType type, const AssetSettings& settings)
{
	if (library == nullptr)
		return std::nullopt;

	const AssetId byPath = library->Find(asset.path, type, settings);

	if (const AssetInfo* info = library->GetInfo(AssetId(asset.id)); info != nullptr && info->type == type && info->settings == settings)
		return byPath == info->id ? asset.path : info->path;

	if (byPath.IsValid())
		return asset.path;

	return std::nullopt;
}
