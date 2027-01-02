#include "EditorUiLayout.h"

#include <algorithm>
#include <cmath>

using EditorUiValues::Length;
using EditorUiValues::Scales;

namespace
{
	// one direction of a drag: 'start' and 'end' are left and right, or top and bottom
	struct Axis
	{
		const std::optional<Length>& start;
		const std::optional<Length>& end;
		const std::optional<Length>& size;
		const Scales& scales;
		float offset;
		float contentSize;
		const char* startName;
		const char* endName;
		const char* sizeName;
	};

	// which edges move: -1 the start, 1 the end, 0 both
	void Drag(const Axis& axis, int edge, float delta, float step, std::vector<EditorUiLayout::Write>& result)
	{
		if (delta == 0.0f)
			return;

		const auto shifted = [&](const std::optional<Length>& value, float pixels, float change, const char* name)
			{
				const float from = value ? EditorUiValues::ToPixels(*value, axis.scales) : pixels;
				const std::string unit = value ? value->unit : std::string();

				result.push_back({ name, EditorUiValues::Format(EditorUiValues::FromPixels(from + change, unit, axis.scales, step)) });
			};

		const bool isStretched = axis.start && axis.end && !axis.size;
		const bool isFromEnd = axis.end && !axis.start;

		if (edge == 0)
		{
			if (isFromEnd)
				shifted(axis.end, 0.0f, -delta, axis.endName);
			else
				shifted(axis.start, axis.offset, delta, axis.startName);

			if (isStretched)
				shifted(axis.end, 0.0f, -delta, axis.endName);

			return;
		}

		if (isStretched)
		{
			shifted(edge < 0 ? axis.start : axis.end, 0.0f, edge < 0 ? delta : -delta, edge < 0 ? axis.startName : axis.endName);
			return;
		}

		// a size is never less than nothing, and what moves with it stops there too
		const float size = axis.size ? EditorUiValues::ToPixels(*axis.size, axis.scales) : axis.contentSize;
		const float change = (std::max)(edge * delta, -size);

		shifted(axis.size, axis.contentSize, change, axis.sizeName);

		// the other edge stays where it is
		if (edge < 0 && !isFromEnd)
			shifted(axis.start, axis.offset, -change, axis.startName);
		else if (edge > 0 && isFromEnd)
			shifted(axis.end, 0.0f, -change, axis.endName);
	}
}

UiView EditorUiLayout::Fit(const UiBounds& area, const Resolution& resolution, float margin)
{
	UiView view;

	if (resolution.width == 0 || resolution.height == 0)
	{
		view.width = static_cast<unsigned int>((std::max)(area.width, 1.0f));
		view.height = static_cast<unsigned int>((std::max)(area.height, 1.0f));
		view.x = std::round(area.x);
		view.y = std::round(area.y);

		return view;
	}

	view.width = resolution.width;
	view.height = resolution.height;

	const float width = (std::max)(area.width - margin * 2.0f, 1.0f);
	const float height = (std::max)(area.height - margin * 2.0f, 1.0f);

	view.scale = (std::min)({ width / static_cast<float>(view.width), height / static_cast<float>(view.height), 1.0f });
	view.x = std::round(area.x + (area.width - static_cast<float>(view.width) * view.scale) * 0.5f);
	view.y = std::round(area.y + (area.height - static_cast<float>(view.height) * view.scale) * 0.5f);

	return view;
}

EditorUiLayout::Point EditorUiLayout::ToLayout(const UiView& view, Point window)
{
	return { (window.x - view.x) / view.scale, (window.y - view.y) / view.scale };
}

UiBounds EditorUiLayout::ToWindow(const UiView& view, const UiBounds& layout)
{
	return { view.x + layout.x * view.scale, view.y + layout.y * view.scale, layout.width * view.scale, layout.height * view.scale };
}

