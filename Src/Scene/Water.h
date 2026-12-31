#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"

// which water surfaces are drawn and in which order. No GPU, so it is covered by tests
namespace Water
{
	struct Surface
	{
		DirectX::XMFLOAT3 center = {};
		DirectX::XMFLOAT2 axisX = { 1.0f, 0.0f }; // world X and Z of the side along the size's x
		DirectX::XMFLOAT2 halfSize = {};
		size_t index = 0; // for the caller
	};

	// false without an area
	bool MakeSurface(DirectX::XMMATRIX world, DirectX::XMFLOAT2 size, size_t index, Surface& surface);

	BoundingBox GetBounds(const Surface& surface);

	// drops those outside of the frustum and sorts the rest from far to near
	void Select(std::vector<Surface>& surfaces, const Frustum& frustum, DirectX::XMFLOAT3 cameraPosition);
}
