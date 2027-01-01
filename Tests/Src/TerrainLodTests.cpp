// levels of detail of drawn terrain, and what the importer does with the textures of tiles. None of it needs a GPU
#include "Importer/AssetImport.h"
#include "Terrain/TerrainFile.h"
#include "Terrain/TerrainLod.h"
#include "Terrain/TerrainQueries.h"
#include "Assets/AssetList.h"

#include <doctest/doctest.h>

#include <DirectXTex.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <map>
#include <random>
#include <set>

namespace
{
	using DirectX::XMFLOAT3;

	namespace fs = std::filesystem;

	// rough everywhere, so that a vertex at the wrong place or a wrong diagonal shows. A function of the sample in the
	// world, so that neighbors agree on their edge
	float GetRoughHeight(std::int64_t x, std::int64_t z)
	{
		const std::uint64_t mixed = (static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ull) ^ (static_cast<std::uint64_t>(z) * 0xC2B2AE3D27D4EB4Full);

		return static_cast<float>((mixed >> 40) % 1000) * 0.006f;
	}

	TerrainTileData MakeTile(float size, std::uint32_t samples, int tileX = 0, int tileZ = 0)
	{
		TerrainTileData tile = TerrainTileData::Create(size, samples, -2.0f, 20.0f, { TerrainLayer{ "Ground" } }, 4);

		const std::int64_t cells = samples - 1;

		for (std::uint32_t z = 0; z < samples; z++)
			for (std::uint32_t x = 0; x < samples; x++)
				tile.SetSampleHeight(x, z, GetRoughHeight(tileX * cells + x, tileZ * cells + z));

		return tile;
	}

	struct World
	{
		float size = 0.0f;
		std::uint32_t gridCells = 0;
		int tilesPerSide = 0;
		std::vector<TerrainTileData> tiles;
		std::vector<TerrainLod::NodeHeights> heights;
		std::vector<XMFLOAT3> positions;
		float lowest = FLT_MAX;
		float highest = -FLT_MAX;

		World(int tilesPerSide_, float size_, std::uint32_t samples, std::uint32_t gridCells_)
			:
			size(size_),
			gridCells(gridCells_),
			tilesPerSide(tilesPerSide_)
		{
			for (int z = 0; z < tilesPerSide; z++)
				for (int x = 0; x < tilesPerSide; x++)
				{
					tiles.push_back(MakeTile(size, samples, x, z));
					heights.emplace_back(tiles.back(), gridCells);
					positions.push_back({ static_cast<float>(x) * size, 1.0f, static_cast<float>(z) * size });

					const TerrainLod::HeightBounds& bounds = heights.back().Get(heights.back().GetLevelCount() - 1, 0, 0);
					lowest = std::min(lowest, 1.0f + bounds.lowest);
					highest = std::max(highest, 1.0f + bounds.highest);
				}
		}

		TerrainLod::Ranges GetRanges(float levelDistance) const
		{
			return TerrainLod::MakeRanges(tiles.front().GetCellSize() * static_cast<float>(gridCells), levelDistance);
		}

		TerrainLod::View GetView(XMFLOAT3 eye) const
		{
			TerrainLod::View view;
			view.eye = eye;
			view.verticalDistance = TerrainLod::GetVerticalDistance(eye.y, lowest, highest);

			return view;
		}

		std::vector<TerrainLod::Node> Select(size_t tile, float levelDistance, const TerrainLod::View& view) const
		{
			std::vector<TerrainLod::Node> nodes;
			TerrainLod::Select(heights[tile], positions[tile], size, GetRanges(levelDistance), view, nodes);

			return nodes;
		}
	};

