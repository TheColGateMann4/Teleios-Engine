#include "PaintedFoliage.h"

#include "Macros/ErrorMacros.h"
#include "Terrain/TerrainQueries.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace
{
	bool IsFinite(const DirectX::XMFLOAT3& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	std::uint32_t Mix(std::uint32_t value)
	{
		value ^= value >> 16;
		value *= 0x7feb352du;
		value ^= value >> 15;
		value *= 0x846ca68bu;

		return value ^ (value >> 16);
	}

	// the engine's own, so that every library gives the same field
	std::uint32_t Hash(const std::string& text)
	{
		std::uint32_t result = 2166136261u;

		for (const char character : text)
			result = (result ^ static_cast<unsigned char>(character)) * 16777619u;

		return result;
	}
}

void FoliagePaintKind::Validate() const
{
	THROW_INTERNAL_ERROR_IF("A kind of painted foliage needs triangles", vertices.empty() || vertices.size() % 3 != 0);

	for (const FoliageVertex& vertex : vertices)
	{
		THROW_INTERNAL_ERROR_IF("A vertex of painted foliage is not finite", !IsFinite(vertex.position) || !IsFinite(vertex.normal));
	}

	THROW_INTERNAL_ERROR_IF("The density of painted foliage is above 0 and at most 100", !(density > 0.0f && density <= PaintedFoliage::maxDensity));
	THROW_INTERNAL_ERROR_IF("The sizes of painted foliage have to be above 0 and in order", !(minScale > 0.0f && maxScale >= minScale && std::isfinite(maxScale)));
	THROW_INTERNAL_ERROR_IF("A color of painted foliage is not finite", !IsFinite(baseColor) || !IsFinite(tipColor));
	THROW_INTERNAL_ERROR_IF("A limit of painted foliage is not a number",
		!std::isfinite(maxSlope) || !std::isfinite(minHeight) || !std::isfinite(maxHeight) || !std::isfinite(minLayerWeight));
	THROW_INTERNAL_ERROR_IF("The draw distance of painted foliage is above 0", !(drawDistance > 0.0f && std::isfinite(drawDistance)));
}

void PaintedFoliage::Validate() const
{
	THROW_INTERNAL_ERROR_IF("The density maps of painted foliage have 1 to 512 texels per side", resolution < 1 || resolution > maxResolution);
	THROW_INTERNAL_ERROR_IF("A tile has at most 16 kinds of painted foliage", entries.size() > maxKinds);

	for (const Entry& entry : entries)
	{
		THROW_INTERNAL_ERROR_IF("An entry of painted foliage has no kind", entry.kind == nullptr);
		THROW_INTERNAL_ERROR_IF("A density map of painted foliage has a wrong size",
			entry.density != nullptr && entry.density->size() != size_t{ resolution } * resolution);

		entry.kind->Validate();
	}
}

size_t PaintedFoliage::GetMemorySize() const
{
	size_t size = sizeof(*this) + entries.size() * sizeof(Entry);

	for (const Entry& entry : entries)
		if (entry.density != nullptr)
			size += entry.density->size();

	return size;
}

float PaintedFoliage::GetDensity(size_t entry, float x, float z, float tileSize) const
{
	const Map* map = entries[entry].density.get();

	if (map == nullptr)
		return 0.0f;

	const float scale = static_cast<float>(resolution) / tileSize;
	const float last = static_cast<float>(resolution - 1);
	const float texelX = std::clamp(x * scale - 0.5f, 0.0f, last);
	const float texelZ = std::clamp(z * scale - 0.5f, 0.0f, last);

	const std::uint32_t lowX = static_cast<std::uint32_t>(texelX);
	const std::uint32_t lowZ = static_cast<std::uint32_t>(texelZ);
	const std::uint32_t highX = (std::min)(lowX + 1, resolution - 1);
	const std::uint32_t highZ = (std::min)(lowZ + 1, resolution - 1);
	const float partX = texelX - static_cast<float>(lowX);
	const float partZ = texelZ - static_cast<float>(lowZ);

	const auto get = [&](std::uint32_t column, std::uint32_t row) { return static_cast<float>((*map)[size_t{ row } * resolution + column]); };

	const float near_ = get(lowX, lowZ) + (get(highX, lowZ) - get(lowX, lowZ)) * partX;
	const float far_ = get(lowX, highZ) + (get(highX, highZ) - get(lowX, highZ)) * partX;

	return (near_ + (far_ - near_) * partZ) / 255.0f;
}

std::uint32_t PaintedFoliageScatter::GetSquaresPerSide(float tileSize)
{
	return static_cast<std::uint32_t>(std::clamp(std::lround(tileSize / squareSize), 1l, 128l));
}

std::shared_ptr<const FoliageField> PaintedFoliageScatter::ScatterSquare(const TerrainTileData& tile, DirectX::XMFLOAT3 position, const PaintedFoliage& paint,
	size_t entry, std::uint32_t squareX, std::uint32_t squareZ)
{
	const PaintedFoliage::Map* map = paint.entries.at(entry).density.get();

	if (map == nullptr)
		return nullptr;

	const std::uint32_t side = GetSquaresPerSide(tile.size);
	const float size = tile.size / static_cast<float>(side);

	// nothing painted in the texels which reach into the square
	{
		const float scale = static_cast<float>(paint.resolution) / tile.size;
		const auto clampTexel = [&](float texel) { return static_cast<std::uint32_t>(std::clamp(texel, 0.0f, static_cast<float>(paint.resolution - 1))); };
		const std::uint32_t firstX = clampTexel(std::floor(static_cast<float>(squareX) * size * scale - 0.5f));
		const std::uint32_t lastX = clampTexel(std::ceil(static_cast<float>(squareX + 1) * size * scale - 0.5f));
		const std::uint32_t firstZ = clampTexel(std::floor(static_cast<float>(squareZ) * size * scale - 0.5f));
		const std::uint32_t lastZ = clampTexel(std::ceil(static_cast<float>(squareZ + 1) * size * scale - 0.5f));

		bool isPainted = false;

		for (std::uint32_t z = firstZ; z <= lastZ && !isPainted; z++)
			for (std::uint32_t x = firstX; x <= lastX && !isPainted; x++)
				isPainted = (*map)[size_t{ z } * paint.resolution + x] != 0;

		if (!isPainted)
			return nullptr;
	}

	const FoliagePaintKind& kind = *paint.entries[entry].kind;

	std::uint32_t layer = TerrainTileData::maxLayers;

	if (!kind.layer.empty())
	{
		for (std::uint32_t i = 0; i < tile.layers.size() && layer == TerrainTileData::maxLayers; i++)
			if (tile.layers[i].name == kind.layer)
				layer = i;

		if (layer == TerrainTileData::maxLayers)
			return nullptr;
	}

	FoliageScatterSettings settings;
	settings.areaMin = { position.x + static_cast<float>(squareX) * size, position.z + static_cast<float>(squareZ) * size };
	settings.areaMax = { settings.areaMin.x + size, settings.areaMin.y + size };
	settings.density = kind.density;
	settings.minNormalY = std::cos(DirectX::XMConvertToRadians(std::clamp(kind.maxSlope, 0.0f, 90.0f)));
	settings.seed = Mix(Hash(kind.name) ^ Mix(std::bit_cast<std::uint32_t>(settings.areaMin.x)) ^ Mix(std::bit_cast<std::uint32_t>(settings.areaMin.y) + 1));

	const std::uint32_t seed = settings.seed;

	const auto surface = [&](float x, float z)
		{
			FoliageSurface result;
			result.allowed = false;

			const float localX = x - position.x;
			const float localZ = z - position.z;

			// a fixed threshold at each place, so that more density only adds copies
			const float threshold = static_cast<float>(Mix(seed ^ Mix(std::bit_cast<std::uint32_t>(x)) ^ std::bit_cast<std::uint32_t>(z)) >> 8) * (1.0f / 16777216.0f);

			if (!(paint.GetDensity(entry, localX, localZ, tile.size) > threshold))
				return result;

			const std::optional<float> height = TerrainQueries::GetHeight(tile, localX, localZ);

			if (!height || TerrainQueries::IsHole(tile, localX, localZ))
				return result;

			result.height = position.y + *height;

			if (result.height < kind.minHeight || result.height > kind.maxHeight)
				return result;

			if (layer < TerrainTileData::maxLayers)
			{
				const float scale = static_cast<float>(tile.weightResolution) / tile.size;
				const std::uint32_t texelX = (std::min)(static_cast<std::uint32_t>(localX * scale), tile.weightResolution - 1);
				const std::uint32_t texelZ = (std::min)(static_cast<std::uint32_t>(localZ * scale), tile.weightResolution - 1);

				if (static_cast<float>(tile.GetWeight(layer, texelX, texelZ)) < kind.minLayerWeight * 255.0f)
					return result;
			}

			result.normal = *TerrainQueries::GetNormal(tile, localX, localZ);
			result.allowed = true;

			return result;
		};

	FoliageKind drawn;
	drawn.vertices = kind.vertices;
	drawn.baseColor = kind.baseColor;
	drawn.tipColor = kind.tipColor;
	drawn.minScale = kind.minScale;
	drawn.maxScale = kind.maxScale;

	std::vector<FoliageKind> kinds;
	kinds.push_back(std::move(drawn));

	std::shared_ptr<FoliageField> field = std::make_shared<FoliageField>(Foliage::Scatter(settings, std::move(kinds), surface));

	if (field->instances.empty())
		return nullptr;

	return field;
}

FoliageSettings PaintedFoliageScatter::GetSettings(const FoliagePaintKind& kind, const FoliageSettings& common)
{
	FoliageSettings result = common;
	result.endDistance = kind.drawDistance;
	result.fullDensityDistance = kind.drawDistance * 0.4f;
	result.fadeDistance = kind.drawDistance * 0.15f;

	return result;
}
