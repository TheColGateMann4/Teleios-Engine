#include "EditorUiValues.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <vector>

namespace
{
	std::string_view Trim(std::string_view text)
	{
		while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
			text.remove_prefix(1);

		while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
			text.remove_suffix(1);

		return text;
	}

	float GetUnitSize(const std::string& unit, const EditorUiValues::Scales& scales)
	{
		if (unit == "dp")
			return scales.pixelRatio;

		if (unit == "%")
			return scales.basis / 100.0f;

		if (unit == "vw")
			return scales.viewWidth / 100.0f;

		if (unit == "vh")
			return scales.viewHeight / 100.0f;

		if (unit == "em")
			return scales.fontSize;

		return 1.0f;
	}

	int HexDigit(char c)
	{
		if (c >= '0' && c <= '9')
			return c - '0';

		if (c >= 'a' && c <= 'f')
			return c - 'a' + 10;

		if (c >= 'A' && c <= 'F')
			return c - 'A' + 10;

		return -1;
	}
}

std::optional<EditorUiValues::Length> EditorUiValues::ParseLength(std::string_view text)
{
	text = Trim(text);

	if (text.starts_with('+'))
		text.remove_prefix(1);

	Length result;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), result.value, std::chars_format::fixed);

	if (error != std::errc())
		return std::nullopt;

	result.unit = std::string(end, text.data() + text.size());

	constexpr std::string_view units[] = { "", "dp", "px", "%", "vw", "vh", "em", "rem", "pt" };

	if (std::ranges::find(units, std::string_view(result.unit)) == std::end(units) || !std::isfinite(result.value))
		return std::nullopt;

	return result;
}

std::string EditorUiValues::FormatNumber(float value)
{
	// at most two places, without zeros behind them
	std::string result = std::format("{:.2f}", value);

	while (result.ends_with('0'))
		result.pop_back();

	if (result.ends_with('.'))
		result.pop_back();

	return result == "-0" ? "0" : result;
}

std::string EditorUiValues::Format(const Length& length)
{
	return FormatNumber(length.value) + length.unit;
}

float EditorUiValues::ToPixels(const Length& length, const Scales& scales)
{
	return length.value * GetUnitSize(length.unit, scales);
}

EditorUiValues::Length EditorUiValues::FromPixels(float pixels, const std::string& unit, const Scales& scales, float step)
{
	const std::string used = unit.empty() ? "dp" : unit;
	const float size = GetUnitSize(used, scales);

	// percentages and the like are fine in tenths, lengths in whole ones
	const float fine = used == "%" || used == "vw" || used == "vh" || used == "em" ? 0.1f : 1.0f;
	const float grid = fine * (std::max)(step, 1.0f);
	const float value = size > 0.0f ? pixels / size : 0.0f;

	return { std::round(value / grid) * grid, used };
}

std::optional<std::array<float, 4>> EditorUiValues::ParseColor(std::string_view text)
{
	text = Trim(text);

	std::array<float, 4> result = { 0.0f, 0.0f, 0.0f, 1.0f };

	if (text.starts_with('#'))
	{
		text.remove_prefix(1);

		const bool isShort = text.size() == 3 || text.size() == 4;

		if (!isShort && text.size() != 6 && text.size() != 8)
			return std::nullopt;

		const size_t width = isShort ? 1 : 2;

		for (size_t i = 0; i * width < text.size(); i++)
		{
			const int high = HexDigit(text[i * width]);
			const int low = isShort ? high : HexDigit(text[i * width + 1]);

			if (high < 0 || low < 0)
				return std::nullopt;

			result[i] = static_cast<float>(high * 16 + low) / 255.0f;
		}

		return result;
	}

	if (text.starts_with("rgb"))
	{
		const size_t open = text.find('(');

		if (open == std::string_view::npos || !text.ends_with(')'))
			return std::nullopt;

		std::string_view values = text.substr(open + 1, text.size() - open - 2);
		size_t count = 0;

		while (!values.empty() && count < 4)
		{
			const size_t comma = values.find(',');
			const std::string_view part = Trim(values.substr(0, comma));
			float value = 0.0f;

			if (std::from_chars(part.data(), part.data() + part.size(), value).ec != std::errc())
				return std::nullopt;

			result[count++] = std::clamp(value / 255.0f, 0.0f, 1.0f);
			values = comma == std::string_view::npos ? std::string_view() : values.substr(comma + 1);
		}

		return count >= 3 ? std::optional(result) : std::nullopt;
	}

	if (text == "transparent")
		return std::array<float, 4>{ 0.0f, 0.0f, 0.0f, 0.0f };

	if (text == "white")
		return std::array<float, 4>{ 1.0f, 1.0f, 1.0f, 1.0f };

	if (text == "black")
		return result;

	return std::nullopt;
}

std::string EditorUiValues::FormatColor(const std::array<float, 4>& color)
{
	int channels[4] = {};

	for (size_t i = 0; i < 4; i++)
		channels[i] = static_cast<int>(std::lround(std::clamp(color[i], 0.0f, 1.0f) * 255.0f));

	std::string result = std::format("#{:02x}{:02x}{:02x}", channels[0], channels[1], channels[2]);

	if (channels[3] != 255)
		result += std::format("{:02x}", channels[3]);

	return result;
}