	// eyes inside, on edges and corners, just outside, far away and high above
	std::vector<XMFLOAT3> MakeEyes(float worldSize, unsigned int randomCount)
	{
		const float middle = worldSize / 2.0f;

		std::vector<XMFLOAT3> eyes = {
			{ middle, 5.0f, middle }, { 0.0f, 3.0f, 0.0f }, { middle, 2.0f, 0.0f }, { worldSize, 4.0f, middle },
			{ -0.3f * worldSize, 8.0f, middle }, { middle, worldSize, middle }, { 4.0f * worldSize, 10.0f, 4.0f * worldSize } };

		std::mt19937 random(11);
		std::uniform_real_distribution<float> along(-0.5f * worldSize, 1.5f * worldSize);
		std::uniform_real_distribution<float> height(-5.0f, 0.4f * worldSize);

		for (unsigned int i = 0; i < randomCount; i++)
			eyes.push_back({ along(random), height(random), along(random) });

		return eyes;
	}

	using Key = std::array<float, 3>;

	Key ToKey(XMFLOAT3 position)
	{
		return { { position.x, position.y, position.z } };
	}

	// the triangles of a node with the vertex positions of the shader, without those which have no area left
	template<class Function>
	void ForEachTriangle(const World& world, size_t tile, const TerrainLod::Ranges& ranges, const TerrainLod::View& view,
		const TerrainLod::Node& node, const Function& function)
	{
		static const std::vector<std::uint16_t> indices = TerrainLod::MakeGridIndices();
		constexpr std::uint32_t width = TerrainLod::maxGridCells + 1;

		for (size_t i = 0; i < indices.size(); i += 3)
		{
			std::array<XMFLOAT3, 3> triangle;

			for (size_t corner = 0; corner < 3; corner++)
			{
				const std::uint32_t x = std::min<std::uint32_t>(indices[i + corner] % width, world.gridCells);
				const std::uint32_t z = std::min<std::uint32_t>(indices[i + corner] / width, world.gridCells);

				triangle[corner] = TerrainLod::GetVertexPosition(world.tiles[tile], world.positions[tile], world.gridCells, ranges, view, node, x, z);
			}

			if (ToKey(triangle[0]) != ToKey(triangle[1]) && ToKey(triangle[1]) != ToKey(triangle[2]) && ToKey(triangle[2]) != ToKey(triangle[0]))
				function(triangle);
		}
	}

	// every edge of the mesh belongs to two triangles, except those on the outer border of the world. An edge with one
	// is a crack or a T-junction
	size_t CountOpenEdges(const World& world, float levelDistance, const TerrainLod::View& view)
	{
		std::map<std::pair<Key, Key>, int> edges;
		const TerrainLod::Ranges ranges = world.GetRanges(levelDistance);

		for (size_t tile = 0; tile < world.tiles.size(); tile++)
			for (const TerrainLod::Node& node : world.Select(tile, levelDistance, view))
				ForEachTriangle(world, tile, ranges, view, node, [&](const std::array<XMFLOAT3, 3>& triangle)
					{
						for (size_t i = 0; i < 3; i++)
						{
							Key first = ToKey(triangle[i]);
							Key second = ToKey(triangle[(i + 1) % 3]);

							if (second < first)
								std::swap(first, second);

							edges[{ first, second }]++;
						}
					});

		const float end = static_cast<float>(world.tilesPerSide) * world.size;
		size_t open = 0;

		for (const auto& [edge, count] : edges)
		{
			const auto& [a, b] = edge;
			const bool isBorder = (a[0] == 0.0f && b[0] == 0.0f) || (a[0] == end && b[0] == end)
				|| (a[2] == 0.0f && b[2] == 0.0f) || (a[2] == end && b[2] == end);

			// the outer border itself doesn't matter: a partly moved vertex of it can leave an upright sliver there
			if (!isBorder && count != 2)
				open++;
		}

		return open;
	}

