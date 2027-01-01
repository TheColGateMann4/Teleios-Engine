#include "WorldGrass.h"
#include "WorldMap.h"

#include "Scene/Scene.h"
#include "Scene/Components/FoliageComponent.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace
{
	constexpr int jobsAtOnce = 3;
	constexpr float removeReach = 96.0f;

	// from a point to a square, on x and z
	float GetDistance(int x, int z, DirectX::XMFLOAT3 point)
	{
		const float minX = static_cast<float>(x) * WorldGrass::squareSize;
		const float minZ = static_cast<float>(z) * WorldGrass::squareSize;

		return std::hypot((std::max)({ minX - point.x, 0.0f, point.x - minX - WorldGrass::squareSize }),
			(std::max)({ minZ - point.z, 0.0f, point.z - minZ - WorldGrass::squareSize }));
	}
}

void WorldGrass::Update(Scene& scene, JobSystem& jobs, DirectX::XMFLOAT3 camera, const std::function<bool(float x, float z)>& canScatter)
{
	// from high above the grass is not drawn anyway
	const bool isNearGround = camera.y - WorldMap::GetHeight(camera.x, camera.z) < reach;

	std::erase_if(m_squares, [&](const auto& entry)
		{
			if (GetDistance(entry.first.first, entry.first.second, camera) <= removeReach && isNearGround)
				return false;

			if (!entry.second.entity.IsNull() && scene.IsAlive(entry.second.entity))
				scene.DestroyEntity(entry.second.entity);

			return true;
		});

	int running = 0;
	bool isApplied = false;

	for (auto& [place, square] : m_squares)
	{
		if (square.isDone)
			continue;

		if (!square.job.IsDone())
		{
			running++;
			continue;
		}

		// one field a frame, since its buffer is made on the main thread
		if (isApplied)
			continue;

		const auto& [field, milliseconds] = square.job.Get();

		m_scatterSum += milliseconds;
		m_scatterCount++;

		if (field)
		{
			square.entity = scene.CreateEntity("Grass " + std::to_string(place.first) + " " + std::to_string(place.second));

			FoliageComponent& foliage = scene.GetRegistry().Add<FoliageComponent>(square.entity);
			foliage.settings.fullDensityDistance = 24.0f;
			foliage.settings.endDistance = reach;
			foliage.field = field;

			square.copies = field->instances.size();
			isApplied = true;
		}

		square.job = {};
		square.isDone = true;
	}

	if (!isNearGround)
		return;

	const int first = static_cast<int>(std::floor((camera.x - reach) / squareSize));
	const int last = static_cast<int>(std::floor((camera.x + reach) / squareSize));
	const int firstZ = static_cast<int>(std::floor((camera.z - reach) / squareSize));
	const int lastZ = static_cast<int>(std::floor((camera.z + reach) / squareSize));

	// nearest first
	std::vector<std::pair<float, std::pair<int, int>>> wanted;

	for (int x = first; x <= last; x++)
		for (int z = firstZ; z <= lastZ; z++)
			if (const float distance = GetDistance(x, z, camera); distance <= reach && !m_squares.contains({ x, z })
				&& canScatter((static_cast<float>(x) + 0.5f) * squareSize, (static_cast<float>(z) + 0.5f) * squareSize))
				wanted.push_back({ distance, { x, z } });

	std::ranges::sort(wanted);

	for (const auto& [distance, place] : wanted)
	{
		if (running >= jobsAtOnce)
			break;

		if (!m_ground)
			m_ground = std::make_shared<const TerrainFoliage::Ground>(scene);

		m_squares[place].job = jobs.Run([ground = m_ground, place]()
			{
				const auto start = std::chrono::steady_clock::now();

				TerrainFoliage::Rules rules;
				rules.layers = { "Grass" };

				FoliageScatterSettings settings;
				settings.density = 2.5f;
				settings.minNormalY = 0.85f;

				FoliageKind grass;
				grass.vertices = Foliage::CreateGrassTuft(4, 0.35f, 0.035f, 0.09f);

				FoliageField field = TerrainFoliage::ScatterSquare(*ground, rules, settings, squareSize, { place.first, place.second }, { grass });

				std::shared_ptr<const FoliageField> result;

				if (!field.instances.empty())
					result = std::make_shared<const FoliageField>(std::move(field));

				return std::make_pair(std::move(result), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
			});

		running++;
	}
}

void WorldGrass::ForgetGround()
{
	m_ground.reset();
}

void WorldGrass::Clear(Scene& scene)
{
	for (const auto& [place, square] : m_squares)
		if (!square.entity.IsNull() && scene.IsAlive(square.entity))
			scene.DestroyEntity(square.entity);

	m_squares.clear();
}

size_t WorldGrass::GetFieldCount() const
{
	size_t count = 0;

	for (const auto& [place, square] : m_squares)
		count += !square.entity.IsNull();

	return count;
}

size_t WorldGrass::GetCopyCount() const
{
	size_t count = 0;

	for (const auto& [place, square] : m_squares)
		count += square.copies;

	return count;
}

double WorldGrass::GetScatterMilliseconds() const
{
	return m_scatterCount == 0 ? 0.0 : m_scatterSum / m_scatterCount;
}
