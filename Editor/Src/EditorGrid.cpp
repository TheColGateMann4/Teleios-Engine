#include "EditorGrid.h"

#include "Scene/DebugDraw.h"

#include <algorithm>
#include <cmath>

namespace
{
	// lines of one color, since DebugDraw takes one for many lines
	constexpr int fadeLevels = 12;

	enum class Line
	{
		Minor,
		Major,
		AxisX,
		AxisZ,
		Count
	};

	// dark, which is seen on the ground of the sky and on light floors
	constexpr DebugColor colors[static_cast<int>(Line::Count)] = { { 0.08f, 0.08f, 0.08f, 0.35f }, { 0.04f, 0.04f, 0.04f, 0.65f },
		{ 0.95f, 0.25f, 0.2f, 0.9f }, { 0.25f, 0.5f, 1.0f, 0.9f } };

	constexpr float liftPerDistance = 0.001f; // about a pixel of an ordinary view
	constexpr float smallestLift = 0.002f;
}

float EditorGrid::GetCellSize(float cameraHeight)
{
	const float height = std::fabs(cameraHeight);

	if (height < 25.0f)
		return 1.0f;

	return height < 250.0f ? 10.0f : 100.0f;
}

void EditorGrid::Draw(DebugDraw& debugDraw, DirectX::XMFLOAT3 camera)
{
	const float cell = GetCellSize(camera.y);
	const float radius = cell * cellsAround;
	const float side = camera.y >= 0.0f ? 1.0f : -1.0f;

	std::vector<DebugSegment> segments[static_cast<int>(Line::Count)][fadeLevels];

	const auto getPoint = [&](float x, float z)
		{
			const float dx = x - camera.x;
			const float dz = z - camera.z;
			const float distance = std::sqrt(dx * dx + camera.y * camera.y + dz * dz);

			return DirectX::XMFLOAT3{ x, side * (std::max)(distance * liftPerDistance, smallestLift), z };
		};

	const auto add = [&](Line kind, float x0, float z0, float x1, float z1)
		{
			const float distance = std::hypot((x0 + x1) * 0.5f - camera.x, (z0 + z1) * 0.5f - camera.z);

			// whole up to a part of the radius, then fading to nothing at it
			const float strength = std::clamp((1.0f - distance / radius) / 0.6f, 0.0f, 1.0f);
			const int level = static_cast<int>(std::ceil(strength * fadeLevels)) - 1;

			if (level >= 0)
				segments[static_cast<int>(kind)][level].push_back({ getPoint(x0, z0), getPoint(x1, z1) });
		};

	// in whole cells, so that the lines stay where they are while the camera moves
	const long long centerX = std::llround(camera.x / cell);
	const long long centerZ = std::llround(camera.z / cell);

	for (long long i = -cellsAround; i <= cellsAround; i++)
		for (long long j = -cellsAround; j < cellsAround; j++)
		{
			// along Z at a fixed x
			{
				const long long index = centerX + i;
				const Line kind = index == 0 ? Line::AxisZ : index % majorEvery == 0 ? Line::Major : Line::Minor;
				const float x = static_cast<float>(index) * cell;

				add(kind, x, static_cast<float>(centerZ + j) * cell, x, static_cast<float>(centerZ + j + 1) * cell);
			}

			// along X at a fixed z
			{
				const long long index = centerZ + i;
				const Line kind = index == 0 ? Line::AxisX : index % majorEvery == 0 ? Line::Major : Line::Minor;
				const float z = static_cast<float>(index) * cell;

				add(kind, static_cast<float>(centerX + j) * cell, z, static_cast<float>(centerX + j + 1) * cell, z);
			}
		}

	// the axes last, so that they lie over what crosses them
	for (int kind = 0; kind < static_cast<int>(Line::Count); kind++)
		for (int level = 0; level < fadeLevels; level++)
		{
			if (segments[kind][level].empty())
				continue;

			DebugColor color = colors[kind];
			color.a *= static_cast<float>(level + 1) / fadeLevels;

			debugDraw.Lines(segments[kind][level], { .color = color });
		}
}
