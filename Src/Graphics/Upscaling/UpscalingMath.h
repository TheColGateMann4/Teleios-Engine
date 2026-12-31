#pragma once
#include "UpscalerTypes.h"

#include <algorithm>
#include <cmath>

namespace UpscalingMath
{
	// index starts at 1
	inline float Halton(unsigned int index, unsigned int base)
	{
		float result = 0.0f;
		float fraction = 1.0f;

		while (index > 0)
		{
			fraction /= static_cast<float>(base);
			result += fraction * static_cast<float>(index % base);
			index /= base;
		}

		return result;
	}

	// in render pixels, -0.5 to 0.5
	inline DirectX::XMFLOAT2 GetJitter(unsigned int frameIndex, unsigned int phaseCount)
	{
		const unsigned int index = frameIndex % std::max(phaseCount, 1u) + 1;

		return { Halton(index, 2) - 0.5f, Halton(index, 3) - 0.5f };
	}

	// every output pixel gets about basePhaseCount samples
	inline unsigned int GetJitterPhaseCount(unsigned int renderWidth, unsigned int outputWidth, unsigned int basePhaseCount)
	{
		const double ratio = static_cast<double>(outputWidth) / static_cast<double>(std::max(renderWidth, 1u));

		// without the margin rounding errors would add a phase to exact results
		return std::max(static_cast<unsigned int>(std::ceil(basePhaseCount * ratio * ratio - 0.01)), 1u);
	}

	inline float GetAutomaticMipBias(unsigned int renderWidth, unsigned int outputWidth)
	{
		return std::log2(static_cast<float>(renderWidth) / static_cast<float>(outputWidth)) - 1.0f;
	}

	inline float GetMipBias(float automaticBias, float offset, bool apply)
	{
		return apply ? automaticBias + offset : 0.0f;
	}

	// never returns Auto
	inline UpscalerQuality ResolveQuality(UpscalerQuality quality, unsigned int outputHeight)
	{
		if (quality != UpscalerQuality::Auto)
			return quality;

		if (outputHeight <= 1440)
			return UpscalerQuality::Quality;

		return outputHeight <= 2160 ? UpscalerQuality::Performance : UpscalerQuality::UltraPerformance;
	}

	// with a scale the height follows the aspect ratio of the output. Stays within what the upscaler takes
	inline DirectX::XMUINT2 GetRenderSize(DirectX::XMUINT2 outputSize, const UpscalerResolution& resolution, float renderScale)
	{
		const auto limit = [](unsigned int value, unsigned int minimum, unsigned int maximum)
			{
				return std::max(std::min(std::max(value, minimum), maximum), 1u);
			};

		DirectX::XMUINT2 size = resolution.optimal;

		if (renderScale > 0.0f)
		{
			size.x = limit(static_cast<unsigned int>(std::lround(std::min(renderScale, 16.0f) * static_cast<float>(outputSize.x))), resolution.minimum.x, resolution.maximum.x);
			size.y = static_cast<unsigned int>(std::lround(static_cast<double>(size.x) * outputSize.y / std::max(outputSize.x, 1u)));
		}

		return { limit(size.x, resolution.minimum.x, resolution.maximum.x), limit(size.y, resolution.minimum.y, resolution.maximum.y) };
	}
}
