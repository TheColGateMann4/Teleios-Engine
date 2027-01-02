#pragma once
#include "Application.h"
#include "EditorDocument.h"
#include "EditorInspectorPanel.h"
#include "EditorProject.h"
#include "EditorTreePanel.h"
#include "Audio/AudioBus.h"
#include "Scene/ScenePicking.h"

#include <map>

class EditorCheck;

struct EditorOptions
{
	std::filesystem::path open; // a folder or a scene, empty for a new scene
	std::filesystem::path settingsFolder;
	bool isCheck = false; // edits, undoes, saves and compares by itself, then exits
	std::filesystem::path pictures; // folder of the pictures of a check
};

// the program which makes the scene files of games. It does not simulate and has no code of any game
class EditorApplication : public Application
{
	friend class EditorCheck;

public:
	// the project has to be the one whose content ContentPaths was set to
	EditorApplication(unsigned int width, unsigned int height, EditorProject project, EditorOptions options);
	virtual ~EditorApplication() override;

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private: // files
	void LoadProjectTypes();
	// a scene, or a folder with a new scene. Starts the program again for a project with other assets
	void OpenPath(const std::filesystem::path& path);
	void AskForScene();
	void AskForFolder();
	void NewScene();
	bool Save();
	bool SaveAs();
	// runs the action, after asking what to do with unsaved changes
	void RequestDiscard(std::function<void()> action);
	// at the start of the next frame, not while a panel is drawn
	void Defer(std::function<void()> action);
	bool HandleClose();
	void Restart(const std::filesystem::path& path);
	// one with that name for each which a scene names, so that saving keeps the name
	AudioBus* FindBus(std::string_view name);

private: // viewport
	Entity CreateViewCamera(Entity sceneCamera);
	void UpdateViewport(float deltaTime);
	void FocusSelection();
	void DrawMarks();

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

	EditorTreePanel m_treePanel;
	EditorInspectorPanel m_inspectorPanel;

	ScenePicker m_picker;
	Entity m_viewCamera;
	bool m_isLooking = false;
	std::uint64_t m_loadCount = 0; // of the last frame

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