	// level of the node over every cell of the world, -1 where there is none or more than one
	std::vector<int> GetLevelMap(const World& world, float levelDistance, const TerrainLod::View& view)
	{
		const std::uint32_t cells = world.tiles.front().GetCellCount();
		const std::uint32_t side = cells * static_cast<std::uint32_t>(world.tilesPerSide);
		std::vector<int> levels(size_t{ side } * side, -1);
		std::vector<int> counts(levels.size(), 0);

		for (size_t tile = 0; tile < world.tiles.size(); tile++)
		{
			const std::uint32_t originX = static_cast<std::uint32_t>(tile % world.tilesPerSide) * cells;
			const std::uint32_t originZ = static_cast<std::uint32_t>(tile / world.tilesPerSide) * cells;

			for (const TerrainLod::Node& node : world.Select(tile, levelDistance, view))
				for (std::uint32_t z = 0; z < world.gridCells << node.level; z++)
					for (std::uint32_t x = 0; x < world.gridCells << node.level; x++)
					{
						const size_t cell = size_t{ originZ + node.z + z } * side + originX + node.x + x;
						counts.at(cell)++;
						levels[cell] = static_cast<int>(node.level);
					}
		}

		for (size_t i = 0; i < levels.size(); i++)
			if (counts[i] != 1)
				levels[i] = -1;

		return levels;
	}
}

