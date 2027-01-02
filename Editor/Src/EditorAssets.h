#pragma once
#include "EditorDocument.h"
#include "EditorImport.h"
#include "Assets/AssetIndex.h"
#include "Assets/TextureFile.h"

#include <span>

class ScenePicker;
struct ScreenView;

// what the editor does with the assets of a project, without ImGui
namespace EditorAssets
{
	// one source file, with all settings it was imported with
	struct Entry
	{
		std::string path;
		AssetType type = AssetType::Data;
		std::vector<const AssetInfo*> variants;
	};

	struct Folder
	{
		std::string path; // without the last slash
		std::vector<Entry> entries;
	};

	// by folder, those which contain the text and are of the type, if one is given. Sorted
	std::vector<Folder> Group(std::span<const AssetInfo> assets, std::string_view search, std::optional<AssetType> type);

	// the listed entities which name the asset: as their model, clip, prefab, texture, or through a material with it
	std::vector<std::uint64_t> FindUsers(const EditorDocument& document, std::string_view path, AssetType type, std::span<const AssetInfo> assets);

	// what something dragged from a panel is. Plain, since ImGui copies it as bytes
	struct Payload
	{
		bool isMaterial = false;
		AssetType type = AssetType::Data;
		char name[512] = {}; // of the material, or the path of the asset
	};

	Payload MakeMaterialPayload(std::string_view name);
	Payload MakeAssetPayload(std::string_view path, AssetType type);

	// makes an object of the menu of SceneObjects under a point of the window, with the asset
	using Create = std::function<void(const std::string& entry, DirectX::XMFLOAT2 point, std::string asset)>;

	// on the scene in the viewport. False if the payload does nothing there
	bool DropOnView(EditorDocument& document, ScenePicker& picker, const ScreenView& view, DirectX::XMFLOAT2 point, const Payload& payload,
		const Create& create);

	// on a row of the tree
	bool DropOnEntity(EditorDocument& document, std::uint64_t id, const Payload& payload);

	// a sound source with the clip
	bool CreateSound(EditorDocument& document, DirectX::XMFLOAT3 position, const std::string& clip);

	// writes the entity with everything below it into the folder of the project, as Assets/Prefabs/<name>.prefab with a
	// number if that is taken. Returns the path from the root, empty if it failed
	std::string WritePrefab(EditorDocument& document, Entity entity, const std::filesystem::path& root);

	// files below Assets of the project which the importer takes and which are not in its list, as paths from the root
	std::vector<std::string> FindNewFiles(const std::filesystem::path& root);

	// adds the files to the list of the project, and imports what changed into the content folder
	std::vector<EditorImport::Command> MakeImport(const std::filesystem::path& importer, const std::filesystem::path& root,
		const std::filesystem::path& content, std::span<const std::string> addedFiles, const AssetSettings& settings = {});

	// a small picture of an imported texture as RGBA of 8 bit, width * height * 4 bytes. Empty if it can't be made
	struct Picture
	{
		unsigned int width = 0;
		unsigned int height = 0;
		std::vector<std::uint8_t> pixels;
	};

	Picture MakePicture(const TextureContent& texture, unsigned int size);
}
