#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"

// images painted onto the surfaces of the G-buffer inside of a box, such as dirt, marks and posters. No GPU, so it is covered by tests

// an image made in code. Colors are sRGB as in image files, the alpha of an albedo image is its coverage
struct DecalImage
{
	unsigned int width = 0;
	unsigned int height = 0;
	std::vector<std::uint32_t> pixels; // RGBA8 row by row, R in the lowest byte
};

// what a decal paints, shared by any number of decals. Images are uploaded once and then kept, so change none of them
struct DecalMaterial
{
	std::shared_ptr<const DecalImage> albedo; // null with an empty path is white
	std::shared_ptr<const DecalImage> normal; // tangent space, green points down the image
	std::string albedoPath; // file from the root, used without an image
	std::string normalPath;
	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f }; // multiplies the albedo, linear
	std::optional<float> roughness; // of the surface under it, kept without a value
};

namespace Decals
{
	struct Candidate
	{
		DirectX::XMFLOAT4X4 world = {}; // of the box of size 1 around the origin. It projects along +Z
		BoundingBox bounds;
		int sortOrder = 0; // higher ones are painted over lower ones
		std::uint64_t id = 0; // of the entity, later ones are painted over earlier ones of one order
		size_t index = 0; // for the caller
	};

	// false for boxes without volume, which nothing can be inside of
	bool MakeCandidate(DirectX::XMMATRIX world, int sortOrder, std::uint64_t id, size_t index, Candidate& candidate);

	// drops those outside of the frustum and sorts the rest in painting order. Beyond the capacity the lowest ones are dropped
	void Select(std::vector<Candidate>& candidates, const Frustum& frustum, size_t capacity);

	// 1 for surfaces which face the projection up to the start angle, 0 from the end angle on. 'facing' is the cosine
	// between the surface normal and the direction against the projection. Angles in radians, has to match PS_Decal.hlsl
	float GetAngleFade(float facing, float startAngle, float endAngle);

	// the image and all smaller levels down to one pixel, each half the size. Colors are weighted by their alpha
	std::vector<DecalImage> CreateMipChain(const DecalImage& image);
}
