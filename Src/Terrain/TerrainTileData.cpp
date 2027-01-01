#include "TerrainTileData.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>

namespace
{
	constexpr size_t maxTextLength = 1024; // of names and paths of layers
	constexpr float maxRepeatSize = 100000.0f;
	constexpr float maxTint = 100.0f;

	void Check(bool isRight, const char* reason)
	{
		THROW_INTERNAL_ERROR_IF(std::format("Terrain tile: {}", reason).c_str(), !isRight);
	}

	// index of the i-th sample of an edge
	size_t GetEdgeSample(std::uint32_t samples, TerrainEdge edge, std::uint32_t i)
	{
		const size_t last = samples - 1;

		switch (edge)
		{
			case TerrainEdge::LowX: return size_t{ i } * samples;
			case TerrainEdge::HighX: return size_t{ i } * samples + last;
			case TerrainEdge::LowZ: return i;
			case TerrainEdge::HighZ: return last * samples + i;
		}

		THROW_INTERNAL_ERROR("Unknown edge of a terrain tile");
	}

	TerrainEdge GetOpposite(TerrainEdge edge)
	{
		switch (edge)
		{
			case TerrainEdge::LowX: return TerrainEdge::HighX;
			case TerrainEdge::HighX: return TerrainEdge::LowX;
			case TerrainEdge::LowZ: return TerrainEdge::HighZ;
			case TerrainEdge::HighZ: return TerrainEdge::LowZ;
		}

		THROW_INTERNAL_ERROR("Unknown edge of a terrain tile");
	}

	void CheckNeighbours(const TerrainTileData& tile, const TerrainTileData& neighbour)
	{
		Check(tile.heightSamples == neighbour.heightSamples && tile.size == neighbour.size, "neighbours need the same size and number of samples");
		Check(tile.heights.size() == size_t{ tile.heightSamples } * tile.heightSamples
			&& neighbour.heights.size() == tile.heights.size(), "heights are missing");
	}
}

TerrainTileData TerrainTileData::Create(float size_, std::uint32_t heightSamples_, float lowestHeight_, float heightRange_,
	std::vector<TerrainLayer> layers_, std::uint32_t weightResolution_)
{
	// checked before memory is asked for
	Check(heightSamples_ <= maxHeightSamples && weightResolution_ <= maxWeightResolution && layers_.size() <= maxLayers, "too large");

	TerrainTileData tile;
	tile.size = size_;
	tile.heightSamples = heightSamples_;
	tile.lowestHeight = lowestHeight_;
	tile.heightRange = heightRange_;
	tile.weightResolution = weightResolution_;
	tile.layers = std::move(layers_);
	tile.heights.resize(size_t{ heightSamples_ } * heightSamples_, 0);
	tile.weights.resize(size_t{ weightResolution_ } * weightResolution_ * tile.layers.size(), 0);
	tile.holes.resize(GetHoleByteCount(heightSamples_), 0);

	tile.Validate();
	tile.NormalizeWeights();

	return tile;
}

void TerrainTileData::Validate() const
{
	// every comparison is false for NaN
	Check(size >= minSize && size <= maxSize, "size has to be from 1 to 100000 metres");
	Check(heightSamples >= 3 && heightSamples <= maxHeightSamples && std::has_single_bit(heightSamples - 1), "samples per side have to be 2^k + 1, from 3 to 4097");
	Check(lowestHeight >= -maxHeight && lowestHeight <= maxHeight, "lowest height is out of range");
	Check(heightRange >= minHeightRange && heightRange <= maxHeight, "height range has to be from 0.001 to 100000 metres");
	Check(weightResolution >= 1 && weightResolution <= maxWeightResolution, "resolution of the weights has to be from 1 to 4096");
	Check(!layers.empty() && layers.size() <= maxLayers, "a tile has from 1 to 8 layers");

	for (const TerrainLayer& layer : layers)
	{
		for (const std::string* text : { &layer.name, &layer.albedoTexture, &layer.normalTexture, &layer.ormTexture })
			Check(text->size() <= maxTextLength, "a name or path of a layer is too long");

		Check(layer.repeatSize > 0.0f && layer.repeatSize <= maxRepeatSize, "size of one repetition of a layer is out of range");

		for (const float value : { layer.tint.x, layer.tint.y, layer.tint.z })
			Check(value >= 0.0f && value <= maxTint, "tint of a layer is out of range");
	}

	Check(heights.size() == size_t{ heightSamples } * heightSamples, "number of heights doesn't fit the samples");
	Check(weights.size() == size_t{ weightResolution } * weightResolution * layers.size(), "number of weights doesn't fit resolution and layers");
	Check(holes.size() == GetHoleByteCount(heightSamples), "number of holes doesn't fit the samples");
}

std::uint32_t TerrainTileData::GetCellCount() const
{
	return heightSamples - 1;
}

float TerrainTileData::GetCellSize() const
{
	return size / static_cast<float>(GetCellCount());
}

float TerrainTileData::GetSampleHeight(std::uint32_t x, std::uint32_t z) const
{
	return lowestHeight + static_cast<float>(heights[size_t{ z } * heightSamples + x]) * (heightRange / maxStoredHeight);
}

void TerrainTileData::SetSampleHeight(std::uint32_t x, std::uint32_t z, float height)
{
	heights[size_t{ z } * heightSamples + x] = QuantizeHeight(height);
}

std::uint16_t TerrainTileData::QuantizeHeight(float height) const
{
	const float value = (height - lowestHeight) / heightRange * maxStoredHeight;

	// NaN ends up as 0
	return value > 0.0f ? static_cast<std::uint16_t>(std::min(value, float{ maxStoredHeight }) + 0.5f) : std::uint16_t{ 0 };
}

