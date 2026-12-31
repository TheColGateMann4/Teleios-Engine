// the arguments of the Sandbox samples about upscaling, compiled from the source of Sandbox
#include "../../Sandbox/Src/UpscalingArguments.h"
#include "Error/ErrorHandler.h"

#include <doctest/doctest.h>

TEST_SUITE_BEGIN("Upscaling");

TEST_CASE("samples without arguments about upscaling keep their settings")
{
	const SampleArguments arguments = ParseSampleArguments("-world-gfx -view water -hour 12 -duration 5 -screenshots folder");

	CHECK_FALSE(arguments.upscaling.has_value());
	CHECK_FALSE(arguments.windowSize.has_value());
	CHECK_FALSE(arguments.exit);
	CHECK_FALSE(arguments.isUpscalerTest);
	CHECK(arguments.testDuration == 2.0f);
	CHECK(arguments.testScreenshotFolder.empty());
}

TEST_CASE("upscaling arguments, names without regard to case")
{
	const SampleArguments arguments = ParseSampleArguments("-upscaler DLSS -quality Dlaa -preset k -render-scale 0.5 -exposure Scene -mip-bias -1 -jitter-phases 16");

	REQUIRE(arguments.upscaling.has_value());

	const UpscalerSettings& settings = *arguments.upscaling;

	CHECK(settings.type == UpscalerType::DLSS);
	CHECK(settings.quality == UpscalerQuality::NativeAA);

	for (const DlssPreset preset : settings.dlss.presets)
		CHECK(preset == DlssPreset::K);

	CHECK(settings.renderScale == 0.5f);
	CHECK(settings.exposure == UpscalerExposure::Scene);
	CHECK(settings.mipBiasOffset == -1.0f);
	CHECK(settings.jitterPhases == 16);
}

TEST_CASE("a quality alone turns DLSS on, a given upscaler stays")
{
	CHECK(ParseSampleArguments("-quality performance").upscaling->type == UpscalerType::DLSS);
	CHECK(ParseSampleArguments("-quality performance -upscaler none").upscaling->type == UpscalerType::None);
	CHECK(ParseSampleArguments("-preset m").upscaling->type == UpscalerType::None);
}

TEST_CASE("size, screenshot and runs which end by themselves")
{
	const SampleArguments arguments = ParseSampleArguments("-report 3 -size 1280 720 -screenshot \"some folder/picture.png\" -exit");

	REQUIRE(arguments.windowSize.has_value());
	CHECK(arguments.windowSize->x == 1280);
	CHECK(arguments.windowSize->y == 720);
	CHECK(arguments.screenshot == "some folder/picture.png");
	CHECK(arguments.exit);

	const SampleArguments test = ParseSampleArguments("-upscaler-test -duration 0.5 -screenshots pictures");

	CHECK(test.isUpscalerTest);
	CHECK(test.testDuration == 0.5f);
	CHECK(test.testScreenshotFolder == "pictures");
}

TEST_CASE("vsync and fullscreen")
{
	const SampleArguments defaults = ParseSampleArguments("-physics");

	CHECK(defaults.vsync);
	CHECK_FALSE(defaults.fullscreen);

	const SampleArguments arguments = ParseSampleArguments("-physics -no-vsync -fullscreen");

	CHECK_FALSE(arguments.vsync);
	CHECK(arguments.fullscreen);
	CHECK_FALSE(arguments.upscaling.has_value());
}

TEST_CASE("wrong and missing values throw")
{
	for (const char* commandLine : { "-upscaler fsr", "-quality", "-quality high", "-preset g", "-render-scale 0.05", "-render-scale 2", "-render-scale half",
		"-exposure manual", "-mip-bias nan", "-jitter-phases -1", "-size 100 100", "-size 1280", "-exit", "-screenshot a.png" })
	{
		CAPTURE(commandLine);
		CHECK_THROWS_AS(ParseSampleArguments(commandLine), ErrorHandler::Exception);
	}
}

TEST_SUITE_END();
