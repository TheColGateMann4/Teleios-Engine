#include "Foliage.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>

namespace
{
	// the engine's own, so that a seed gives the same field with every library
	class Random
	{
	public:
		Random(std::uint32_t seed)
			:
			m_state(seed * 747796405u + 2891336453u)
		{

		}

		std::uint32_t Next()
		{
			m_state = m_state * 747796405u + 2891336453u;
			const std::uint32_t word = ((m_state >> ((m_state >> 28u) + 4u)) ^ m_state) * 277803737u;

			return (word >> 22u) ^ word;
		}

		// 0 up to but not 1
		float Unit()
		{
			return float(Next() >> 8) * (1.0f / 16777216.0f);
		}

		float Range(float from, float to)
		{
			return from + (to - from) * Unit();
		}

	private:
		std::uint32_t m_state;
	};

	struct Candidate
	{
		std::uint64_t key; // kind, then cell
		FoliageInstance instance;
	};

	// how far a kind reaches from its foot at scale 1
	float GetReach(const FoliageKind& kind)
	{
		float reach = 0.0f;

		for (const FoliageVertex& vertex : kind.vertices)
			reach = (std::max)(reach, std::sqrt(vertex.position.x * vertex.position.x + vertex.position.y * vertex.position.y + vertex.position.z * vertex.position.z));

		return reach;
	}

	float GetDistance(const BoundingBox& box, DirectX::XMFLOAT3 point)
	{
		const float x = point.x - std::clamp(point.x, box.min.x, box.max.x);
		const float y = point.y - std::clamp(point.y, box.min.y, box.max.y);
		const float z = point.z - std::clamp(point.z, box.min.z, box.max.z);

		return std::sqrt(x * x + y * y + z * z);
	}
}

