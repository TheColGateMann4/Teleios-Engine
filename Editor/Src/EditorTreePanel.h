#pragma once
#include "EditorTree.h"

// the window with the hierarchy
class EditorTreePanel
{
public:
	static constexpr const char* name = "Scene";

public:
	void Draw(EditorDocument& document, const std::function<void()>& focusSelection, const std::function<void()>& drawEditItems);

	// opens what is above it and scrolls to it in the next Draw
	void ScrollTo(EditorDocument& document, std::uint64_t id);

	void StartRename(std::uint64_t id);

	void Reset();

	// of a double click on a row
	void SetOpenAction(std::function<void(std::uint64_t id)> open) { m_open = std::move(open); }

	// rows which are shown in another colour, as something is wrong with them
	std::function<bool(std::uint64_t id)> isMarked;

	// for further things which can be dropped onto a row
	std::function<void(std::uint64_t id)> acceptDrop;

private:
	void DrawRow(EditorDocument& document, const std::vector<EditorTree::Row>& rows, size_t index, const std::function<void()>& focusSelection,
		const std::function<void()>& drawEditItems);
	void Click(EditorDocument& document, const std::vector<EditorTree::Row>& rows, size_t index);
	void AcceptDrop(EditorDocument& document, std::optional<std::uint64_t> parent);

private:
	EditorTree m_tree;
	std::string m_search;
	std::string m_rename;
	std::optional<std::uint64_t> m_renamed;
	bool m_isRenameNew = false;
	std::optional<std::uint64_t> m_scrollTo;
	std::optional<std::uint64_t> m_anchor; // where a selection with Shift starts

	std::function<void(std::uint64_t)> m_open;

	// done after the rows are drawn
	std::function<void()> m_change;
};
