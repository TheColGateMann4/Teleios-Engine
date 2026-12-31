#include "Water.h"

#include <algorithm>
#include <cmath>

namespace
{
	// of the point of the rectangle which is closest to the camera
	float GetDistanceSquared(const Water::Surface& surface, DirectX::XMFLOAT3 point)
	{
		const float x = point.x - surface.center.x;
		const float z = point.z - surface.center.z;

		const float alongX = x * surface.axisX.x + z * surface.axisX.y;
		const float alongZ = z * surface.axisX.x - x * surface.axisX.y;

		const float outsideX = alongX - std::clamp(alongX, -surface.halfSize.x, surface.halfSize.x);
		const float outsideZ = alongZ - std::clamp(alongZ, -surface.halfSize.y, surface.halfSize.y);
		const float height = point.y - surface.center.y;

		return outsideX * outsideX + outsideZ * outsideZ + height * height;
	}
}

bool Water::MakeSurface(DirectX::XMMATRIX world, DirectX::XMFLOAT2 size, size_t index, Surface& surface)
{
	if (!(size.x > 0.0f && size.y > 0.0f))
		return false;

	DirectX::XMFLOAT3 side;
	DirectX::XMStoreFloat3(&side, world.r[0]);
	DirectX::XMStoreFloat3(&surface.center, world.r[3]);

	const float length = std::sqrt(side.x * side.x + side.z * side.z);

	// a surface which was turned upright keeps the axes of the world
	surface.axisX = length > 0.0001f ? DirectX::XMFLOAT2{ side.x / length, side.z / length } : DirectX::XMFLOAT2{ 1.0f, 0.0f };
	surface.halfSize = { size.x * 0.5f, size.y * 0.5f };
	surface.index = index;

	return true;
}

BoundingBox Water::GetBounds(const Surface& surface)
{
	const float x = std::abs(surface.axisX.x) * surface.halfSize.x + std::abs(surface.axisX.y) * surface.halfSize.y;
	const float z = std::abs(surface.axisX.y) * surface.halfSize.x + std::abs(surface.axisX.x) * surface.halfSize.y;

	// the waves only turn the normal, so the surface stays flat
	return BoundingBox({ surface.center.x - x, surface.center.y - 0.01f, surface.center.z - z }, { surface.center.x + x, surface.center.y + 0.01f, surface.center.z + z });
}

void Water::Select(std::vector<Surface>& surfaces, const Frustum& frustum, DirectX::XMFLOAT3 cameraPosition)
{
	std::erase_if(surfaces, [&](const Surface& surface) { return !frustum.HasInside(GetBounds(surface)); });

	std::ranges::stable_sort(surfaces, std::ranges::greater{}, [&](const Surface& surface) { return GetDistanceSquared(surface, cameraPosition); });
}