FoliageField Foliage::Scatter(const FoliageScatterSettings& settings, std::vector<FoliageKind> kinds, const std::function<FoliageSurface(float x, float z)>& surface)
{
	const float width = settings.areaMax.x - settings.areaMin.x;
	const float depth = settings.areaMax.y - settings.areaMin.y;

	THROW_INTERNAL_ERROR_IF("Foliage needs an area", !(width > 0.0f && depth > 0.0f));
	THROW_INTERNAL_ERROR_IF("Foliage needs a density and a cell size above 0", !(settings.density > 0.0f && settings.cellSize > 0.0f));
	THROW_INTERNAL_ERROR_IF("Foliage needs a kind", kinds.empty());

	float totalWeight = 0.0f;

	for (const FoliageKind& kind : kinds)
	{
		THROW_INTERNAL_ERROR_IF("Foliage kinds need triangles", kind.vertices.empty() || kind.vertices.size() % 3 != 0);
		THROW_INTERNAL_ERROR_IF("Foliage kinds can't have a negative weight", !(kind.weight >= 0.0f));

		totalWeight += kind.weight;
	}

	THROW_INTERNAL_ERROR_IF("Foliage needs a kind with a weight", !(totalWeight > 0.0f));

	// one copy at a random place in each square of a grid, which spreads them more evenly than free places
	const float spacing = 1.0f / std::sqrt(settings.density);
	const unsigned int columns = static_cast<unsigned int>(std::ceil(width / spacing));
	const unsigned int rows = static_cast<unsigned int>(std::ceil(depth / spacing));
	const std::uint64_t cellColumns = static_cast<std::uint64_t>(std::ceil(width / settings.cellSize));

	Random random(settings.seed);

	std::vector<Candidate> candidates;
	candidates.reserve(static_cast<size_t>(columns) * rows);

	for (unsigned int row = 0; row < rows; row++)
		for (unsigned int column = 0; column < columns; column++)
		{
			// all numbers are taken for every square, so that the surface doesn't move the other copies
			const float x = settings.areaMin.x + (float(column) + random.Unit()) * spacing;
			const float z = settings.areaMin.y + (float(row) + random.Unit()) * spacing;
			float pick = random.Unit() * totalWeight;
			const float angle = random.Range(0.0f, DirectX::XM_2PI);
			const float scale = random.Unit();
			const float variation = random.Unit();

			// the last squares reach beyond the area
			if (x >= settings.areaMax.x || z >= settings.areaMax.y)
				continue;

			const FoliageSurface ground = surface ? surface(x, z) : FoliageSurface{};

			if (!ground.allowed || ground.normal.y < settings.minNormalY)
				continue;

			std::uint32_t kind = 0;

			while (kind + 1 < kinds.size() && pick >= kinds[kind].weight)
				pick -= kinds[kind++].weight;

			const std::uint64_t cellX = static_cast<std::uint64_t>((x - settings.areaMin.x) / settings.cellSize);
			const std::uint64_t cellZ = static_cast<std::uint64_t>((z - settings.areaMin.y) / settings.cellSize);

			Candidate& candidate = candidates.emplace_back();
			candidate.key = (std::uint64_t(kind) << 48) + cellZ * cellColumns + cellX;
			candidate.instance = { { x, ground.height, z }, angle, kinds[kind].minScale + (kinds[kind].maxScale - kinds[kind].minScale) * scale, 0.0f, variation, 0.0f };
		}

	std::ranges::stable_sort(candidates, {}, &Candidate::key);

	FoliageField field;
	field.instances.reserve(candidates.size());

	for (size_t begin = 0; begin < candidates.size();)
	{
		size_t end = begin + 1;

		while (end < candidates.size() && candidates[end].key == candidates[begin].key)
			end++;

		// random order, so that any first part of a cell covers it evenly
		for (size_t i = end - 1; i > begin; i--)
			std::swap(candidates[i].instance, candidates[begin + random.Next() % (i - begin + 1)].instance);

		FoliageCell& cell = field.cells.emplace_back();
		cell.kind = static_cast<std::uint32_t>(candidates[begin].key >> 48);
		cell.firstInstance = static_cast<std::uint32_t>(begin);
		cell.instanceCount = static_cast<std::uint32_t>(end - begin);

		const float reach = GetReach(kinds[cell.kind]);

		for (size_t i = begin; i < end; i++)
		{
			FoliageInstance instance = candidates[i].instance;
			instance.rank = (float(i - begin) + 0.5f) / float(cell.instanceCount);

			const DirectX::XMFLOAT3& position = instance.position;
			const float size = reach * instance.scale;

			cell.bounds.Add(BoundingBox({ position.x - size, position.y - size, position.z - size }, { position.x + size, position.y + size, position.z + size }));

			field.instances.push_back(instance);
		}

		begin = end;
	}

	field.kinds = std::move(kinds);

	return field;
}

