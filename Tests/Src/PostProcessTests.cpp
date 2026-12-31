// the settings of the post-processing as the shaders get them
#include "Graphics/RenderGraph/AmbientOcclusionConstants.h"
#include "Graphics/RenderGraph/BloomMipChain.h"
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
		CHECK(constants.bloomIntensity == 0.0f);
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

		settings.toneMapping = ToneMapping::Neutral;
		CHECK(GetPostProcessConstants(settings).toneMapping == 3); // as in PS_PostProcess.hlsl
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

	TEST_CASE("Bloom is in the constants only while it is on")
	{
		PostProcessSettings settings;
		settings.bloom.intensity = 2.0f;
		settings.bloom.threshold = 0.25f;
		settings.bloom.knee = 1.0f;

		CHECK(GetPostProcessConstants(settings).bloomIntensity == 0.0f);

		settings.bloom.enabled = true;

		const PostProcessConstants constants = GetPostProcessConstants(settings);

		CHECK(constants.bloomIntensity == 1.0f);
		CHECK(constants.bloomThreshold == 0.25f);
		CHECK(constants.bloomKnee == 0.25f);
	}

	TEST_CASE("Ambient occlusion draws only while it has an effect")
	{
		AmbientOcclusionSettings settings;

		CHECK_FALSE(GetAmbientOcclusionConstants(settings).active);

		settings.enabled = true;
		CHECK(GetAmbientOcclusionConstants(settings).active);

		settings.intensity = 0.0f;
		CHECK_FALSE(GetAmbientOcclusionConstants(settings).active);

		settings.intensity = 1.0f;
		settings.radius = -1.0f;
		settings.power = 0.0f;
		settings.fadeDistance = 0.0f;

		const AmbientOcclusionConstants constants = GetAmbientOcclusionConstants(settings);

		CHECK_FALSE(constants.active);
		CHECK(constants.radius == 0.0f);
		CHECK(constants.power > 0.0f);
		CHECK(constants.fadeDistance > 0.0f);
	}

	TEST_CASE("The bloom chain halves the window up to six times")
	{
		CHECK(BloomMipChain::GetSize(1600, 1) == 800);
		CHECK(BloomMipChain::GetSize(1600, 6) == 25);
		CHECK(BloomMipChain::GetSize(3, 6) == 1);

		CHECK(BloomMipChain::GetLevelCount(1600, 1200) == 6);
		CHECK(BloomMipChain::GetLevelCount(1600, 16) == 3);
		CHECK(BloomMipChain::GetLevelCount(1, 1) == 1);
	}
}
