#pragma once
#include "EditorUiDocument.h"

#include <set>

// what an editor does with the elements and styles of a document. Each is one step of its history. No ImGui
namespace EditorUiEditing
{
	enum class Kind
	{
		Panel,
		Text,
		Button,
		Image,
		Input,
		Checkbox,
		Slider,
		DropDown,
		List
	};

	const char* GetLabel(Kind kind);

	// the children of an element which are elements, in order
	std::vector<size_t> GetChildren(const UiSource& source, size_t element);
	// it is in the body, and can be moved, removed and copied
	bool IsMovable(const UiSource& source, size_t element);
	// elements are added into it, not beside it
	bool IsContainer(const UiSource& source, size_t element);

	// into 'target' if it is a container, else behind it, the body without one. The new element is selected
	bool Add(EditorUiDocument& document, size_t target, Kind kind);
	bool Remove(EditorUiDocument& document, size_t element);
	bool Duplicate(EditorUiDocument& document, size_t element);
	// into a new <div> at its place
	bool Wrap(EditorUiDocument& document, size_t element);
	// 'index' is the position among the children of 'parent' without the moved one
	bool Move(EditorUiDocument& document, size_t element, size_t parent, size_t index);

	bool SetText(EditorUiDocument& document, size_t element, std::string_view text);
	// an empty value removes the attribute
	bool SetAttribute(EditorUiDocument& document, size_t element, std::string_view name, std::string_view value);
	std::vector<std::string> GetClasses(const UiSource& source, size_t element);
	bool SetClass(EditorUiDocument& document, size_t element, std::string_view name, bool isSet);
	// class names which selectors of the sheets use
	std::set<std::string> GetSheetClasses(const EditorUiDocument& document);
	bool SetEndpoint(EditorUiDocument& document, size_t element, std::string_view name, std::string_view event);
	// the endpoint-event attribute with that event added or taken away, starting from what the element has without one
	std::string ToggleEndpointEvent(const UiSource& source, size_t element, std::string_view event);
	bool SetEndpointValue(EditorUiDocument& document, size_t element, std::string_view key, std::string_view value);

	// where a change of a style goes: the style attribute of the element, or a rule
	struct StyleTarget
	{
		bool isRule = false;
		size_t sheet = 0; // of EditorUiDocument::GetSheets
		std::string rule; // path of UiStyleSource
	};

	// an empty value removes the property. With a merge key the changes of a drag are one step
	bool SetStyle(EditorUiDocument& document, size_t element, const StyleTarget& target, std::string_view property, std::string_view value,
		std::uint64_t mergeKey = 0);
	// at the end of the sheet. The result is its target, nothing if the selector can't be written
	std::optional<StyleTarget> AddRule(EditorUiDocument& document, size_t sheet, std::string_view selector);

	// what may surprise about this element: an id which is used twice, text which the game fills, endpoints
	std::vector<std::string> GetWarnings(const UiSource& source, size_t element);

	struct Row
	{
		size_t element = 0;
		size_t depth = 0;
		std::string label; // tag, id, classes and the start of the text
		bool hasChildren = false;
	};

	// the body and what is in it, without what is inside of the collapsed ones (by path). With a search only what
	// matches and what is around it, collapsed or not
	std::vector<Row> GetRows(const UiSource& source, std::string_view search, const std::set<std::string>& collapsed = {});
}
