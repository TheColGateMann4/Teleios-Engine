// the CPU part of the upscaler settings
#include "Graphics/Upscaling/UpscalerSettings.h"
#include "Graphics/Upscaling/UpscalingMath.h"

#include <doctest/doctest.h>

#include <set>
#include <utility>

TEST_SUITE_BEGIN("Upscaling");

TEST_CASE("jitter stays within half a pixel, is centred and doesn't repeat within the phases")
{
	for (const unsigned int phaseCount : { 8u, 18u, 24u, 32u, 72u })
	{
		std::set<std::pair<float, float>> positions;
		float sumX = 0.0f;
		float sumY = 0.0f;

		for (unsigned int frame = 0; frame < phaseCount; frame++)
		{
			const DirectX::XMFLOAT2 jitter = UpscalingMath::GetJitter(frame, phaseCount);

			CHECK(std::abs(jitter.x) <= 0.5f);
			CHECK(std::abs(jitter.y) <= 0.5f);

			positions.insert({ jitter.x, jitter.y });
			sumX += jitter.x;
			sumY += jitter.y;
		}

		CHECK(positions.size() == phaseCount);
		CHECK(std::abs(sumX / phaseCount) < 0.07f);
		CHECK(std::abs(sumY / phaseCount) < 0.07f);

		// and starts again after them
		CHECK(UpscalingMath::GetJitter(phaseCount, phaseCount).x == UpscalingMath::GetJitter(0, phaseCount).x);
	}

	// Halton(2, 3) from index 1
	CHECK(UpscalingMath::GetJitter(0, 8).x == doctest::Approx(0.0f));
	CHECK(UpscalingMath::GetJitter(0, 8).y == doctest::Approx(1.0f / 3.0f - 0.5f));
}

TEST_CASE("phase counts and mip bias of the ratios")
{
	CHECK(UpscalingMath::GetJitterPhaseCount(3840, 3840, 8) == 8);
	CHECK(UpscalingMath::GetJitterPhaseCount(2560, 3840, 8) == 18);
	CHECK(UpscalingMath::GetJitterPhaseCount(2227, 3840, 8) == 24);
	CHECK(UpscalingMath::GetJitterPhaseCount(1920, 3840, 8) == 32);
	CHECK(UpscalingMath::GetJitterPhaseCount(1280, 3840, 8) == 72);

	CHECK(UpscalingMath::GetAutomaticMipBias(1280, 2560) == doctest::Approx(-2.0f));
	CHECK(UpscalingMath::GetAutomaticMipBias(2560, 2560) == doctest::Approx(-1.0f));

	CHECK(UpscalingMath::GetMipBias(-2.0f, 0.5f, true) == doctest::Approx(-1.5f));
	CHECK(UpscalingMath::GetMipBias(-2.0f, 0.5f, false) == 0.0f);
}

TEST_CASE("automatic quality follows the height of the output")
{
	CHECK(UpscalingMath::ResolveQuality(UpscalerQuality::Auto, 720) == UpscalerQuality::Quality);
	CHECK(UpscalingMath::ResolveQuality(UpscalerQuality::Auto, 1440) == UpscalerQuality::Quality);
	CHECK(UpscalingMath::ResolveQuality(UpscalerQuality::Auto, 1441) == UpscalerQuality::Performance);
	CHECK(UpscalingMath::ResolveQuality(UpscalerQuality::Auto, 2160) == UpscalerQuality::Performance);
	CHECK(UpscalingMath::ResolveQuality(UpscalerQuality::Auto, 2161) == UpscalerQuality::UltraPerformance);
	CHECK(UpscalingMath::ResolveQuality(UpscalerQuality::Balanced, 2161) == UpscalerQuality::Balanced);
}

TEST_CASE("render size is limited, keeps the aspect ratio and is never empty")
{
	const DirectX::XMUINT2 output = { 2560, 1440 };
	const UpscalerResolution resolution = { { 1707, 960 }, { 1280, 720 }, { 2560, 1440 } };

	const auto check = [&](float scale, unsigned int width, unsigned int height)
		{
			const DirectX::XMUINT2 size = UpscalingMath::GetRenderSize(output, resolution, scale);

			CHECK(size.x == width);
			CHECK(size.y == height);
		};

	check(0.0f, 1707, 960);
	check(0.75f, 1920, 1080);
	check(0.1f, 1280, 720);
	check(2.0f, 2560, 1440);

	const UpscalerResolution anything = { { 0, 0 }, { 0, 0 }, { 100, 100 } };

	CHECK(UpscalingMath::GetRenderSize({ 100, 1 }, anything, 0.001f).x == 1);
	CHECK(UpscalingMath::GetRenderSize({ 100, 1 }, anything, 0.001f).y == 1);
	CHECK(UpscalingMath::GetRenderSize(output, anything, 0.0f).x == 1);
}

TEST_CASE("settings are compared by value and only some need a new configuration")
{
	const UpscalerSettings applied;
	UpscalerSettings settings = applied;

	CHECK(settings == applied);
	CHECK_FALSE(NeedsConfiguration(applied, settings));

	settings.mipBiasOffset = 1.0f;
	settings.applyMipBias = false;
	settings.jitterPhases = 16;
	settings.basePhaseCount = 16;

	CHECK_FALSE(settings == applied);
	CHECK_FALSE(NeedsConfiguration(applied, settings));

	settings = applied;
	settings.dlss.presets[DlssSettings::GetPresetIndex(UpscalerQuality::UltraPerformance)] = DlssPreset::K;

	CHECK_FALSE(settings == applied);
	CHECK(NeedsConfiguration(applied, settings));

	for (const auto change : { +[](UpscalerSettings& s) { s.type = UpscalerType::DLSS; }, +[](UpscalerSettings& s) { s.quality = UpscalerQuality::Balanced; },
		+[](UpscalerSettings& s) { s.renderScale = 0.5f; }, +[](UpscalerSettings& s) { s.exposure = UpscalerExposure::Scene; } })
	{
		settings = applied;
		change(settings);

		CHECK(NeedsConfiguration(applied, settings));
	}
}

TEST_SUITE_END();
