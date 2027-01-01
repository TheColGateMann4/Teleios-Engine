#pragma once
#include "Navigation/NavigationTypes.h"

#include <memory>
#include <vector>

// turns the shapes of sources into triangles, without the library which builds the mesh
namespace NavigationGeometry
{
	// a closed convex part, which is solid: what is inside can't be walked in
	struct Solid
	{
		std::vector<DirectX::XMFLOAT4> planes; // xyz points outwards, a point inside has dot(p, xyz) <= w
		NavigationBounds bounds;
	};

	struct Triangles
	{
		std::vector<DirectX::XMFLOAT3> vertices; // three for each triangle, front faces are clockwise from outside
		std::vector<std::uint8_t> areas; // one for each triangle, forbidden where it is too steep
		std::vector<Solid> solids;
	};

	// the cells of a height field which a box touches, as they were when they were copied
	struct HeightFieldCells
	{
		std::uint32_t beginX = 0;
		std::uint32_t beginZ = 0;
		std::uint32_t columns = 0;
		std::uint32_t rows = 0;
		float cellSize = 0.0f;
		float lowestHeight = 0.0f;
		float heightRange = 0.0f;
		std::vector<std::uint16_t> heights; // of the samples around the cells, row after row
		std::vector<std::uint8_t> holes; // one for each cell, empty without holes
	};

	// a shape of a source, or a part of its compound, which another thread can read. Terrain changes its height fields
	// while the game runs, so of those only the cells are here
	struct Part
	{
		std::shared_ptr<const PhysicsShape> shape; // nullptr for a height field
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		std::uint8_t area = NavigationAreas::ground;
		bool isObstacle = false;
		HeightFieldCells cells;
	};

	// of the shape at its pose
	NavigationBounds GetBounds(const NavigationSource& source);

	// appends the parts of the source, with what the box needs of its height fields. Main thread only
	void Collect(const NavigationSource& source, const NavigationBounds& box, std::vector<Part>& out);

	// adds what of the part touches the box on x and z. minNormalY is the cosine of the steepest slope which is walked on
	void Add(const Part& part, const NavigationBounds& box, float minNormalY, Triangles& out);

	// appends the boxes in the world of what changed in the height fields of the source since 'revisions', which are
	// brought up to date. Empty revisions only take the current ones
	void GetChanges(const NavigationSource& source, std::vector<std::uint64_t>& revisions, std::vector<NavigationBounds>& changed);

	// for a height field which was replaced by another one of the same size, samples and heights at the same pose:
	// appends the box where they differ. False for other shapes, which can't be compared
	bool Compare(const NavigationSource& before, const NavigationSource& after, std::vector<NavigationBounds>& changed);
}
