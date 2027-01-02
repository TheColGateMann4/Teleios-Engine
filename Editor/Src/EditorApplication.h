#pragma once
#include "Application.h"
#include "EditorAssetTools.h"
#include "EditorAutosave.h"
#include "EditorCamera.h"
#include "EditorDocument.h"
#include "EditorEndpointsPanel.h"
#include "EditorGizmoTool.h"
#include "EditorInspectorPanel.h"
#include "EditorObjects.h"
#include "EditorProject.h"
#include "EditorSettingsPanel.h"
#include "EditorTerrainPanel.h"
#include "EditorTreePanel.h"
#include "EditorWorldWorkspace.h"
#include "Audio/AudioBus.h"
#include "Scene/ScenePicking.h"

#include <map>

class EditorCheck;
class EditorUiCheck;
class EditorUiWorkspace;

struct EditorOptions
{
	std::filesystem::path open; // a folder or a scene, empty for a new scene
	std::filesystem::path settingsFolder;
	bool isCheck = false; // edits, undoes, saves and compares by itself, then exits
	std::filesystem::path pictures; // folder of the pictures of a check
	std::filesystem::path restore; // a copy of the autosave which is opened at the start
	bool isUiCheck = false; // the check of the UI documents instead of the one of scenes, with isCheck
};

// the program which makes the scene files of games. It does not simulate and has no code of any game
class EditorApplication : public Application
{
	friend class EditorCheck;
	friend class EditorUiCheck;

public:
	// the project has to be the one whose content ContentPaths was set to
	EditorApplication(unsigned int width, unsigned int height, EditorProject project, EditorOptions options);
	virtual ~EditorApplication() override;

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private: // files
	void LoadProjectTypes();
	void LoadAssetList();
	void CreateAssetTools();
	void CreateWorld();
	void AskForWorld(bool isNew);
	// into a new file, of the open game or of the one whose folder it is in
	void NewWorld(const std::filesystem::path& file);
	void OpenWorld(const std::filesystem::path& file);
	// a scene, or a folder with a new scene. Starts the program again for a project with other assets
	void OpenPath(const std::filesystem::path& path);
	void AskForScene();
	void AskForFolder();
	// a scene is asked about before, a UI document by its own workspace
	void RequestOpen(const std::filesystem::path& path);
	void RequestExitAsking();
	// the file of the UI screen of a scene, in the UI editor
	void OpenUiScreen(const std::string& document);
	void NewScene();
	// 'then' runs once it was saved. Asks first if the file would lose something
	void Save(std::function<void()> then = {});
	void SaveAs(std::function<void()> then = {});
	void SaveTo(const std::filesystem::path& path);
	void DrawLossQuestion();
	// runs the action, after asking what to do with unsaved changes
	void RequestDiscard(std::function<void()> action);
	// at the start of the next frame, not while a panel is drawn
	void Defer(std::function<void()> action);
	bool HandleClose();
	void Restart(const std::filesystem::path& path, const std::filesystem::path& restore = {});
	// makes the project of the path the open one. False if the program is started again for it, or can't be
	bool UseProject(const std::filesystem::path& absolute, bool isFolder, const std::filesystem::path& restore = {});

private: // start and autosave
	std::filesystem::path GetAutosaveFolder() const;
	void PrepareStart();
	void DrawStartQuestion();
	void Restore(const EditorRecovery& recovery);
	// ends the program after changes were saved or given up
	void Exit();
	// one with that name for each which a scene names, so that saving keeps the name
	AudioBus* FindBus(std::string_view name);

private: // viewport
	Entity CreateViewCamera(Entity sceneCamera);
	void UpdateViewport(float deltaTime);
	// what the left button does in the viewport: the handles take it first, else it picks. Also with made up input
	void UseMouse(const GizmoInput& input, bool isAdding);
	ScreenView GetScreenView() const;
	// the brushes of terrain take the mouse instead of handles and picking, true while one is chosen
	bool UpdateBrushes(DirectX::XMFLOAT2 point, float deltaTime);
	DirectX::XMFLOAT2 GetMiddle() const; // of the window
	void FocusSelection();
	void DrawMarks();

private: // navigation
	EditorCameraPose GetCameraPose() const;
	void SetCameraPose(const EditorCameraPose& pose);
	// the selection, else what is in the middle of the window
	EditorSphere GetLookedAt();
	// orbiting and panning, true while the mouse is used by it
	bool UpdateNavigation(DirectX::XMFLOAT2 point);
	void ViewAlong(EditorAxisView view);
	void ChangeCameraSpeed(float notches);
	void DrawCameraSpeed(float deltaTime);
	// moves the camera to the selection if it is out of sight
	void LookAtNew();

private: // editing
	// items of a menu which makes objects, at the point of the window
	void DrawCreateMenu(DirectX::XMFLOAT2 point);
	void DrawEditItems(DirectX::XMFLOAT2 point);
	void Create(const std::string& name, DirectX::XMFLOAT2 point, std::string asset = {});
	void Settle();
	void Delete();
	void Paste();
	void Duplicate();
	void DrawViewportMenu();
	void DrawAssetPicker();
	void DrawDeleteQuestion();
	void DrawGizmoBar();
	void HandleEditKeys();

private: // interface
	void HandleKeys();
	void DrawMenu();
	void MakeLayout();
	void DrawIssues();
	void DrawProject();
	void DrawQuestion();
	void UpdateTitle();

private:
	EditorOptions m_options;
	EditorProject m_project;
	EditorSettings m_settings;
	std::vector<AssetInfo> m_assets;
	std::map<std::string, std::unique_ptr<AudioBus>, std::less<>> m_buses;