bool EditorUiLayout::IsInside(const UiBounds& bounds, Point point)
{
	return point.x >= bounds.x && point.y >= bounds.y && point.x < bounds.x + bounds.width && point.y < bounds.y + bounds.height;
}

std::vector<std::pair<EditorUiLayout::Handle, EditorUiLayout::Point>> EditorUiLayout::GetHandles(const UiBounds& box)
{
	const float left = box.x;
	const float top = box.y;
	const float right = box.x + box.width;
	const float bottom = box.y + box.height;
	const float x = box.x + box.width * 0.5f;
	const float y = box.y + box.height * 0.5f;

	// the corners first, they win over the sides of a small box
	return
	{
		{ Handle::TopLeft, { left, top } }, { Handle::TopRight, { right, top } },
		{ Handle::BottomLeft, { left, bottom } }, { Handle::BottomRight, { right, bottom } },
		{ Handle::Left, { left, y } }, { Handle::Right, { right, y } },
		{ Handle::Top, { x, top } }, { Handle::Bottom, { x, bottom } }
	};
}

EditorUiLayout::Handle EditorUiLayout::FindHandle(const UiBounds& box, Point point, float radius)
{
	for (const auto& [handle, place] : GetHandles(box))
		if (std::abs(point.x - place.x) <= radius && std::abs(point.y - place.y) <= radius)
			return handle;

	return IsInside(box, point) ? Handle::Move : Handle::None;
}

std::vector<EditorUiLayout::Write> EditorUiLayout::Drag(const DragStart& start, Handle handle, float dx, float dy, float step)
{
	std::vector<Write> result;

	if (handle == Handle::None)
		return result;

	const Axis horizontal = { start.left, start.right, start.width, start.horizontal, start.offsetX, start.contentWidth, "left", "right", "width" };
	const Axis vertical = { start.top, start.bottom, start.height, start.vertical, start.offsetY, start.contentHeight, "top", "bottom", "height" };

	const bool isLeft = handle == Handle::Left || handle == Handle::TopLeft || handle == Handle::BottomLeft;
	const bool isRight = handle == Handle::Right || handle == Handle::TopRight || handle == Handle::BottomRight;
	const bool isTop = handle == Handle::Top || handle == Handle::TopLeft || handle == Handle::TopRight;
	const bool isBottom = handle == Handle::Bottom || handle == Handle::BottomLeft || handle == Handle::BottomRight;

	if (handle == Handle::Move || isLeft || isRight)
		::Drag(horizontal, handle == Handle::Move ? 0 : isLeft ? -1 : 1, dx, step, result);

	if (handle == Handle::Move || isTop || isBottom)
		::Drag(vertical, handle == Handle::Move ? 0 : isTop ? -1 : 1, dy, step, result);

	return result;
}

EditorUiLayout::Place EditorUiLayout::FindPlace(std::span<const UiBounds> boxes, const UiBounds& parent, Point point, bool isRow)
{
	Place place;

	for (const UiBounds& box : boxes)
	{
		const float middleX = box.x + box.width * 0.5f;
		const float middleY = box.y + box.height * 0.5f;

		// a row may wrap: what is on a line above comes before
		const bool isBefore = isRow ? point.y > box.y + box.height || (point.y >= box.y && point.x > middleX) : point.y > middleY;

		if (!isBefore)
			break;

		place.index++;
	}

	if (boxes.empty())
	{
		place.from = { parent.x, parent.y + 2.0f };
		place.to = { parent.x + parent.width, parent.y + 2.0f };

		return place;
	}

	const bool isAtEnd = place.index == boxes.size();
	const UiBounds& box = boxes[isAtEnd ? boxes.size() - 1 : place.index];

	if (isRow)
	{
		const float x = isAtEnd ? box.x + box.width : box.x;
		place.from = { x, box.y };
		place.to = { x, box.y + box.height };
	}
	else
	{
		const float y = isAtEnd ? box.y + box.height : box.y;
		place.from = { box.x, y };
		place.to = { box.x + box.width, y };
	}

	return place;
}
