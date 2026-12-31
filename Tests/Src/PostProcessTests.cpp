// the settings of the post-processing as the shaders get them
#include "Graphics/RenderGraph/PostProcessConstants.h"
#include "Scene/Scene.h"

#include <doctest/doctest.h>

TEST_SUITE("PostProcess")
{
	TEST_CASE("Default settings of a scene change nothing")
	{
		Scene scene;
		const PostProcessSettings& settings = scene.GetPostProcess();

		CHECK_FALSE(settings.bloom.enabled);
		CHECK_FALSE(settings.ambientOcclusion.enabled);

		const PostProcessConstants constants = GetPostProcessConstants(settings);

		CHECK(constants.exposureScale == 1.0f);
		CHECK(constants.toneMapping == static_cast<std::uint32_t>(ToneMapping::None));
		CHECK(constants.colorFilter.x == 1.0f);
		CHECK(constants.colorFilter.y == 1.0f);
		CHECK(constants.colorFilter.z == 1.0f);
		CHECK(constants.contrast == 1.0f);
		CHECK(constants.saturation == 1.0f);
		CHECK(constants.vignetteStrength == 0.0f);
		CHECK(constants.srgbOutput == 0);
		CHECK(constants.dither == 0);
	}

	TEST_CASE("Exposure is in stops")
	{
		PostProcessSettings settings;

		settings.exposure = 2.0f;
		CHECK(GetPostProcessConstants(settings).exposureScale == 4.0f);

		settings.exposure = -1.0f;
		CHECK(GetPostProcessConstants(settings).exposureScale == 0.5f);
	}

	TEST_CASE("Dithering comes with a curve")
	{
		PostProcessSettings settings;

		settings.toneMapping = ToneMapping::Aces;
		CHECK(GetPostProcessConstants(settings).dither == 1);

		settings.toneMapping = ToneMapping::None;
		settings.srgbOutput = true;
		CHECK(GetPostProcessConstants(settings).dither == 1);
	}

	TEST_CASE("Values outside of their range are limited")
	{
		PostProcessSettings settings;
		settings.colorFilter = { -1.0f, 2.0f, 0.5f };
		settings.contrast = -1.0f;
		settings.saturation = -1.0f;
		settings.vignetteStrength = 3.0f;
		settings.vignetteSoftness = 0.0f;

		const PostProcessConstants constants = GetPostProcessConstants(settings);

		CHECK(constants.colorFilter.x == 0.0f);
		CHECK(constants.colorFilter.y == 2.0f);
		CHECK(constants.contrast == 0.0f);
		CHECK(constants.saturation == 0.0f);
		CHECK(constants.vignetteStrength == 1.0f);
		CHECK(constants.vignetteSoftness > 0.0f);
	}
}