	std::unique_ptr<EditorDocument> m_document;
	std::unique_ptr<EditorCheck> m_check;
	std::unique_ptr<EditorUiCheck> m_uiCheck;
	std::unique_ptr<EditorUiWorkspace> m_uiEditor; // of UI documents, the scene stays open behind it

	EditorTreePanel m_treePanel;
	EditorInspectorPanel m_inspectorPanel;
	EditorEndpointsPanel m_endpointsPanel;
	EditorSettingsPanel m_settingsPanel;
	EditorTerrainPanel m_terrain;

	std::unique_ptr<EditorAutosave> m_autosave; // none in a check
	std::vector<EditorRecovery> m_recoveries; // asked about at the start
	std::filesystem::path m_lastScene; // offered at the start
	std::unique_ptr<EditorAssetTools> m_assetTools;
	std::unique_ptr<EditorWorldWorkspace> m_world;

	ScenePicker m_picker;
	Entity m_viewCamera;
	bool m_isLooking = false;

	enum class Navigation
	{
		None,
		Orbit,
		Pan
	};

	Navigation m_navigation = Navigation::None;
	DirectX::XMFLOAT3 m_pivot = {};
	DirectX::XMFLOAT2 m_navigationPoint = {};
	float m_speedShownFor = 0.0f;
	unsigned int m_framesToLook = 0; // until the camera looks at what was made
	std::uint64_t m_loadCount = 0; // of the last frame

	EditorGizmoTool m_gizmo;
	EditorClipboard m_clipboard;

	bool m_showsIcons = true;
	bool m_showsGrid = true;
	bool m_showsAllShapes = false; // not only of the selected ones

	// objects which were just made and have to stand on what was under them
	struct Settling
	{
		std::vector<std::uint64_t> ids;
		float height = 0.0f;
		unsigned int frames = 0;
	};

	std::optional<Settling> m_settling;

	// a short right click opens the menu of the viewport, holding it flies
	DirectX::XMFLOAT2 m_rightPoint = {};
	float m_rightMoved = 0.0f;
	float m_rightTime = 0.0f;
	std::optional<DirectX::XMFLOAT2> m_menuPoint; // to open it at
	DirectX::XMFLOAT2 m_contextPoint = {};

	// of the model or prefab which is chosen
	struct Choice
	{
		std::string name;
		AssetType type = AssetType::Model;
		DirectX::XMFLOAT2 point = {};
	};

	std::optional<Choice> m_choice;
	bool m_isChoiceNew = false;
	std::string m_choiceSearch;

	std::vector<std::string> m_deleteLosses; // asked about while not empty
	std::function<void()> m_afterSave;
	std::optional<std::filesystem::path> m_lossPath; // the save which waits for an answer

	// entities without a mesh, which are marked in the viewport
	std::vector<Entity> m_markers;
	std::uint64_t m_markerHierarchy = 0;
	std::uint64_t m_markerTree = 0;

	std::vector<std::function<void()>> m_deferred;
	std::function<void()> m_pendingAction; // waits for the answer about unsaved changes
	bool m_isAsking = false;

	bool m_isLayoutMade = false;
	bool m_isLayoutReset = false;
	size_t m_shownIssues = 0;
	std::wstring m_title;
};
