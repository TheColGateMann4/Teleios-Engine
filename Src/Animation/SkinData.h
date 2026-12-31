#pragma once
#include "Graphics/Core/OcclusionPrimitives.h" // BoundingBox, plain math

#include <algorithm>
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

// the skin at another import scale, which applies to the translations of the bind matrices and to the bounds
inline SkinData ScaleSkin(SkinData skin, float scale)
{
	for (SkinPaletteEntry& entry : skin.palette)
		for (int i = 0; i < 3; i++)
			entry.inverseBind.m[3][i] *= scale;

	for (BoundingBox& box : skin.jointBounds)
	{
		// an empty box stays empty
		if (box.min.x > box.max.x)
			continue;

		const DirectX::XMFLOAT3 a = { box.min.x * scale, box.min.y * scale, box.min.z * scale };
		const DirectX::XMFLOAT3 b = { box.max.x * scale, box.max.y * scale, box.max.z * scale };

		box.min = { (std::min)(a.x, b.x), (std::min)(a.y, b.y), (std::min)(a.z, b.z) };
		box.max = { (std::max)(a.x, b.x), (std::max)(a.y, b.y), (std::max)(a.z, b.z) };
	}

	return skin;
}
