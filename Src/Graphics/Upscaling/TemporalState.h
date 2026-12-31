#pragma once
#include "Includes/DirectXIncludes.h"

// what differs from frame to frame while the scene is upscaled. Held by Graphics
struct TemporalState
{
	DirectX::XMFLOAT2 jitter = {}; // of the active camera in render pixels, x right, y down. 0 without upscaling
	float mipBias = 0.0f; // of the textures of the active camera
	bool resetHistory = false; // the frames before don't belong to this one, set and cleared by the scene
	bool resetRequested = false; // for the scene, which clears it
};

// what a jitter adds to _31 and _32 of a projection (row vectors, w = z)
inline DirectX::XMFLOAT2 GetJitterOffset(DirectX::XMFLOAT2 jitter, unsigned int renderWidth, unsigned int renderHeight)
{
	return { 2.0f * jitter.x / static_cast<float>(renderWidth), -2.0f * jitter.y / static_cast<float>(renderHeight) };
}

inline DirectX::XMMATRIX OffsetProjection(DirectX::XMMATRIX projection, DirectX::XMFLOAT2 offset)
{
	projection.r[2] = DirectX::XMVectorAdd(projection.r[2], DirectX::XMVectorSet(offset.x, offset.y, 0.0f, 0.0f));

	return projection;
}
