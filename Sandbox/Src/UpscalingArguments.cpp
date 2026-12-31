#include "UpscalingArguments.h"

#include "Macros/ErrorMacros.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <span>
#include <utility>

namespace
{
	template<class Value>
	using Names = std::pair<const char*, Value>;

	constexpr Names<UpscalerType> upscalerNames[] = { { "none", UpscalerType::None }, { "dlss", UpscalerType::DLSS } };

	constexpr Names<UpscalerQuality> qualityNames[] =
	{
		{ "auto", UpscalerQuality::Auto },
		{ "nativeaa", UpscalerQuality::NativeAA },
		{ "dlaa", UpscalerQuality::NativeAA },
		{ "quality", UpscalerQuality::Quality },
		{ "balanced", UpscalerQuality::Balanced },
		{ "performance", UpscalerQuality::Performance },
		{ "ultraperformance", UpscalerQuality::UltraPerformance }
	};

	constexpr Names<DlssPreset> presetNames[] =
	{
		{ "default", DlssPreset::Default },
		{ "e", DlssPreset::E },
		{ "f", DlssPreset::F },
		{ "j", DlssPreset::J },
		{ "k", DlssPreset::K },
		{ "l", DlssPreset::L },
		{ "m", DlssPreset::M }
	};

	constexpr Names<UpscalerExposure> exposureNames[] = { { "automatic", UpscalerExposure::Automatic }, { "scene", UpscalerExposure::Scene } };

	[[noreturn]] void Reject(const std::string& message)
	{
		THROW_INTERNAL_ERROR(message.c_str());
	}

	// at spaces, quotes keep a path with spaces together
	std::vector<std::string> Split(std::string_view commandLine)
	{
		std::vector<std::string> words;
		std::string word;
		bool isQuoted = false;
		bool hasWord = false;

		for (const char character : commandLine)
		{
			if (character == '"')
			{
				isQuoted = !isQuoted;
				hasWord = true;
			}
			else if (!isQuoted && (character == ' ' || character == '\t'))
			{
				if (hasWord)
					words.push_back(std::move(word));

				word.clear();
				hasWord = false;
			}
			else
			{
				word.push_back(character);
				hasWord = true;
			}
		}

		if (hasWord)
			words.push_back(std::move(word));

		return words;
	}

	template<class Value, size_t count>
	Value ParseName(const std::string& argument, const std::string& text, const Names<Value>(&names)[count])
	{
		std::string lower = text;

		for (char& character : lower)
			character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

		std::string valid;

		for (const Names<Value>& name : names)
		{
			if (lower == name.first)
				return name.second;

			valid += valid.empty() ? name.first : std::string(", ") + name.first;
		}

		Reject("\"" + argument + " " + text + "\" isn't known, valid are: " + valid);
	}

	template<class Number>
	Number ParseNumber(const std::string& argument, const std::string& text, Number minimum, Number maximum)
	{
		Number value = {};
		const std::from_chars_result result = std::from_chars(text.data(), text.data() + text.size(), value);

		// written so that it also rejects "nan"
		if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || !(value >= minimum && value <= maximum))
			Reject("\"" + argument + "\" needs a number from " + std::to_string(minimum) + " to " + std::to_string(maximum) + ", not \"" + text + "\"");

		return value;
	}
}

SampleArguments ParseSampleArguments(std::string_view commandLine)
{
	const std::vector<std::string> words = Split(commandLine);

	SampleArguments arguments;
	UpscalerSettings settings;
	bool hasUpscaling = false;
	bool hasType = false;
	bool hasQuality = false;
	bool hasReport = false;

	for (const std::string& word : words)
		if (word == "-upscaler-test")
			arguments.isUpscalerTest = true;

	for (size_t i = 0; i < words.size(); i++)
	{
		const std::string& argument = words[i];

		const auto next = [&]() -> const std::string&
			{
				if (i + 1 >= words.size())
					Reject("\"" + argument + "\" needs a value");

				return words[++i];
			};

		if (argument == "-upscaler")
		{
			settings.type = ParseName(argument, next(), upscalerNames);
			hasUpscaling = hasType = true;
		}
		else if (argument == "-quality")
		{
			settings.quality = ParseName(argument, next(), qualityNames);
			hasUpscaling = hasQuality = true;
		}
		else if (argument == "-preset")
		{
			settings.dlss.presets.fill(ParseName(argument, next(), presetNames));
			hasUpscaling = true;
		}
		else if (argument == "-render-scale")
		{
			settings.renderScale = ParseNumber(argument, next(), 0.1f, 1.0f);
			hasUpscaling = true;
		}
		else if (argument == "-exposure")
		{
			settings.exposure = ParseName(argument, next(), exposureNames);
			hasUpscaling = true;
		}
		else if (argument == "-mip-bias")
		{
			settings.mipBiasOffset = ParseNumber(argument, next(), -16.0f, 16.0f);
			hasUpscaling = true;
		}
		else if (argument == "-jitter-phases")
		{
			// 0 is automatic
			settings.jitterPhases = ParseNumber(argument, next(), 0u, 1024u);
			hasUpscaling = true;
		}
		else if (argument == "-size")
		{
			DirectX::XMUINT2 size;
			size.x = ParseNumber(argument, next(), 320u, 16384u);
			size.y = ParseNumber(argument, next(), 240u, 16384u);
			arguments.windowSize = size;
		}
		else if (argument == "-screenshot")
			arguments.screenshot = next();
		else if (argument == "-exit")
			arguments.exit = true;
		else if (argument == "-no-vsync")
			arguments.vsync = false;
		else if (argument == "-fullscreen")
			arguments.fullscreen = true;
		else if (argument == "-report")
			hasReport = true;
		// other samples have a "-duration" of their own
		else if (argument == "-duration" && arguments.isUpscalerTest)
			arguments.testDuration = ParseNumber(argument, next(), 0.1f, 600.0f);
		else if (argument == "-screenshots" && arguments.isUpscalerTest)
			arguments.testScreenshotFolder = next();
	}

	if (!hasReport && !arguments.isUpscalerTest && (arguments.exit || !arguments.screenshot.empty()))
		Reject("\"-screenshot\" and \"-exit\" need \"-report <seconds>\"");

	if (hasQuality && !hasType)
		settings.type = UpscalerType::DLSS;

	if (hasUpscaling)
		arguments.upscaling = settings;

	return arguments;
}
