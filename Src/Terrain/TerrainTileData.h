#pragma once
#include "Includes/CppIncludes.h"
#include "System/GridChanges.h"

#include <DirectXMath.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// one layer of the ground, such as grass or rock. Textures are paths of their sources, an empty one is none
struct TerrainLayer
{
	std::string name;
	std::string albedoTexture;
	std::string normalTexture;
	std::string ormTexture; // occlusion, roughness, metalness
	float repeatSize = 4.0f; // metres which the textures cover once
	DirectX::XMFLOAT3 tint = { 1.0f, 1.0f, 1.0f };
	bool hidesRepetition = false; // turns and shifts the textures from place to place, for grass or earth but not for bricks
};

// parts of the grids of a tile in the change log of a tile
enum class TerrainGrid
{
	Heights, // samples
	Weights, // texels
	Holes // cells
};

// a square piece of terrain. It lies from its corner in +X and +Z, the entity which has it gives the position of the corner.
//
// Heights are samples of a grid with the spacing size / (heightSamples - 1), row after row along X, the rows follow in +Z.
// The samples on an edge are at the same places as those of the neighbour there, which has to have the same values.
// Every cell of the grid is two triangles, split from its corner with the lowest x and z to the one with the highest:
// queries, collider and renderer use the same ones.
//
// Weights of the layers are texels which cover the tile, layer after layer. Holes are one bit for each cell of the grid
struct TerrainTileData
{
	static constexpr float defaultSize = 1024.0f;
	static constexpr std::uint32_t defaultHeightSamples = 257;
	static constexpr std::uint32_t defaultWeightResolution = 256;

	static constexpr float minSize = 1.0f;
	static constexpr float maxSize = 100000.0f;
	static constexpr float maxHeight = 100000.0f; // of the lowest height in both directions, and of the range
	static constexpr float minHeightRange = 0.001f;
	static constexpr std::uint32_t maxHeightSamples = 4097;
	static constexpr std::uint32_t maxWeightResolution = 4096;
	static constexpr std::uint32_t maxLayers = 8;
	static constexpr std::uint16_t maxStoredHeight = 65535;

	float size = defaultSize; // metres along X and Z
	std::uint32_t heightSamples = defaultHeightSamples; // per side, 2^k + 1
	float lowestHeight = 0.0f; // of a stored 0
	float heightRange = 100.0f; // from there to a stored 65535
	std::uint32_t weightResolution = defaultWeightResolution; // texels per side

	std::vector<std::uint16_t> heights; // heightSamples * heightSamples
	std::vector<std::uint8_t> weights; // weightResolution * weightResolution for each layer
	std::vector<std::uint8_t> holes; // bit (z * cells + x) % 8 of byte (z * cells + x) / 8
	std::vector<TerrainLayer> layers; // 1 to maxLayers

	// runtime data, not saved: what TerrainEditing changed, see TerrainGrid
	GridChangeLog<3> changes;

	// flat at the lowest height without holes, all of it the first layer. Throws like Validate
	static TerrainTileData Create(float size, std::uint32_t heightSamples, float lowestHeight, float heightRange,
		std::vector<TerrainLayer> layers = { TerrainLayer{ "Ground" } }, std::uint32_t weightResolution = defaultWeightResolution);

	// throws with the reason if a value is out of its limits or an array has another size than the values ask for
	void Validate() const;

	std::uint32_t GetCellCount() const; // per side
	float GetCellSize() const;

	float GetSampleHeight(std::uint32_t x, std::uint32_t z) const;
	void SetSampleHeight(std::uint32_t x, std::uint32_t z, float height); // clamped to the range
	std::uint16_t QuantizeHeight(float height) const; // same

	bool IsHoleCell(std::uint32_t x, std::uint32_t z) const;
	void SetHole(std::uint32_t x, std::uint32_t z, bool isHole);
	static size_t GetHoleByteCount(std::uint32_t heightSamples);

	std::uint8_t GetWeight(std::uint32_t layer, std::uint32_t x, std::uint32_t z) const;
	void SetWeight(std::uint32_t layer, std::uint32_t x, std::uint32_t z, std::uint8_t weight);

	// scales the weights of every texel to a sum of 255, a texel without weight gets the first layer
	void NormalizeWeights();

	// bytes of the object and what it holds
	size_t GetMemorySize() const;
};

enum class TerrainEdge
{
	LowX, // x = 0
	HighX,
	LowZ,
	HighZ
};

// edges shared with a neighbour. 'edge' is the one of 'tile', the neighbour lies beyond it and touches it with its opposite edge.
// Both need the same size and number of samples, their height ranges may differ
namespace TerrainEdges
{
	// gives the neighbour the heights of the edge, rounded to its range. Throws if one does not fit into it
	void CopyEdge(const TerrainTileData& tile, TerrainEdge edge, TerrainTileData& neighbour);

	// largest difference in metres
	float GetEdgeDifference(const TerrainTileData& tile, TerrainEdge edge, const TerrainTileData& neighbour);
}
