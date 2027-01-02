#pragma once
#include "Includes/CppIncludes.h"
#include "EditorGizmo.h"
#include "Ecs/Entity.h"

#include <deque>
#include <filesystem>
#include <functional>

class EditorApplication;
struct EditorAssetCheckState;
struct EditorWorldCheckState;

// pixels which differ between two pictures of one size, nothing if they can't be compared
std::optional<size_t> CountPictureDifferences(const std::filesystem::path& first, const std::filesystem::path& second, size_t* litPixels = nullptr);

// "Editor.exe -check": edits, undoes and saves by itself, compares the bytes of the saves and the pictures before a
// delete and after its undo, and ends the program. One step at a time, as frames go by
class EditorCheck
{
public:
	// without a scene of the caller it makes one of its own with a model, a primitive, a light and a decal.
	// The opened scene is never written to
	EditorCheck(EditorApplication& application, std::filesystem::path pictures, bool hasScene);

public:
	void Update();

private:
	void MakeScene();
	void Edit();
	void CompareBytes();
	void TakePicture(const char* name);
	void Delete();
	void ComparePictures();
	void ShowInterface();

	// a small map from nothing, by the commands of the editor
	void BuildMap();
	void CheckMap();
	void ShowHandles(GizmoMode mode);
	// with made up mouse input through the code of the real one: a press on a handle, and a release at another point
	void DragHandle(GizmoHandle handle);
	void MakeMarks();
	// the menu of the viewport and the picker of assets, which only show that they open
	void ShowMenu();
	void ShowPicker();
	// materials, assets and imports, see EditorAssetCheck.cpp. False after its last step
	bool UpdateAssets(unsigned int step);
	// large worlds, see EditorWorldCheck.cpp: a small world in the folder of the check, or only a look at an opened one
	void CheckWorld();
	void CheckOpenWorld();
	// false once the check ended
	void Finish();

	// makes a landscape with the brushes and made up mouse input, undoes and compares: EditorTerrainCheck.cpp
	void CheckTerrain();

	// queued actions, one of which runs in each frame: EditorCheckInput.cpp
	void OperateMenus();
	void ShowPanels();
	void Do(std::function<void()> action);
	void Wait(unsigned int frames);
	void Picture(const char* name);
	// an item of the window whose name starts with 'windowName', the topmost popup if that is empty
	void Click(std::string windowName, std::string label);
	void PressKey(unsigned int key);

	// into a file of the check, returns its bytes. The document keeps that path
	std::vector<std::byte> Save(const char* name);

	void Expect(bool isRight, const std::string& what);
	void Print(const std::string& text) const;

private:
	EditorApplication& m_application;
	std::filesystem::path m_pictures;
	std::filesystem::path m_folder; // for the files of the check
	bool m_hasScene;

	unsigned int m_step = 0;
	unsigned int m_waitedFrames = 0;
	unsigned int m_failed = 0;
	std::vector<std::byte> m_saved; // before the edits
	std::uint64_t m_dragged = 0; // the object of the handles
	std::deque<std::function<bool()>> m_actions; // true once one is done
	std::shared_ptr<EditorAssetCheckState> m_assets;
	std::shared_ptr<EditorWorldCheckState> m_worldCheck;
};