std::vector<FoliageVertex> Foliage::CreateGrassTuft(unsigned int bladeCount, float height, float bladeWidth, float spread, std::uint32_t seed)
{
	using DirectX::FXMVECTOR;
	using DirectX::XM_2PI;
	using DirectX::XMStoreFloat3;
	using DirectX::XMVECTOR;
	using DirectX::XMVector3Cross;
	using DirectX::XMVector3Normalize;
	using DirectX::XMVectorAdd;
	using DirectX::XMVectorScale;
	using DirectX::XMVectorSet;
	using DirectX::XMVectorSubtract;

	Random random(seed);
	std::vector<FoliageVertex> vertices;

	for (unsigned int blade = 0; blade < bladeCount; blade++)
	{
		const float angle = XM_2PI * (float(blade) + random.Unit()) / float(bladeCount);
		const XMVECTOR outwards = XMVectorSet(std::cos(angle), 0.0f, std::sin(angle), 0.0f);
		const XMVECTOR side = XMVectorSet(-std::sin(angle), 0.0f, std::cos(angle), 0.0f);
		const XMVECTOR foot = XMVectorScale(outwards, spread * random.Unit());
		const float length = height * random.Range(0.65f, 1.0f);
		const float lean = length * random.Range(0.15f, 0.5f);

		const XMVECTOR middle = XMVectorAdd(foot, XMVectorAdd(XMVectorScale(outwards, lean * 0.35f), XMVectorSet(0.0f, length * 0.6f, 0.0f, 0.0f)));
		const XMVECTOR tip = XMVectorAdd(foot, XMVectorAdd(XMVectorScale(outwards, lean), XMVectorSet(0.0f, length, 0.0f, 0.0f)));
		const XMVECTOR half = XMVectorScale(side, bladeWidth * 0.5f);
		const XMVECTOR narrow = XMVectorScale(side, bladeWidth * 0.32f);

		const XMVECTOR normal = XMVector3Normalize(XMVector3Cross(side, XMVectorSubtract(tip, foot)));

		const auto add = [&](FXMVECTOR position)
			{
				FoliageVertex& vertex = vertices.emplace_back();
				XMStoreFloat3(&vertex.position, position);
				XMStoreFloat3(&vertex.normal, normal);
			};

		add(XMVectorSubtract(foot, half));
		add(XMVectorAdd(foot, half));
		add(XMVectorSubtract(middle, narrow));

		add(XMVectorSubtract(middle, narrow));
		add(XMVectorAdd(foot, half));
		add(XMVectorAdd(middle, narrow));

		add(XMVectorSubtract(middle, narrow));
		add(XMVectorAdd(middle, narrow));
		add(tip);
	}

	return vertices;
}

float Foliage::GetDensity(const FoliageSettings& settings, float distance)
{
	if (distance >= settings.endDistance)
		return 0.0f;

	const float range = settings.endDistance - settings.fullDensityDistance;
	const float part = range > 0.0f ? std::clamp((distance - settings.fullDensityDistance) / range, 0.0f, 1.0f) : 0.0f;

	return 1.0f + (std::clamp(settings.endDensity, 0.0f, 1.0f) - 1.0f) * part;
}

std::uint32_t Foliage::GetDrawnCount(std::uint32_t instanceCount, float density)
{
	// copies with a rank below this are not shrunk to nothing
	const float rank = density * (1.0f + thinningBand);

	if (rank >= 1.0f)
		return instanceCount;

	return (std::min)(instanceCount, static_cast<std::uint32_t>(std::ceil((std::max)(rank, 0.0f) * float(instanceCount))));
}

void Foliage::GetDraws(const FoliageField& field, const FoliageSettings& settings, const Frustum& frustum, DirectX::XMFLOAT3 cameraPosition, std::vector<Draw>& draws)
{
	// the sway reaches a bit beyond the boxes
	const DirectX::XMFLOAT3 sway = { std::abs(settings.windStrength) * 2.0f, 0.0f, std::abs(settings.windStrength) * 2.0f };
	const size_t firstDraw = draws.size();

	for (const FoliageCell& cell : field.cells)
	{
		// no copy is closer than its box, so this is the highest density which any of them has
		const float distance = GetDistance(cell.bounds, cameraPosition);
		const std::uint32_t count = GetDrawnCount(cell.instanceCount, GetDensity(settings, distance));

		if (count == 0)
			continue;

		BoundingBox bounds = cell.bounds;
		bounds.min = { bounds.min.x - sway.x, bounds.min.y, bounds.min.z - sway.z };
		bounds.max = { bounds.max.x + sway.x, bounds.max.y, bounds.max.z + sway.z };

		if (!frustum.HasInside(bounds))
			continue;

		if (draws.size() > firstDraw && draws.back().kind == cell.kind && draws.back().firstInstance + draws.back().instanceCount == cell.firstInstance)
			draws.back().instanceCount += count;
		else
			draws.push_back({ cell.kind, cell.firstInstance, count });
	}
}
