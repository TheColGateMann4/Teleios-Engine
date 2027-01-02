#pragma once
#include "EditorDocument.h"
#include "Terrain/PaintedFoliage.h"
#include "Terrain/TerrainTileData.h"

#include <string>
#include <vector>

// making terrain and changing its layers and kinds of plants. Each function which changes something is one step of undo.
// It draws nothing and needs no GPU

struct EditorTerrainOptions
{
	float size = 128.0f; // metres of a tile
	std::uint32_t heightSamples = 257;
	std::uint32_t weightResolution = 256;
	float depth = 20.0f; // metres which can be dug below the point
	float height = 60.0f; // metres which can be raised above it
	std::uint32_t tilesX = 1;
	std::uint32_t tilesZ = 1;
	bool hasBody = true; // a static collider
	std::vector<TerrainLayer> layers; // the default ones if empty
};

// which places a layer takes when a landscape is filled by rules
struct EditorFillRule
{
	float minSlope = 0.0f; // degrees
	float maxSlope = 90.0f;
	float minHeight = -TerrainTileData::maxHeight; // of the world
	float maxHeight = TerrainTileData::maxHeight;
	float blend = 5.0f; // degrees and metres over which it fades out
};

namespace EditorTerrain
{
	// grass, dirt, rock and sand, by their colours alone
	std::vector<TerrainLayer> GetDefaultLayers();

	// the tiles which are listed, by their ids
	std::vector<Entity> GetTiles(const EditorDocument& document);
	// null if none is there. x and z of the world
	Entity FindTileAt(const EditorDocument& document, float x, float z);
	DirectX::XMFLOAT3 GetPosition(const Scene& scene, Entity entity);

	// tiles which lie around the point, flat at its height, selected afterwards
	bool Create(EditorDocument& document, const EditorTerrainOptions& options, DirectX::XMFLOAT3 point);

	// whether there is a tile beyond that edge
	bool HasNeighbor(const EditorDocument& document, Entity tile, TerrainEdge side);
	// a tile of the same kind beyond that edge, whose edges take the heights of all tiles which touch it. It has the
	// layers, kinds of plants and collider of the one beside it
	bool AddBeside(EditorDocument& document, std::uint64_t tile, TerrainEdge side);

	// the layers of all tiles which have the same ones as 'tile', which is the landscape which is painted
	bool AddLayer(EditorDocument& document, std::uint64_t tile, const TerrainLayer& layer);
	bool ChangeLayer(EditorDocument& document, std::uint64_t tile, std::uint32_t index, const TerrainLayer& layer);
	// its weight goes to the others. The last one stays
	bool RemoveLayer(EditorDocument& document, std::uint64_t tile, std::uint32_t index);
	// paints the layer where the rule takes the ground, on all of those tiles
	bool FillLayer(EditorDocument& document, std::uint64_t tile, std::uint32_t index, const EditorFillRule& rule);

	// kinds of plants of the scene, each name once
	std::vector<std::shared_ptr<const FoliagePaintKind>> GetKinds(const EditorDocument& document);
	// to all tiles, which have nothing of it yet. The name gets a number if it is taken
	bool AddKind(EditorDocument& document, FoliagePaintKind kind, std::string* name = nullptr);
	// the kind of that name, the painted maps stay
	bool ChangeKind(EditorDocument& document, const std::string& name, FoliagePaintKind kind);
	bool RemoveKind(EditorDocument& document, const std::string& name);
	// everywhere or nowhere, the rules of the kind decide where it grows
	bool FillKind(EditorDocument& document, const std::string& name, bool isFull);

	FoliagePaintKind MakeGrassKind();
	FoliagePaintKind MakeFlowerKind();
	FoliagePaintKind MakePineKind();
	// of the triangles of an imported model, without textures. Throws with the reason
	FoliagePaintKind MakeModelKind(const std::string& path);
}
