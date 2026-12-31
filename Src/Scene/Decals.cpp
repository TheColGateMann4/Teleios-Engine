#include "Decals.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>
#include <tuple>

bool Decals::MakeCandidate(DirectX::XMMATRIX world, int sortOrder, std::uint64_t id, size_t index, Candidate& candidate)
{
	const float determinant = DirectX::XMVectorGetX(DirectX::XMMatrixDeterminant(world));

	// also refuses NaN
	if (!(std::abs(determinant) > 1.0e-9f))
		return false;

	DirectX::XMStoreFloat4x4(&candidate.world, world);
	candidate.bounds = BoundingBox({ -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f }).GetTransformed(world);
	candidate.sortOrder = sortOrder;
	candidate.id = id;
	candidate.index = index;

	return true;
}

void Decals::Select(std::vector<Candidate>& candidates, const Frustum& frustum, size_t capacity)
{
	std::erase_if(candidates, [&](const Candidate& candidate) { return !frustum.HasInside(candidate.bounds); });

	std::ranges::sort(candidates, {}, [](const Candidate& candidate) { return std::tie(candidate.sortOrder, candidate.id); });

	if (candidates.size() > capacity)
		candidates.erase(candidates.begin(), candidates.end() - capacity);
}

float Decals::GetAngleFade(float facing, float startAngle, float endAngle)
{
	const float start = std::cos(startAngle);
	const float end = std::cos(endAngle);

	// as smoothstep(end, start, facing), with a step where both angles are the same
	const float part = std::clamp((facing - end) / (std::max)(start - end, 0.0001f), 0.0f, 1.0f);

	return part * part * (3.0f - 2.0f * part);
}

std::vector<DecalImage> Decals::CreateMipChain(const DecalImage& image)
{
	THROW_INTERNAL_ERROR_IF("Decal image has no pixels", image.width == 0 || image.height == 0);
	THROW_INTERNAL_ERROR_IF("Decal image has another number of pixels than its size", image.pixels.size() != static_cast<size_t>(image.width) * image.height);

	std::vector<DecalImage> levels = { image };

	while (levels.back().width > 1 || levels.back().height > 1)
	{
		const DecalImage& source = levels.back();

		DecalImage smaller;
		smaller.width = (std::max)(source.width / 2, 1u);
		smaller.height = (std::max)(source.height / 2, 1u);
		smaller.pixels.resize(static_cast<size_t>(smaller.width) * smaller.height);

		for (unsigned int y = 0; y < smaller.height; y++)
			for (unsigned int x = 0; x < smaller.width; x++)
			{
				std::uint32_t weighted[3] = {};
				std::uint32_t plain[3] = {};
				std::uint32_t alpha = 0;

				for (unsigned int i = 0; i < 4; i++)
				{
					const unsigned int sourceX = (std::min)(2 * x + i % 2, source.width - 1);
					const unsigned int sourceY = (std::min)(2 * y + i / 2, source.height - 1);
					const std::uint32_t pixel = source.pixels[static_cast<size_t>(sourceY) * source.width + sourceX];

					alpha += pixel >> 24;

					for (unsigned int channel = 0; channel < 3; channel++)
					{
						const std::uint32_t value = (pixel >> (8 * channel)) & 0xFF;

						weighted[channel] += value * (pixel >> 24);
						plain[channel] += value;
					}
				}

				std::uint32_t result = ((alpha + 2) / 4) << 24;

				// invisible pixels must not darken the edges of visible ones
				for (unsigned int channel = 0; channel < 3; channel++)
					result |= (alpha > 0 ? (weighted[channel] + alpha / 2) / alpha : (plain[channel] + 2) / 4) << (8 * channel);

				smaller.pixels[static_cast<size_t>(y) * smaller.width + x] = result;
			}

		levels.push_back(std::move(smaller));
	}

	return levels;
}
