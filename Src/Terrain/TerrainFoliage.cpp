#include "TerrainFoliage.h"

#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainQueries.h"

#include <cmath>

TerrainFoliage::Ground::Ground(const Scene& scene)
{
	const Registry& registry = scene.GetRegistry();

	registry.ForEach<TerrainComponent, TransformComponent>([&](Entity entity, const TerrainComponent& terrain, const TransformComponent& transform)
		{
			if (!scene.IsAlive(entity) || terrain.tile == nullptr)
				return;

			// the matrices of a new or moved entity may not be up to date
			DirectX::XMMATRIX world = transform.CalculateLocalTransform();

			for (Entity parent = registry.Get<HierarchyComponent>(entity).parent; !parent.IsNull(); parent = registry.Get<HierarchyComponent>(parent).parent)
				world = DirectX::XMMatrixMultiply(world, registry.Get<TransformComponent>(parent).CalculateLocalTransform());

			Tile tile{ terrain.tile, {} };
			DirectX::XMStoreFloat3(&tile.position, world.r[3]);

			m_tiles.push_back(std::move(tile));
		});
}

FoliageSurface TerrainFoliage::Ground::Get(float x, float z, const Rules& rules) const
{
	FoliageSurface result;
	result.allowed = false;

	for (const Tile& tile : m_tiles)
	{
		const TerrainTileData& data = *tile.data;
		const float localX = x - tile.position.x;
		const float localZ = z - tile.position.z;

		const std::optional<float> height = TerrainQueries::GetHeight(data, localX, localZ);

		if (!height)
			continue;

		result.height = tile.position.y + *height;
		result.normal = *TerrainQueries::GetNormal(data, localX, localZ);
		result.allowed = !TerrainQueries::IsHole(data, localX, localZ);

		if (result.allowed && !rules.layers.empty())
		{
			const float scale = static_cast<float>(data.weightResolution) / data.size;
			const std::uint32_t texelX = (std::min)(static_cast<std::uint32_t>(localX * scale), data.weightResolution - 1);
			const std::uint32_t texelZ = (std::min)(static_cast<std::uint32_t>(localZ * scale), data.weightResolution - 1);
			std::uint32_t weight = 0;

			for (std::uint32_t layer = 0; layer < data.layers.size(); layer++)
				if (std::ranges::find(rules.layers, data.layers[layer].name) != rules.layers.end())
					weight += data.GetWeight(layer, texelX, texelZ);

			result.allowed = static_cast<float>(weight) >= rules.minWeight * 255.0f;
		}

		if (result.allowed && rules.allows)
			result.allowed = rules.allows(x, z);

		break;
	}

	return result;
}

std::vector<TerrainFoliage::Square> TerrainFoliage::GetSquares(DirectX::XMFLOAT2 areaMin, DirectX::XMFLOAT2 areaMax, float squareSize)
{
	THROW_INTERNAL_ERROR_IF("Squares of plants need a size above 0 and an area", !(squareSize > 0.0f && areaMax.x > areaMin.x && areaMax.y > areaMin.y));

	const int firstX = static_cast<int>(std::floor(areaMin.x / squareSize));
	const int firstZ = static_cast<int>(std::floor(areaMin.y / squareSize));
	const int endX = static_cast<int>(std::ceil(areaMax.x / squareSize));
	const int endZ = static_cast<int>(std::ceil(areaMax.y / squareSize));

	std::vector<Square> squares;

	for (int z = firstZ; z < endZ; z++)
		for (int x = firstX; x < endX; x++)
			squares.push_back({ x, z });

	return squares;
}

FoliageField TerrainFoliage::ScatterSquare(const Ground& ground, const Rules& rules, const FoliageScatterSettings& settings, float squareSize, Square square,
	std::vector<FoliageKind> kinds)
{
	FoliageScatterSettings own = settings;
	own.areaMin = { static_cast<float>(square.x) * squareSize, static_cast<float>(square.z) * squareSize };
	own.areaMax = { own.areaMin.x + squareSize, own.areaMin.y + squareSize };
	own.seed = settings.seed ^ (static_cast<std::uint32_t>(square.x) * 73856093u) ^ (static_cast<std::uint32_t>(square.z) * 19349663u);

	return Foliage::Scatter(own, std::move(kinds), [&](float x, float z) { return ground.Get(x, z, rules); });
}
