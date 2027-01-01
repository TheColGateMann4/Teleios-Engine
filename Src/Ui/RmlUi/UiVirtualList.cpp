#include "RmlUiInternal.h"

#include <algorithm>
#include <cmath>

UiVirtualList::UiVirtualList(UiElement container, float rowHeight, CreateRow create, BindRow bind)
	:
	m_container(std::move(container)),
	m_create(std::move(create)),
	m_bind(std::move(bind)),
	m_rowHeight(rowHeight)
{
	// gives the container the scroll height of all rows, and places them
	m_spacer = m_container.AppendChild("div");
	m_spacer.SetStyle("position", "relative");
	m_spacer.SetStyle("display", "block");
	m_spacer.SetStyle("height", "0dp");
}

void UiVirtualList::SetCount(size_t count)
{
	if (count == m_count || !m_spacer.IsValid())
		return;

	m_count = count;
	m_spacer.SetStyle("height", std::to_string(m_rowHeight * static_cast<float>(count)) + "dp");
	Refresh();
}

void UiVirtualList::Refresh()
{
	for (Row& row : m_rows)
		row.index = static_cast<size_t>(-1);
}

size_t UiVirtualList::GetIndex(const UiElement& element) const
{
	for (const Row& row : m_rows)
		if (row.element == element)
			return row.index;

	return m_count;
}

void UiVirtualList::ScrollTo(size_t index)
{
	if (m_container.IsValid())
		m_container.SetScrollTop(m_rowHeight * m_ratio * static_cast<float>(index));
}

void UiVirtualList::Update(float ratio)
{
	if (!m_container.IsValid() || !m_spacer.IsValid() || !m_container.IsVisible())
		return;

	m_ratio = ratio;

	const float rowPixels = m_rowHeight * ratio;
	const float viewHeight = m_container.GetClientHeight();

	// before the first layout the container has no height
	if (viewHeight <= 0.0f || rowPixels <= 0.0f)
		return;

	// one more at each end, so nothing is missing while it scrolls
	const size_t needed = std::min(m_count, static_cast<size_t>(viewHeight / rowPixels) + 3);

	while (m_rows.size() < needed)
	{
		Row row;
		row.element = m_spacer.AppendChild("div");
		row.element.SetStyle("position", "absolute");
		row.element.SetStyle("display", "block");
		row.element.SetStyle("left", "0dp");
		row.element.SetStyle("right", "0dp");
		row.element.SetStyle("height", std::to_string(m_rowHeight) + "dp");
		m_create(row.element);
		m_rows.push_back(std::move(row));
		Refresh();
	}

	if (m_rows.empty())
		return;

	const size_t first = static_cast<size_t>(std::max(0.0f, std::floor(m_container.GetScrollTop() / rowPixels) - 1.0f));

	// an item stays in the same row while it is visible, so scrolling binds only the rows which come in
	for (size_t offset = 0; offset < m_rows.size(); offset++)
	{
		const size_t index = first + offset;
		Row& row = m_rows[index % m_rows.size()];

		if (index >= m_count)
		{
			row.element.SetStyle("visibility", "hidden");
			row.index = static_cast<size_t>(-1);
			continue;
		}

		if (row.index == index)
			continue;

		row.index = index;
		row.element.SetStyle("visibility", "visible");
		row.element.SetStyle("top", std::to_string(m_rowHeight * static_cast<float>(index)) + "dp");
		m_bind(row.element, index);
	}
}
