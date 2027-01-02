#pragma once
#include "EditorUiDocument.h"
#include "EditorUiPreview.h"
#include "Assets/AssetIndex.h"
#include "Includes/CppIncludes.h"

#include <functional>
#include <map>
#include <set>

class Input;

// what the editor does while a UI document is edited: the picture in the free middle of the window, the tree, the
// inspector and the sample data, menus, keys and the questions about files. The logic is in the classes it holds
class EditorUiWorkspace
{
	friend class EditorUiCheck;

public:
	static constexpr const char* treeName = "Elements";
	static constexpr const char* inspectorName = "Element";
	static constexpr const char* samplesName = "Sample data";

	struct Services
	{
		HWND window = nullptr;
		std::function<void(std::function<void()>)> defer; // to the start of the next frame
		std::function<void(const std::string&)> report; // to the issues of the editor
		std::function<void(const std::filesystem::path&)> saved; // also opened ones
	};

	EditorUiWorkspace(UiSystem& ui, std::filesystem::path settingsFolder, Services services);

public:
	static bool IsUiFile(const std::filesystem::path& path);

	// whether the window shows the UI document and not the scene
	bool IsActive() const;
	void SetActive(bool isActive);
	bool IsOpen() const;
	bool IsModified() const;
	const EditorUiDocument& GetDocument() const;

public: // files
	// asks about unsaved changes first
	void Open(const std::filesystem::path& path);
	void New(const std::filesystem::path& folder);
	// 'then' runs once it was saved
	void Save(std::function<void()> then = {});
	void SaveAs(std::function<void()> then = {});
	// runs the action, after asking what to do with unsaved changes
	void RequestDiscard(std::function<void()> action);
	void Undo();
	void Redo();

public: // each frame
	// before everything which is drawn: the preview follows the document and the free part of the window
	void Update(unsigned int dockSpace, const Input& input, float deltaTime);
	// the panels, the marks in the picture and the questions
	void Draw(const std::vector<AssetInfo>& assets);
	// in the main menu bar: which document is shown, and how the picture of a UI document is shown
	void DrawModeBar();
	// menus which stand for Edit and Create of the scene
	void DrawMenus();
	void HandleKeys(const Input& input);

private: // canvas
	void UpdateCanvas(const Input& input);
	void DrawMarks();
	void DrawContextMenu();

private: // panels
	void DrawTree();
	void DrawInspector(const std::vector<AssetInfo>& assets);
	void DrawSamples();
	void DrawQuestions();

	void DrawElementMenu(size_t element);
	void DrawIdentity(size_t element, const std::vector<AssetInfo>& assets);
	void DrawEndpoint(size_t element);
	void DrawStyles(size_t element, const std::vector<AssetInfo>& assets);
	void DrawRuleList(size_t element);
	void DrawProperty(size_t element, const struct EditorUiProperty& property, const std::vector<AssetInfo>& assets);
	// a text field whose value is applied when it is left, also when it goes away with the selection
	void CommitText(const char* label, const std::string& current, std::function<void(const std::string&)> apply,
		const char* hint = nullptr, bool isMultiline = false);
	// applies what was typed into a field which was not drawn again
	void CommitGoneField();
	bool DrawTexturePicker(const char* name, const std::vector<AssetInfo>& assets, std::string& path);

	// a change of the document, after the panels are drawn
	void Later(std::function<void()> change);
	void SaveTo(const std::filesystem::path& path);
	// makes what is saved the document of this file
	void Load(const std::filesystem::path& path);

private:
	enum class Question
	{
		None,
		Discard,
		Overwrite,
		Reload
	};

	Services m_services;
	EditorUiDocument m_document;
	EditorUiPreview m_preview;
	EditorUiCanvas m_canvas;
	UiSystem& m_ui;

	bool m_isActive = false;
	bool m_wasDragging = false; // at the start of the frame, Escape which ends a drag is not for the selection
	bool m_reacts = false; // the document takes the mouse and keys, as in a game
	bool m_hasBackdrop = true;
	size_t m_resolution = 3;
	UiView m_view;
	UiBounds m_area; // the free middle of the window

	std::vector<std::function<void()>> m_changes;
	std::map<unsigned int, std::string> m_texts; // of fields which are typed into

	struct Typed
	{
		unsigned int id = 0;
		std::string text;
		std::string original;
		std::function<void(const std::string&)> apply;
		std::uint64_t revision = 0; // of the document it was typed for
		bool isDrawn = true;
	};

	std::optional<Typed> m_typed;
	std::set<std::string> m_collapsed; // paths of the branches of the tree
	std::string m_search;
	std::string m_newClass;
	std::string m_newAttribute;
	std::string m_newValue;
	std::string m_pickerSearch;
	std::optional<EditorUiEditing::StyleTarget> m_target; // none: the style attribute
	size_t m_shownSelection = static_cast<size_t>(-1);
	bool m_scrollsTree = false;
	std::uint64_t m_mergeKey = 1;

	Question m_question = Question::None;
	std::function<void()> m_pending; // waits for the answer about unsaved changes
	std::function<void()> m_afterSave;
	std::filesystem::path m_savePath;
	std::vector<std::filesystem::path> m_changedOnDisk; // which the user knows of
	float m_diskTime = 0.0f;
};
