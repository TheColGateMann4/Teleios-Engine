#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Terrain/TerrainFoliage.h"
#include "System/JobSystem.h"

#include <map>
#include <memory>

// grass around the camera: one field for each square of a grid, scattered in a job when the square comes near and
// removed when it is far. Its cost follows from the reach and not from the loaded area, and it is not saved with the regions
class WorldGrass
{
public:
	static constexpr float squareSize = 32.0f;
	static constexpr float reach = 64.0f;

public:
	// once a frame. Squares are only made where canScatter says that the ground is there
	void Update(Scene& scene, JobSystem& jobs, DirectX::XMFLOAT3 camera, const std::function<bool(float x, float z)>& canScatter);

	// after tiles were added or removed
	void ForgetGround();

	// removes all fields
	void Clear(Scene& scene);

public:
	size_t GetFieldCount() const;
	size_t GetCopyCount() const;
	double GetScatterMilliseconds() const; // in jobs, of one square on average

private:
	struct Square
	{
		Job<std::pair<std::shared_ptr<const FoliageField>, double>> job;
		Entity entity;
		size_t copies = 0;
		bool isDone = false;
	};

private:
	std::map<std::pair<int, int>, Square> m_squares;
	std::shared_ptr<const TerrainFoliage::Ground> m_ground;
	double m_scatterSum = 0.0;
	unsigned int m_scatterCount = 0;
};