TEST_SUITE("TerrainLod")
{
	TEST_CASE("nodes cover every cell once and neighbors differ by at most one level")
	{
		const World world(2, 64.0f, 129, 8);
		std::set<int> seenLevels;

		for (const float levelDistance : { TerrainLod::minLevelDistance, TerrainLod::defaultLevelDistance, 9.0f })
			for (const XMFLOAT3& eye : MakeEyes(128.0f, 60))
			{
				const std::vector<int> levels = GetLevelMap(world, levelDistance, world.GetView(eye));
				constexpr std::uint32_t side = 256;

				size_t uncovered = 0;
				size_t jumps = 0;

				for (std::uint32_t z = 0; z < side; z++)
					for (std::uint32_t x = 0; x < side; x++)
					{
						const int level = levels[size_t{ z } * side + x];
						uncovered += level < 0;
						seenLevels.insert(level);

						// also across corners
						for (const auto& [dx, dz] : { std::pair{ 1, 0 }, std::pair{ 0, 1 }, std::pair{ 1, 1 }, std::pair{ -1, 1 } })
						{
							const int otherX = static_cast<int>(x) + dx;
							const int otherZ = static_cast<int>(z) + dz;

							if (otherX >= 0 && otherX < static_cast<int>(side) && otherZ < static_cast<int>(side))
								jumps += std::abs(level - levels[size_t{ static_cast<std::uint32_t>(otherZ) } * side + otherX]) > 1;
						}
					}

				CHECK(uncovered == 0);
				CHECK(jumps == 0);
			}

		CHECK(seenLevels == std::set<int>{ 0, 1, 2, 3, 4 });
	}

	TEST_CASE("the morphed triangles of all nodes and tiles have no cracks")
	{
		const World world(2, 32.0f, 65, 8);
		size_t partlyMoved = 0;

		for (const float levelDistance : { TerrainLod::minLevelDistance, TerrainLod::defaultLevelDistance, 6.0f })
			for (const XMFLOAT3& eye : MakeEyes(64.0f, 20))
			{
				const TerrainLod::View view = world.GetView(eye);

				CHECK(CountOpenEdges(world, levelDistance, view) == 0);

				const TerrainLod::Ranges ranges = world.GetRanges(levelDistance);

				for (const TerrainLod::Node& node : world.Select(0, levelDistance, view))
				{
					const XMFLOAT3 middle = TerrainLod::GetVertexPosition(world.tiles[0], world.positions[0], 8, ranges, view, node, 4, 4);
					const float morph = TerrainLod::GetMorph(ranges, node.level, world.heights[0].GetLevelCount(),
						TerrainLod::GetDistance(view.eye, middle.x, middle.z, view.verticalDistance));

					partlyMoved += morph > 0.0f && morph < 1.0f;
				}
			}

		// otherwise the test would say little
		CHECK(partlyMoved > 0);

		// also tiles which have fewer cells than the grid, whose vertices are clamped
		const World tiny(2, 4.0f, 9, 8);
		CHECK(CountOpenEdges(tiny, 4.0f, tiny.GetView({ 1.0f, 2.0f, 3.0f })) == 0);
	}

	TEST_CASE("one level everywhere has no cracks and moves nothing")
	{
		const World world(2, 32.0f, 65, 8);

		for (int level = 0; level < 6; level++)
		{
			TerrainLod::View view = world.GetView({ 10.0f, 5.0f, 10.0f });
			view.uniformLevel = level;

			CHECK(CountOpenEdges(world, 4.0f, view) == 0);

			for (const TerrainLod::Node& node : world.Select(0, 4.0f, view))
				CHECK(node.level == static_cast<std::uint32_t>(std::min(level, 3)));
		}
	}

	TEST_CASE("the finest level has the triangles of the queries")
	{
		const World world(1, 64.0f, 65, 32);
		const TerrainLod::View view = world.GetView({ 32.0f, 5.0f, 32.0f });
		const TerrainLod::Ranges ranges = world.GetRanges(TerrainLod::defaultLevelDistance);
		const std::vector<TerrainLod::Node> nodes = world.Select(0, TerrainLod::defaultLevelDistance, view);
		size_t triangles = 0;
		float worst = 0.0f;

		for (const TerrainLod::Node& node : nodes)
		{
			CHECK(node.level == 0);

			ForEachTriangle(world, 0, ranges, view, node, [&](const std::array<XMFLOAT3, 3>& triangle)
				{
					triangles++;

					// points inside, which tell both diagonals apart
					for (const Key& weights : { Key{ { 0.6f, 0.2f, 0.2f } }, Key{ { 0.2f, 0.6f, 0.2f } }, Key{ { 0.2f, 0.2f, 0.6f } } })
					{
						float x = 0.0f;
						float y = 0.0f;
						float z = 0.0f;

						for (size_t i = 0; i < 3; i++)
						{
							x += triangle[i].x * weights[i];
							y += triangle[i].y * weights[i];
							z += triangle[i].z * weights[i];
						}

						worst = std::max(worst, std::fabs(y - 1.0f - *TerrainQueries::GetHeight(world.tiles[0], x, z)));
					}

					// clockwise seen from above, the front in the engine
					const float crossY = (triangle[1].z - triangle[0].z) * (triangle[2].x - triangle[0].x)
						- (triangle[1].x - triangle[0].x) * (triangle[2].z - triangle[0].z);
					CHECK(crossY > 0.0f);
				});
		}

		CHECK(triangles == 64 * 64 * 2);
		CHECK(worst < 0.001f);
	}

	TEST_CASE("every node knows its lowest and highest height")
	{
		const TerrainTileData tile = MakeTile(100.0f, 129);
		const TerrainLod::NodeHeights heights(tile, 16);

		REQUIRE(heights.GetLevelCount() == 4);

		for (std::uint32_t level = 0; level < 4; level++)
		{
			const std::uint32_t nodeCells = 16u << level;

			for (std::uint32_t nodeZ = 0; nodeZ < 128 / nodeCells; nodeZ++)
				for (std::uint32_t nodeX = 0; nodeX < 128 / nodeCells; nodeX++)
				{
					float lowest = FLT_MAX;
					float highest = -FLT_MAX;

					for (std::uint32_t z = nodeZ * nodeCells; z <= (nodeZ + 1) * nodeCells; z++)
						for (std::uint32_t x = nodeX * nodeCells; x <= (nodeX + 1) * nodeCells; x++)
						{
							lowest = std::min(lowest, tile.GetSampleHeight(x, z));
							highest = std::max(highest, tile.GetSampleHeight(x, z));
						}

					CHECK(heights.Get(level, nodeX, nodeZ).lowest == doctest::Approx(lowest));
					CHECK(heights.Get(level, nodeX, nodeZ).highest == doctest::Approx(highest));
				}
		}
	}

	TEST_CASE("culling keeps every node which has a vertex in the view")
	{
		const World world(2, 32.0f, 65, 8);
		const TerrainLod::Ranges ranges = world.GetRanges(TerrainLod::defaultLevelDistance);

		std::mt19937 random(3);
		std::uniform_real_distribution<float> along(-20.0f, 84.0f);
		std::uniform_real_distribution<float> height(-3.0f, 30.0f);
		size_t dropped = 0;

		for (int i = 0; i < 25; i++)
		{
			const XMFLOAT3 eye = { along(random), height(random), along(random) };
			const XMFLOAT3 target = { along(random), 3.0f, along(random) };

			const DirectX::XMMATRIX viewProjection = DirectX::XMMatrixLookAtLH(DirectX::XMLoadFloat3(&eye), DirectX::XMLoadFloat3(&target), DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f))
				* DirectX::XMMatrixPerspectiveFovLH(1.0f, 1.5f, 0.1f, 60.0f);

			Frustum frustum;
			frustum.Update(viewProjection);

			const TerrainLod::View all = world.GetView(eye);
			TerrainLod::View culled = all;
			culled.frustum = &frustum;

			for (size_t tile = 0; tile < world.tiles.size(); tile++)
			{
				const std::vector<TerrainLod::Node> kept = world.Select(tile, TerrainLod::defaultLevelDistance, culled);

				for (const TerrainLod::Node& node : world.Select(tile, TerrainLod::defaultLevelDistance, all))
				{
					const bool isKept = std::ranges::any_of(kept, [&](const TerrainLod::Node& other)
						{
							return other.x == node.x && other.z == node.z && other.level == node.level;
						});

					if (isKept)
						continue;

					dropped++;
					bool isVisible = false;

					ForEachTriangle(world, tile, ranges, all, node, [&](const std::array<XMFLOAT3, 3>& triangle)
						{
							for (const XMFLOAT3& vertex : triangle)
								isVisible = isVisible || frustum.HasInside(Point{ vertex });
						});

					CHECK_FALSE(isVisible);
				}
			}
		}

		CHECK(dropped > 0);
	}

	TEST_CASE("the importer adds the textures of the layers of a tile")
	{
		const fs::path root = fs::temp_directory_path() / "teleios_terrain_textures";
		fs::remove_all(root);
		fs::create_directories(root / "Assets");

		// small pictures as the textures
		{
			DirectX::ScratchImage image;
			REQUIRE(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, 4, 4, 1, 1)));
			std::fill_n(image.GetPixels(), image.GetPixelsSize(), std::uint8_t{ 200 });

			for (const char* name : { "albedo.png", "normal.png", "orm.png" })
				REQUIRE(SUCCEEDED(DirectX::SaveToWICFile(*image.GetImage(0, 0, 0), DirectX::WIC_FLAGS_NONE,
					DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), (root / "Assets" / name).c_str())));
		}

		TerrainLayer first{ "First", "Assets/albedo.png", "Assets/normal.png", "Assets/orm.png" };
		TerrainLayer second{ "Second", "Assets/albedo.png" };
		TerrainFile::Save(root / "Assets" / "tile.terrain", TerrainTileData::Create(16.0f, 17, 0.0f, 1.0f, { first, second }, 4));

		AssetImport::Options options;
		options.root = root;
		options.contentFolder = root / "Content";

		REQUIRE(AssetImport::Add(options, root / "Assets" / "tile.terrain", {}));

		const AssetImport::Result result = AssetImport::Import(options);
		CHECK(result.errors.empty());
		CHECK(result.imported == 4);

		const AssetList list = AssetList::Load(root / AssetImport::listPath);
		CHECK(list.GetEntries().size() == 4);
		CHECK(list.Find("Assets/albedo.png", AssetType::Texture, {}) != nullptr);
		CHECK(list.Find("Assets/normal.png", AssetType::Texture, { { "usage", "data" } }) != nullptr);
		CHECK(list.Find("Assets/orm.png", AssetType::Texture, { { "usage", "data" } }) != nullptr);

		// nothing changed, and the textures stay listed
		const AssetImport::Result again = AssetImport::Import(options);
		CHECK(again.imported == 0);
		CHECK(again.unchanged == 4);

		// a missing texture is an error which names the tile
		fs::remove(root / "Assets" / "orm.png");
		const AssetImport::Result missing = AssetImport::Import(options);
		CHECK_FALSE(missing.errors.empty());

		fs::remove_all(root);
	}
}
