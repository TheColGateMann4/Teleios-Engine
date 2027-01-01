#pragma once
#include "UiElement.h"

#include <cstddef>
#include <functional>
#include <vector>

// a scrolling list of many rows of one height, of which only the visible ones exist. The container needs a height and
// "overflow-y: auto". Made by UiSystem::CreateVirtualList, which also updates it while it is kept
class UiVirtualList
{
public:
	// 'create' fills a new row once, such as with markup and listeners. 'bind' shows an item in a row, and is called
	// whenever the row gets another item
	using CreateRow = std::function<void(UiElement row)>;
	using BindRow = std::function<void(UiElement row, size_t index)>;

public:
	UiVirtualList(UiElement container, float rowHeight, CreateRow create, BindRow bind);

public:
	void SetCount(size_t count);
	size_t GetCount() const { return m_count; }

	// binds all visible rows again, after the items changed
	void Refresh();

	// index of the item which a row shows, or the count for an element which is none of the rows
	size_t GetIndex(const UiElement& row) const;

	void ScrollTo(size_t index);

	size_t GetRowCount() const { return m_rows.size(); }

	// 'ratio' is pixels per dp. Called by UiSystem
	void Update(float ratio);

private:
	struct Row
	{
		UiElement element;
		size_t index = static_cast<size_t>(-1);
	};

private:
	UiElement m_container;
	UiElement m_spacer;
	CreateRow m_create;
	BindRow m_bind;
	std::vector<Row> m_rows;
	size_t m_count = 0;
	float m_rowHeight; // in dp
	float m_ratio = 1.0f;
};