bool TerrainTileData::IsHoleCell(std::uint32_t x, std::uint32_t z) const
{
	const size_t bit = size_t{ z } * GetCellCount() + x;

	return (holes[bit / 8] >> (bit % 8) & 1) != 0;
}

void TerrainTileData::SetHole(std::uint32_t x, std::uint32_t z, bool isHole)
{
	const size_t bit = size_t{ z } * GetCellCount() + x;
	const std::uint8_t mask = static_cast<std::uint8_t>(1u << (bit % 8));

	if (isHole)
		holes[bit / 8] |= mask;
	else
		holes[bit / 8] &= static_cast<std::uint8_t>(~mask);
}

size_t TerrainTileData::GetHoleByteCount(std::uint32_t heightSamples_)
{
	const size_t cells = heightSamples_ > 0 ? heightSamples_ - 1 : 0;

	return (cells * cells + 7) / 8;
}

std::uint8_t TerrainTileData::GetWeight(std::uint32_t layer, std::uint32_t x, std::uint32_t z) const
{
	return weights[(size_t{ layer } * weightResolution + z) * weightResolution + x];
}

void TerrainTileData::SetWeight(std::uint32_t layer, std::uint32_t x, std::uint32_t z, std::uint8_t weight)
{
	weights[(size_t{ layer } * weightResolution + z) * weightResolution + x] = weight;
}

void TerrainTileData::NormalizeWeights()
{
	const size_t texelCount = size_t{ weightResolution } * weightResolution;
	const size_t layerCount = layers.size();

	Check(layerCount >= 1 && layerCount <= maxLayers && weights.size() == texelCount * layerCount, "number of weights doesn't fit resolution and layers");

	for (size_t texel = 0; texel < texelCount; texel++)
	{
		std::uint32_t values[maxLayers] = {};
		std::uint32_t sum = 0;

		for (size_t layer = 0; layer < layerCount; layer++)
			sum += values[layer] = weights[layer * texelCount + texel];

		if (sum == 255)
			continue;

		if (sum == 0)
		{
			weights[texel] = 255;
			continue;
		}

		// rounded down, then what is missing goes to the layers which lost most
		std::uint32_t remainders[maxLayers] = {};
		std::uint32_t total = 0;

		for (size_t layer = 0; layer < layerCount; layer++)
		{
			remainders[layer] = values[layer] * 255 % sum;
			total += values[layer] = values[layer] * 255 / sum;
		}

		for (; total < 255; total++)
		{
			const size_t largest = static_cast<size_t>(std::max_element(remainders, remainders + layerCount) - remainders);
			values[largest]++;
			remainders[largest] = 0;
		}

		for (size_t layer = 0; layer < layerCount; layer++)
			weights[layer * texelCount + texel] = static_cast<std::uint8_t>(values[layer]);
	}
}

size_t TerrainTileData::GetMemorySize() const
{
	size_t result = sizeof(*this) + heights.capacity() * sizeof(std::uint16_t) + weights.capacity() + holes.capacity()
		+ layers.capacity() * sizeof(TerrainLayer);

	for (const TerrainLayer& layer : layers)
		for (const std::string* text : { &layer.name, &layer.albedoTexture, &layer.normalTexture, &layer.ormTexture })
			if (text->capacity() > std::string().capacity())
				result += text->capacity() + 1;

	return result;
}

void TerrainEdges::CopyEdge(const TerrainTileData& tile, TerrainEdge edge, TerrainTileData& neighbour)
{
	CheckNeighbours(tile, neighbour);

	const std::uint32_t samples = tile.heightSamples;
	const TerrainEdge opposite = GetOpposite(edge);
	const bool isSameRange = tile.lowestHeight == neighbour.lowestHeight && tile.heightRange == neighbour.heightRange;

	// a rounding of half a step fits
	const float tolerance = neighbour.heightRange / TerrainTileData::maxStoredHeight;
	const float lowest = neighbour.lowestHeight - tolerance;
	const float highest = neighbour.lowestHeight + neighbour.heightRange + tolerance;

	std::vector<std::uint16_t> values(samples);

	// all are checked before the neighbour is changed
	for (std::uint32_t i = 0; i < samples; i++)
	{
		const size_t source = GetEdgeSample(samples, edge, i);

		if (isSameRange)
		{
			values[i] = tile.heights[source];
			continue;
		}

		const float height = tile.lowestHeight + tile.heights[source] * (tile.heightRange / TerrainTileData::maxStoredHeight);

		Check(height >= lowest && height <= highest, "a height of the edge is out of the range of the neighbour");
		values[i] = neighbour.QuantizeHeight(height);
	}

	for (std::uint32_t i = 0; i < samples; i++)
		neighbour.heights[GetEdgeSample(samples, opposite, i)] = values[i];
}

float TerrainEdges::GetEdgeDifference(const TerrainTileData& tile, TerrainEdge edge, const TerrainTileData& neighbour)
{
	CheckNeighbours(tile, neighbour);

	const std::uint32_t samples = tile.heightSamples;
	const TerrainEdge opposite = GetOpposite(edge);
	float result = 0.0f;

	for (std::uint32_t i = 0; i < samples; i++)
	{
		const size_t first = GetEdgeSample(samples, edge, i);
		const size_t second = GetEdgeSample(samples, opposite, i);

		const float a = tile.GetSampleHeight(static_cast<std::uint32_t>(first % samples), static_cast<std::uint32_t>(first / samples));
		const float b = neighbour.GetSampleHeight(static_cast<std::uint32_t>(second % samples), static_cast<std::uint32_t>(second / samples));

		result = std::max(result, std::fabs(a - b));
	}

	return result;
}
