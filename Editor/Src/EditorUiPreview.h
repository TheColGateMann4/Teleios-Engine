#pragma once
#include "EditorUiEditing.h"
#include "EditorUiLayout.h"
#include "Ui/UiPreviewModel.h"
#include "Ui/UiSystem.h"

#include <filesystem>
#include <set>

// the UI document as the game shows it, in the UiSystem of the application: loaded again after each change, with
// sample values in the place of those of the game. No ImGui and nothing which needs a GPU
class EditorUiPreview
{
public:
	// a rule of the sheets which applies to an element
	struct RuleUse
	{
		EditorUiEditing::StyleTarget target;
		std::string selector;
		std::string label; // sheet and line
		size_t line = 0; // in the file
		size_t count = 0; // elements of the document which it applies to
		bool matches = false; // the asked element
	};

	// sample values are kept in 'settingsFolder', one file for each document
	EditorUiPreview(UiSystem& ui, std::filesystem::path settingsFolder);

public:
	// loads the document if it changed since. False if the library can't, and what was shown stays
	bool Refresh(const EditorUiDocument& document);
	void Close();
	void SetShown(bool isShown);
	bool IsLoaded() const;
	// a plain background behind the document, instead of what is behind the window
	void SetBackdrop(bool isShown);

public: // elements of the loaded document, by their place in the source. Pixels of the layout
	// invalid for what is not shown
	UiElement FindElement(size_t node) const;
	std::vector<UiElement> FindElements(size_t node) const;
	// the element on top at a point, the body where there is nothing else
	size_t Pick(const UiSource& source, EditorUiLayout::Point point) const;
	bool IsAbsolute(size_t node) const;
	std::optional<EditorUiLayout::DragStart> ReadDragStart(size_t node) const;
	// what "50%" or "3dp" of a property of the element is in pixels
	EditorUiValues::Scales GetScales(size_t node) const;

public: // rules
	const std::vector<RuleUse>& GetRules(const EditorUiDocument& document, size_t node);
	// the rule which gave a computed value, nothing for values of elements and of the engine
	std::optional<EditorUiEditing::StyleTarget> FindRule(const EditorUiDocument& document, const UiStyleValue& value) const;

public: // sample values
	std::vector<UiPreviewModelInfo> GetModels() const;
	void SetValue(const std::string& model, const std::string& name, const UiValue& value);
	void SetListSize(const std::string& model, const std::string& list, size_t rows);
	void SetCell(const std::string& model, const std::string& list, size_t row, const std::string& column, const UiValue& value);
	// commands which the document called, the latest last
	const std::vector<std::string>& GetCommands() const;

	// warnings and errors of the library which were not told before
	std::vector<std::string> TakeMessages();

private:
	void LoadSamples(const EditorUiDocument& document);
	void SaveSamples() const;
	std::filesystem::path GetSampleFile() const;
	UiElement GetContainingBlock(const UiElement& element) const;

private:
	UiSystem& m_ui;
	std::filesystem::path m_settingsFolder;
	UiPreviewModel m_models;

	UiDocument m_document;
	UiDocument m_backdrop;
	bool m_showsBackdrop = false;
	bool m_isShown = true;

	std::filesystem::path m_path; // of the loaded document
	std::vector<std::string> m_files; // whose content stands in for the files
	std::uint64_t m_revision = 0;
	std::vector<std::string> m_modelNames; // of the document
	std::vector<std::string> m_commands;
	std::set<std::string> m_told;
	std::vector<std::string> m_messages;

	std::vector<RuleUse> m_rules;
	std::uint64_t m_rulesRevision = 0;
	size_t m_rulesNode = 0;
};

// what the mouse does in the picture: a click selects, a drag moves or resizes what is absolute and reorders the rest
class EditorUiCanvas
{
public:
	struct Input
	{
		EditorUiLayout::Point point; // in the layout
		bool isPressed = false; // in the picture, and free for it
		bool isDown = false;
		bool isCancelled = false;
		float step = 1.0f; // of moves and sizes, in the unit of the property
		float handleRadius = 6.0f; // in the layout
		float dragThreshold = 4.0f;
	};

	void Update(EditorUiDocument& document, EditorUiPreview& preview, const Input& input);
	void Reset();

	// arrows: moves the selected element with position: absolute. One step of the history
	bool Nudge(EditorUiDocument& document, EditorUiPreview& preview, float dx, float dy, float step);

	bool IsDragging() const;
	// where the reordered element would go
	const std::optional<EditorUiLayout::Place>& GetPlace() const;

private:
	// where a changed property is written: to the rule which gives it if that is of this element alone
	struct Target
	{
		std::string property;
		EditorUiEditing::StyleTarget target;
	};

	std::vector<Target> FindTargets(const EditorUiDocument& document, EditorUiPreview& preview, size_t node) const;
	bool Apply(EditorUiDocument& document, size_t node, const std::vector<Target>& targets,
		const std::vector<EditorUiLayout::Write>& writes, std::uint64_t mergeKey) const;
	void FindPlace(const EditorUiDocument& document, const EditorUiPreview& preview, EditorUiLayout::Point point);

private:
	enum class State
	{
		Idle,
		Pressed,
		Moving,
		Reordering
	};

	State m_state = State::Idle;
	EditorUiLayout::Handle m_handle = EditorUiLayout::Handle::None;
	EditorUiLayout::Point m_start;
	EditorUiLayout::DragStart m_drag;
	std::vector<Target> m_targets;
	std::string m_element; // path of the dragged one
	std::string m_clicked; // what a press without a drag selects
	std::uint64_t m_mergeKey = 1;
	std::uint64_t m_revision = 0; // before the drag
	std::uint64_t m_written = 0; // after the last write

	std::optional<EditorUiLayout::Place> m_place;
	size_t m_parent = 0; // of m_place
};
