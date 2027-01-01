#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsTypes.h"

#include <DirectXMath.h>

#include <array>
#include <cstdint>
#include <memory>

// kinds of ground of a navigation mesh. A game may use the ids up to count - 1 for its own
namespace NavigationAreas
{
	constexpr std::uint8_t forbidden = 0; // nothing walks there
	constexpr std::uint8_t ground = 1;
	constexpr std::uint8_t road = 2;
	constexpr std::uint8_t water = 3;

	constexpr std::uint32_t count = 16;
}

// how a mesh is built. One mesh fits agents of one size, for other sizes there are other meshes
struct NavigationSettings
{
	float agentRadius = 0.4f;
	float agentHeight = 1.8f;
	float stepHeight = 0.4f; // highest ledge which can be climbed
	float maxSlope = 45.0f; // degrees

	float cellSize = 0.25f; // of the voxels along X and Z, doors need to be about 2 * agentRadius + 2 * cellSize wide
	float cellHeight = 0.2f;
	float tileSize = 48.0f; // a whole number of cells
	float minRegionArea = 2.0f; // square metres, smaller islands are left out
	float maxEdgeError = 1.3f; // of the outlines, in cells

	// how closely the height of the ground is followed inside of polygons. Finer costs much time on open terrain
	float heightSampleDistance = 3.0f;
	float maxHeightError = 0.3f;

	// tiles which can exist at once, rounded up to a power of two. Each takes maxTiles bits of the polygon references,
	// with 4096 a tile may have 1024 polygons, with 16384 only 256
	std::uint32_t maxTiles = 4096;

	std::uint32_t layerMask = 0xFFFFFFFF; // of physics layers whose bodies are walked on or block

	// throws with the reason for values which can't be used
	void Validate() const;

	// of everything which changes what a tile holds
	std::uint64_t GetChecksum() const;
};

// costs of the kinds of ground and which of them are not entered. Costs are at least 1
struct NavigationFilter
{
	std::array<float, NavigationAreas::count> costs = { { 1.0f, 1.5f, 1.0f, 6.0f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f } };
	std::uint16_t excluded = 0; // bit n keeps out of area n
};

// something which tiles are built from: the shape of a body and where it is
struct NavigationSource
{
	std::shared_ptr<const class PhysicsShape> shape;
	PhysicsPose pose;
	std::uint8_t area = NavigationAreas::ground; // of its surface
	bool isObstacle = false; // only blocks, such as a door: nothing walks on it
};

// a box which gives the ground inside of it another area, forbidden ones are made wider by the radius of the agent
struct NavigationVolume
{
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f }; // only the turn around Y counts
	DirectX::XMFLOAT3 halfExtents = { 1.0f, 1.0f, 1.0f };
	std::uint8_t area = NavigationAreas::forbidden;

	bool operator==(const NavigationVolume& other) const;
};

// an axis aligned box of the world
struct NavigationBounds
{
	DirectX::XMFLOAT3 min = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 max = { 0.0f, 0.0f, 0.0f };
};
