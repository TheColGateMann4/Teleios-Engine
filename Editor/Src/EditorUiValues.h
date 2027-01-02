#pragma once
#include <array>
#include <optional>
#include <string>
#include <string_view>

// values of style sheets as an editor takes them apart and writes them. No ImGui
namespace EditorUiValues
{
	// such as "12.5dp", "50%" or "0"
	struct Length
	{
		float value = 0.0f;
		std::string unit; // "dp", "px", "%", "vw", "vh", "em" or empty for 0
	};

	// what one unit of each kind is in pixels of the layout
	struct Scales
	{
		float pixelRatio = 1.0f; // pixels of one dp
		float basis = 0.0f; // of 100%
		float viewWidth = 0.0f;
		float viewHeight = 0.0f;
		float fontSize = 16.0f;
	};

	// nothing for words such as "auto" and for calculations
	std::optional<Length> ParseLength(std::string_view text);
	std::string FormatNumber(float value);
	std::string Format(const Length& length);

	float ToPixels(const Length& length, const Scales& scales);
	// in the unit, rounded to steps which suit it times 'step'
	Length FromPixels(float pixels, const std::string& unit, const Scales& scales, float step = 1.0f);

	// "#rgb", "#rgba", "#rrggbb", "#rrggbbaa", "rgb(...)" and "rgba(...)" with 0 to 255, and a few names. From 0 to 1
	std::optional<std::array<float, 4>> ParseColor(std::string_view text);
	// "#rrggbb", with the alpha behind it if it is not opaque
	std::string FormatColor(const std::array<float, 4>& color);
}
