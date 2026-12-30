#pragma once
#include "Graphics/Core/OcclusionPrimitives.h" // BoundingBox, plain math

#include <array>
#include <cstdint>
#include <vector>

// joint used by a skin. Its skinning matrix is inverseBind * model matrix of the joint (row vectors)
struct SkinPaletteEntry
{
	std::uint32_t joint = 0;
	DirectX::XMFLOAT4X4 inverseBind = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
};

struct VertexInfluences
{
	std::array<std::uint16_t, 4> indices = {}; // into the palette
	std::array<float, 4> weights = {}; // sum to 1
};

// skin of all meshes of one node, which share the palette
struct SkinData
{
	std::vector<SkinPaletteEntry> palette;
	std::vector<BoundingBox> jointBounds; // in joint space, one for each palette entry
	std::vector<std::vector<VertexInfluences>> meshes; // for each mesh, mNumVertices entries
};
