#pragma once
#include "EditorAssets.h"
#include "EditorInspection.h"
#include "EditorProject.h"
#include "EditorThumbnails.h"

#include "Scene/MaterialAccess.h"
#include "Scene/ScenePicking.h"

// the windows of materials and assets, drag and drop from them, and imports. Changes are made at the start of the next
// frame, not while a panel is drawn
class EditorAssetTools
{
	friend class EditorCheck;

public:
	static constexpr const char* materialsName = "Materials";
	static constexpr const char* assetsName = "Assets";
	static constexpr const char* dragType = "editorAsset";

	// what the tools need of the program
	struct Host
	{
		HWND window = nullptr;
		ScenePicker* picker = nullptr;
		std::function<EditorDocument&()> document;
		std::function<const EditorProject&()> project;
		std::function<std::span<const AssetInfo>()> assets;
		std::function<void()> reloadAssets; // the project and the index were changed on disk
		std::function<ScreenView()> view;
		EditorAssets::Create create;
		std::function<void(std::uint64_t id)> reveal; // in the tree
	};

	explicit EditorAssetTools(Host host);

public: // once per frame
	void Update(); // before any window: changes of the last frame, imports and new files
	void Draw(); // after the other panels, drops on the scene go here too

	// after another scene or project was opened
	void Reset();

public: // parts of other windows
	// true if the field of the inspector was drawn here: materials are chosen from a list
	bool DrawField(const std::string& component, const EditorField& field);
	void DrawInspectorHeader();
	void DrawEditItems();
	void AcceptTreeDrop(std::uint64_t id);

public: // what a release of the mouse does, also for checks
	bool IsOverScene(DirectX::XMFLOAT2 point) const;
	bool Drop(DirectX::XMFLOAT2 point, const EditorAssets::Payload& payload);

	// adds the files to the asset list of the project and imports. 'then' runs if nothing failed
	void Import(const std::filesystem::path& root, std::vector<std::string> files, const AssetSettings& settings = {},
		std::function<void()> then = {});
	// writes a prefab of the selected object into the project and imports it. Returns its path
	std::string MakePrefab();
	bool IsImporting() const;
	bool HasImportFailed() const;

	void ShowMaterial(const std::string& name);
	void ShowAsset(const std::string& path, AssetType type);

private:
	void DrawMaterials();
	void DrawMaterialList(const std::vector<MaterialAccess::Info>& materials);
	void DrawMaterialFields(const MaterialAccess::Info& material);
	void DrawMaterialField(const std::string& material, const MaterialAccess::Field& field);
	void DrawTextureField(const std::string& material, const MaterialAccess::Field& field);
	void DrawRemoveQuestion(const std::vector<MaterialAccess::Info>& materials);

	void DrawAssets();
	void DrawNewFiles();
	void DrawAssetList();
	void DrawAssetDetails();
	// a square of the picture of a texture, or a symbol of the type
	void DrawPicture(const AssetInfo& asset, float side);

	void Change(std::function<void()> change);
	// where imports of the project go
	std::filesystem::path GetContentTarget(const std::filesystem::path& root) const;
	void FinishImport();
	void FindNewFiles();

private:
	Host m_host;
	std::vector<std::function<void()>> m_changes;

	// materials
	std::vector<MaterialAccess::Info> m_materials; // made again after a change only, as in the other panels
	std::optional<std::uint64_t> m_materialsRevision;
	std::string m_material; // the chosen one
	std::string m_materialSearch;
	std::string m_rename;
	bool m_isRenaming = false;
	bool m_isRenameNew = false; // its field takes the keyboard once
	std::string m_removed; // asked about its replacement
	std::string m_replacement;
	std::string m_pickerSearch;
	std::string m_editedPath; // of the text field which is typed in
	std::string m_editedText;
	std::uint64_t m_gesture = 0;
	bool m_isMaterialShown = false; // brings the window to the front

	// assets
	std::vector<EditorAssets::Folder> m_folders; // what the list shows, it points into the assets of the host
	std::optional<std::pair<std::string, int>> m_foldersFor; // search and type they were made for
	std::string m_assetSearch;
	int m_typeFilter = 0; // 0: all, else the number of the AssetType
	std::string m_asset;
	AssetType m_assetType = AssetType::Data;
	bool m_isAssetShown = false;
	bool m_isScrollWanted = false; // to the chosen one in the list
	std::vector<std::uint64_t> m_users; // of the chosen asset
	std::optional<std::uint64_t> m_usersRevision;
	EditorThumbnails m_thumbnails;

	// imports
	EditorImport m_import;
	bool m_wasImporting = false;
	std::filesystem::path m_importRoot;
	std::filesystem::path m_importContent;
	std::function<void()> m_afterImport;
	std::vector<std::string> m_newFiles;
	bool m_wasFocused = false;
	std::filesystem::path m_scannedRoot;
};
