#pragma once
#include "Scene/Foliage.h"
#include "Terrain/TerrainTileData.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

class Scene;

// grass and other plants on terrain: the surface for Foliage::Scatter from the tiles of a scene.
//
// Fields are immutable, so ground which changes needs new ones. Scatter one field for each square of a grid over the
// area, each on an entity of its own, and after a change make those of the squares which it touched again
// (GetSquares with the square around the brush). A copy only depends on its square, so the others stay as they are
namespace TerrainFoliage
{
	// where plants grow
	struct Rules
	{
		// names of layers whose weights together have to reach 'minWeight'. Empty: all ground
		std::vector<std::string> layers;
		float minWeight = 0.5f; // 0 to 1
		// optional, for what the ground does not tell, such as the floor of a house. x and z of the world
		std::function<bool(float x, float z)> allows;
	};

	// the tiles of a scene as they are now. Safe to ask from jobs while the tiles are not changed
	class Ground
	{
	public:
		explicit Ground(const Scene& scene);

	public:
		// height of the world, normal, and whether plants may grow: on a tile, not in a hole, and by the rules.
		// Where no tile is, nothing grows
		FoliageSurface Get(float x, float z, const Rules& rules) const;

	private:
		struct Tile
		{
			std::shared_ptr<const TerrainTileData> data;
			DirectX::XMFLOAT3 position;
		};

		std::vector<Tile> m_tiles;
	};

	// a square of the grid with this side length, x and z count squares from the origin of the world
	struct Square
	{
		int x = 0;
		int z = 0;

		bool operator==(const Square&) const = default;
	};

	// those which reach into the area of the world
	std::vector<Square> GetSquares(DirectX::XMFLOAT2 areaMin, DirectX::XMFLOAT2 areaMax, float squareSize);

	// the field of one square. Its area and seed follow from the square, the rest is taken from 'settings'
	FoliageField ScatterSquare(const Ground& ground, const Rules& rules, const FoliageScatterSettings& settings, float squareSize, Square square,
		std::vector<FoliageKind> kinds);
}
