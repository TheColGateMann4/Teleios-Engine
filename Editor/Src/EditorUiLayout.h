#pragma once
#include "EditorUiValues.h"
#include "Ui/UiSystem.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

// where the preview of a UI document is shown and what dragging in it means. Numbers only, no ImGui
namespace EditorUiLayout
{
	struct Resolution
	{
		const char* label;
		unsigned int width; // 0 for the size of the free part of the window
		unsigned int height;
	};

	inline constexpr Resolution resolutions[] =
	{
		{ "Free", 0, 0 },
		{ "1280x720", 1280, 720 },
		{ "1600x900", 1600, 900 },
		{ "1920x1080", 1920, 1080 },
		{ "1920x1200 (16:10)", 1920, 1200 },
		{ "2560x1080 (21:9)", 2560, 1080 },
		{ "2560x1440", 2560, 1440 },
		{ "3440x1440 (21:9)", 3440, 1440 },
		{ "3840x2160", 3840, 2160 }
	};

	struct Point
	{
		float x = 0.0f;
		float y = 0.0f;
	};

	// the output of that size in the middle of 'area' of the window, as large as it fits, and never larger than itself
	UiView Fit(const UiBounds& area, const Resolution& resolution, float margin);
	Point ToLayout(const UiView& view, Point window);
	UiBounds ToWindow(const UiView& view, const UiBounds& layout);
	bool IsInside(const UiBounds& bounds, Point point);

	enum class Handle
	{
		None,
		Move,
		Left,
		Right,
		Top,
		Bottom,
		TopLeft,
		TopRight,
		BottomLeft,
		BottomRight
	};

	// the eight points of a box at which it is resized, and the box itself for a move
	std::vector<std::pair<Handle, Point>> GetHandles(const UiBounds& box);
	Handle FindHandle(const UiBounds& box, Point point, float radius);

	// of an element with position: absolute when a drag starts
	struct DragStart
	{
		std::optional<EditorUiValues::Length> left, top, right, bottom, width, height; // none for "auto"
		EditorUiValues::Scales horizontal; // basis is the width of the containing block
		EditorUiValues::Scales vertical;
		float offsetX = 0.0f; // of the margin box from the padding box of the containing block, in pixels
		float offsetY = 0.0f;
		float contentWidth = 0.0f; // in pixels
		float contentHeight = 0.0f;
	};

	struct Write
	{
		std::string property;
		std::string value;
	};

	// the properties which a drag of 'handle' by pixels of the layout changes, in the units which they have
	std::vector<Write> Drag(const DragStart& start, Handle handle, float dx, float dy, float step);

	// where an element which is dragged among others would go
	struct Place
	{
		size_t index = 0; // among 'boxes'
		Point from; // of a line which shows it
		Point to;
	};

	// 'boxes' are those of the other children of the parent, in order, laid out in a row or one below the other
	Place FindPlace(std::span<const UiBounds> boxes, const UiBounds& parent, Point point, bool isRow);
}
