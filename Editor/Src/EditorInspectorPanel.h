#pragma once
#include "EditorInspection.h"
#include "EditorRotation.h"
#include "EditorUiScreen.h"
#include "Assets/AssetIndex.h"

#include <span>

// the window with the components of the selected entities
class EditorInspectorPanel
{
public:
	static constexpr const char* name = "Inspector";

public:
	// the assets of the project, for their pickers
	void Draw(EditorDocument& document, std::span<const AssetInfo> assets);

	void Reset();

	// for the field of a UiDocument component
	void SetUiScreen(EditorUiScreen uiScreen) { m_uiScreen = std::move(uiScreen); }

	// drawn above the components, and instead of the control of a field for which it returns true
	std::function<void()> drawHeader;
	std::function<bool(const std::string& component, const EditorField& field)> drawOwnField;

private:
	struct List
	{
		size_t count = 0;
		size_t minCount = 0;
		size_t maxCount = 0;
	};

private:
	void Update(const EditorDocument& document);
	void DrawName(EditorDocument& document);
	void DrawComponent(EditorDocument& document, const EditorComponentView& view, std::span<const AssetInfo> assets);
	// false for a group which is closed, its parts are not drawn then
	bool DrawField(EditorDocument& document, const std::string& component, const EditorField& field, std::span<const AssetInfo> assets);
	void DrawNumbers(EditorDocument& document, const std::string& component, const EditorField& field);
	void DrawEntity(EditorDocument& document, const std::string& component, const EditorField& field);
	void DrawAsset(EditorDocument& document, const std::string& component, const EditorField& field, std::span<const AssetInfo> assets);
	void DrawText(EditorDocument& document, const std::string& component, const EditorField& field);
	void DrawAdd(EditorDocument& document);

	// changes of one field while the mouse is held are one step of undo
	std::uint64_t GetMergeKey(const std::string& component, const std::string& path) const;

	// after the controls are drawn, since a change makes the views again. With the field it is of, so that what is
	// refused is said there
	void Change(std::function<void()> change, std::string field = {});
	// under the row of the field
	void DrawRefusal(const std::string& field);

private:
	std::vector<EditorComponentView> m_views;
	std::vector<std::string> m_addable;
	std::vector<ComponentAccess::Refused> m_refusedTypes;
	std::optional<std::uint64_t> m_revision;
	std::uint64_t m_loadCount = 0;

	std::map<std::string, List> m_lists; // of the component which is drawn, by path
	EditorRotationMemory m_rotations;
	std::uint64_t m_gesture = 0;

	std::string m_editedKey; // of the text field which is typed in
	std::string m_editedText;
	std::string m_entityName;
	std::string m_search; // of the open picker
	EditorUiScreen m_uiScreen;

	struct PendingChange
	{
		std::function<void()> apply;
		std::string field;
	};

	std::vector<PendingChange> m_changes;

	std::string m_refusedField; // whose last change was refused
	std::string m_refusal;
	std::vector<std::uint64_t> m_refusedSelection;
};
