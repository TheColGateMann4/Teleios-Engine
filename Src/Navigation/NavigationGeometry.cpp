#include "NavigationGeometry.h"

#include "Macros/ErrorMacros.h"
#include "Physics/PhysicsShape.h"

#include <algorithm>
#include <cmath>
#include <cfloat>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;
	using DirectX::XMVECTOR;
	using DirectX::XMLoadFloat3;
	using DirectX::XMLoadFloat4;
	using DirectX::XMStoreFloat3;
	using DirectX::XMStoreFloat4;
	using DirectX::XMVectorAdd;
	using DirectX::XMVectorSubtract;
	using DirectX::XMVectorSet;
	using DirectX::XMVectorGetY;
	using DirectX::XMVector3Rotate;
	using DirectX::XMQuaternionInverse;
	using DirectX::XMQuaternionMultiply;
	using DirectX::XMQuaternionNormalize;
	using NavigationGeometry::HeightFieldCells;
	using NavigationGeometry::Part;

	// the place of a shape in the world
	struct Placement
	{
		XMVECTOR position;
		XMVECTOR rotation;

		XMFLOAT3 Apply(const XMFLOAT3& point) const
		{
			XMFLOAT3 result;
			XMStoreFloat3(&result, XMVectorAdd(XMVector3Rotate(XMLoadFloat3(&point), rotation), position));

			return result;
		}
	};

	struct Faces
	{
		std::vector<XMFLOAT3> points;
		std::vector<std::uint32_t> indices;
	};

	XMFLOAT3 Subtract(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	XMFLOAT3 Cross(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
	}

	float Dot(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	void Grow(NavigationBounds& bounds, const XMFLOAT3& point)
	{
		bounds.min = { (std::min)(bounds.min.x, point.x), (std::min)(bounds.min.y, point.y), (std::min)(bounds.min.z, point.z) };
		bounds.max = { (std::max)(bounds.max.x, point.x), (std::max)(bounds.max.y, point.y), (std::max)(bounds.max.z, point.z) };
	}

	NavigationBounds EmptyBounds()
	{
		return { { FLT_MAX, FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX, -FLT_MAX } };
	}

	bool TouchesOnGround(const NavigationBounds& a, const NavigationBounds& b)
	{
		return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.z <= b.max.z && a.max.z >= b.min.z;
	}

	// hull of points, by adding them one after another. The triangles are clockwise from outside
	Faces BuildHull(std::span<const XMFLOAT3> points)
	{
		struct Face
		{
			std::uint32_t a, b, c;
			XMFLOAT3 normal;
			float offset;
			bool isAlive = true;
		};

		float size = 0.0f;
		for (const XMFLOAT3& point : points)
			size = (std::max)({ size, std::fabs(point.x - points[0].x), std::fabs(point.y - points[0].y), std::fabs(point.z - points[0].z) });

		const float epsilon = size * 1e-5f;

		// four points which span a volume
		std::uint32_t first[4] = { 0, 0, 0, 0 };
		{
			float best = 0.0f;
			for (std::uint32_t i = 1; i < points.size(); i++)
			{
				const XMFLOAT3 edge = Subtract(points[i], points[0]);
				if (Dot(edge, edge) > best)
				{
					best = Dot(edge, edge);
					first[1] = i;
				}
			}

			best = 0.0f;
			for (std::uint32_t i = 1; i < points.size(); i++)
			{
				const XMFLOAT3 normal = Cross(Subtract(points[first[1]], points[0]), Subtract(points[i], points[0]));
				if (Dot(normal, normal) > best)
				{
					best = Dot(normal, normal);
					first[2] = i;
				}
			}

			const XMFLOAT3 normal = Cross(Subtract(points[first[1]], points[0]), Subtract(points[first[2]], points[0]));

			best = 0.0f;
			for (std::uint32_t i = 1; i < points.size(); i++)
			{
				const float distance = std::fabs(Dot(normal, Subtract(points[i], points[0])));
				if (distance > best)
				{
					best = distance;
					first[3] = i;
				}
			}

			if (first[1] == 0 || first[2] == 0 || first[3] == 0)
				return {};
		}

		XMFLOAT3 inside = { 0.0f, 0.0f, 0.0f };
		for (const std::uint32_t index : first)
			inside = { inside.x + points[index].x * 0.25f, inside.y + points[index].y * 0.25f, inside.z + points[index].z * 0.25f };

		std::vector<Face> faces;

		const auto addFace = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c)
			{
				XMFLOAT3 normal = Cross(Subtract(points[b], points[a]), Subtract(points[c], points[a]));
				if (Dot(normal, Subtract(points[a], inside)) < 0.0f)
				{
					std::swap(b, c);
					normal = { -normal.x, -normal.y, -normal.z };
				}

				const float length = std::sqrt(Dot(normal, normal));
				if (length <= 0.0f)
					return;

				normal = { normal.x / length, normal.y / length, normal.z / length };
				faces.push_back({ a, b, c, normal, Dot(normal, points[a]) });
			};

		addFace(first[0], first[1], first[2]);
		addFace(first[0], first[1], first[3]);
		addFace(first[0], first[2], first[3]);
		addFace(first[1], first[2], first[3]);

		std::vector<std::pair<std::uint32_t, std::uint32_t>> horizon;

		for (std::uint32_t i = 0; i < points.size(); i++)
		{
			horizon.clear();

			for (Face& face : faces)
			{
				if (!face.isAlive || Dot(face.normal, points[i]) - face.offset <= epsilon)
					continue;

				face.isAlive = false;

				const std::pair<std::uint32_t, std::uint32_t> edges[3] = { { face.a, face.b }, { face.b, face.c }, { face.c, face.a } };

				for (const auto& edge : edges)
				{
					// an edge between two removed faces is not part of the horizon
					const auto reversed = std::find(horizon.begin(), horizon.end(), std::make_pair(edge.second, edge.first));

					if (reversed != horizon.end())
						horizon.erase(reversed);
					else
						horizon.push_back(edge);
				}
			}

			for (const auto& edge : horizon)
				addFace(edge.first, edge.second, i);
		}

		Faces result;
		result.points.assign(points.begin(), points.end());

		for (const Face& face : faces)
			if (face.isAlive)
				result.indices.insert(result.indices.end(), { face.a, face.b, face.c });

		return result;
	}

	// rings of points of a sphere, pulled apart by 'stretch' for a capsule
	std::vector<XMFLOAT3> GetRoundPoints(float radius, float stretch)
	{
		constexpr unsigned int segments = 12;
		constexpr unsigned int rings = 4; // of one half

		std::vector<XMFLOAT3> points;
		points.push_back({ 0.0f, -radius - stretch, 0.0f });
		points.push_back({ 0.0f, radius + stretch, 0.0f });

		for (int ring = -static_cast<int>(rings) + 1; ring < static_cast<int>(rings); ring++)
			for (int side = -1; side <= 1; side += 2)
			{
				// the middle ring belongs to both halves, which are the same without a stretch
				if (ring != 0 && (ring > 0) != (side > 0))
					continue;

				if (ring == 0 && side > 0 && stretch == 0.0f)
					continue;

				const float angle = DirectX::XM_PIDIV2 * static_cast<float>(ring) / static_cast<float>(rings);

				for (unsigned int i = 0; i < segments; i++)
				{
					const float turn = DirectX::XM_2PI * static_cast<float>(i) / static_cast<float>(segments);

					points.push_back({ radius * std::cos(angle) * std::cos(turn), radius * std::sin(angle) + static_cast<float>(side) * stretch,
						radius * std::cos(angle) * std::sin(turn) });
				}
			}

		return points;
	}

	std::vector<XMFLOAT3> GetBoxPoints(const XMFLOAT3& half)
	{
		std::vector<XMFLOAT3> points;

		for (unsigned int i = 0; i < 8; i++)
			points.push_back({ (i & 1) ? half.x : -half.x, (i & 2) ? half.y : -half.y, (i & 4) ? half.z : -half.z });

		return points;
	}

	void AddTriangle(const XMFLOAT3 (&corners)[3], const Part& part, const NavigationBounds& box, float minNormalY,
		NavigationGeometry::Triangles& out)
	{
		NavigationBounds bounds = EmptyBounds();
		for (const XMFLOAT3& corner : corners)
			Grow(bounds, corner);

		if (!TouchesOnGround(bounds, box))
			return;

		const XMFLOAT3 normal = Cross(Subtract(corners[1], corners[0]), Subtract(corners[2], corners[0]));
		const float length = std::sqrt(Dot(normal, normal));
		const bool isWalkable = !part.isObstacle && length > 0.0f && normal.y >= minNormalY * length;

		out.vertices.insert(out.vertices.end(), std::begin(corners), std::end(corners));
		out.areas.push_back(isWalkable ? part.area : NavigationAreas::forbidden);
	}

	void AddFaces(const Faces& faces, const Placement& placement, bool isSolid, const Part& part, const NavigationBounds& box,
		float minNormalY, NavigationGeometry::Triangles& out)
	{
		std::vector<XMFLOAT3> points;
		points.reserve(faces.points.size());

		NavigationBounds bounds = EmptyBounds();

		for (const XMFLOAT3& point : faces.points)
		{
			points.push_back(placement.Apply(point));
			Grow(bounds, points.back());
		}

		if (!TouchesOnGround(bounds, box))
			return;

		NavigationGeometry::Solid solid;
		solid.bounds = bounds;

		for (size_t i = 0; i + 2 < faces.indices.size(); i += 3)
		{
			const XMFLOAT3 corners[3] = { points[faces.indices[i]], points[faces.indices[i + 1]], points[faces.indices[i + 2]] };

			AddTriangle(corners, part, box, minNormalY, out);

			if (!isSolid)
				continue;

			XMFLOAT3 normal = Cross(Subtract(corners[1], corners[0]), Subtract(corners[2], corners[0]));
			const float length = std::sqrt(Dot(normal, normal));

			if (length <= 0.0f)
				continue;

			normal = { normal.x / length, normal.y / length, normal.z / length };
			solid.planes.push_back({ normal.x, normal.y, normal.z, Dot(normal, corners[0]) });
		}

		if (isSolid && !solid.planes.empty())
			out.solids.push_back(std::move(solid));
	}

	// the cells which the box touches, whose number is 0 beside the field
	HeightFieldCells CopyCells(const PhysicsHeightFieldShape& shape, const Placement& placement, const NavigationBounds& box)
	{
		const std::uint32_t cells = shape.GetSamplesPerSide() - 1;
		const float cellSize = shape.GetSize() / static_cast<float>(cells);

		// the box in the space of the field
		NavigationBounds local = EmptyBounds();
		{
			const XMVECTOR inverse = XMQuaternionInverse(placement.rotation);
			const float low = shape.GetLowestHeight() + XMVectorGetY(placement.position);
			const float high = low + shape.GetHeightRange();

			for (unsigned int i = 0; i < 8; i++)
			{
				const XMVECTOR corner = XMVectorSet((i & 1) ? box.max.x : box.min.x, (i & 2) ? high : low, (i & 4) ? box.max.z : box.min.z, 0.0f);

				XMFLOAT3 point;
				XMStoreFloat3(&point, XMVector3Rotate(XMVectorSubtract(corner, placement.position), inverse));
				Grow(local, point);
			}
		}

		const auto getCell = [&](float value) { return static_cast<std::int64_t>(std::floor(value / cellSize)); };

		const std::int64_t beginX = std::clamp<std::int64_t>(getCell(local.min.x), 0, cells);
		const std::int64_t endX = std::clamp<std::int64_t>(getCell(local.max.x) + 1, 0, cells);
		const std::int64_t beginZ = std::clamp<std::int64_t>(getCell(local.min.z), 0, cells);
		const std::int64_t endZ = std::clamp<std::int64_t>(getCell(local.max.z) + 1, 0, cells);

		HeightFieldCells copy;

		if (beginX >= endX || beginZ >= endZ)
			return copy;

		copy.beginX = static_cast<std::uint32_t>(beginX);
		copy.beginZ = static_cast<std::uint32_t>(beginZ);
		copy.columns = static_cast<std::uint32_t>(endX - beginX);
		copy.rows = static_cast<std::uint32_t>(endZ - beginZ);
		copy.cellSize = cellSize;
		copy.lowestHeight = shape.GetLowestHeight();
		copy.heightRange = shape.GetHeightRange();

		copy.heights.reserve(size_t{ copy.columns + 1 } * (copy.rows + 1));

		for (std::int64_t z = beginZ; z <= endZ; z++)
		{
			const auto first = shape.GetHeights().begin() + static_cast<std::ptrdiff_t>(z * shape.GetSamplesPerSide() + beginX);

			copy.heights.insert(copy.heights.end(), first, first + static_cast<std::ptrdiff_t>(copy.columns + 1));
		}

		if (!shape.GetHoles().empty())
		{
			copy.holes.reserve(size_t{ copy.columns } * copy.rows);

			for (std::uint32_t z = 0; z < copy.rows; z++)
				for (std::uint32_t x = 0; x < copy.columns; x++)
					copy.holes.push_back(shape.IsHole(copy.beginX + x, copy.beginZ + z));
		}

		return copy;
	}

	void AddHeightField(const Part& part, const Placement& placement, const NavigationBounds& box, float minNormalY,
		NavigationGeometry::Triangles& out)
	{
		const HeightFieldCells& cells = part.cells;

		const auto getPoint = [&](std::uint32_t column, std::uint32_t row)
			{
				const float height = cells.lowestHeight + cells.heightRange
					* static_cast<float>(cells.heights[size_t{ row } * (cells.columns + 1) + column]) / 65535.0f;

				return placement.Apply({ static_cast<float>(cells.beginX + column) * cells.cellSize, height,
					static_cast<float>(cells.beginZ + row) * cells.cellSize });
			};

		for (std::uint32_t z = 0; z < cells.rows; z++)
			for (std::uint32_t x = 0; x < cells.columns; x++)
			{
				if (!cells.holes.empty() && cells.holes[size_t{ z } * cells.columns + x] != 0)
					continue;

				// split like the collider, from the low corner to the high one
				const XMFLOAT3 low = getPoint(x, z);
				const XMFLOAT3 high = getPoint(x + 1, z + 1);

				const XMFLOAT3 first[3] = { low, getPoint(x, z + 1), high };
				const XMFLOAT3 second[3] = { low, high, getPoint(x + 1, z) };

				AddTriangle(first, part, box, minNormalY, out);
				AddTriangle(second, part, box, minNormalY, out);
			}
	}

	// of the samples of the rectangle and the cells next to them, in the world
	NavigationBounds GetChangedBounds(const PhysicsHeightFieldShape& shape, const Placement& placement, const GridRect& samples)
	{
		const std::uint32_t cells = shape.GetSamplesPerSide() - 1;
		const float cellSize = shape.GetSize() / static_cast<float>(cells);

		const float lowX = static_cast<float>(samples.x > 0 ? samples.x - 1 : 0) * cellSize;
		const float lowZ = static_cast<float>(samples.z > 0 ? samples.z - 1 : 0) * cellSize;
		const float highX = static_cast<float>((std::min)(cells, samples.x + samples.width)) * cellSize;
		const float highZ = static_cast<float>((std::min)(cells, samples.z + samples.depth)) * cellSize;
		const float low = shape.GetLowestHeight();
		const float high = low + shape.GetHeightRange();

		NavigationBounds bounds = EmptyBounds();

		for (unsigned int i = 0; i < 8; i++)
			Grow(bounds, placement.Apply({ (i & 1) ? highX : lowX, (i & 2) ? high : low, (i & 4) ? highZ : lowZ }));

		return bounds;
	}

	Placement GetPlacement(const PhysicsPose& pose)
	{
		return { XMLoadFloat3(&pose.position), XMQuaternionNormalize(XMLoadFloat4(&pose.rotation)) };
	}

	// hull or triangles of a shape in its own space, empty for compounds and height fields
	Faces GetFaces(const PhysicsShape& shape)
	{
		switch (shape.GetType())
		{
			case PhysicsShapeType::Box:
				return BuildHull(GetBoxPoints(static_cast<const PhysicsBoxShape&>(shape).GetHalfExtents()));

			case PhysicsShapeType::Sphere:
				return BuildHull(GetRoundPoints(static_cast<const PhysicsSphereShape&>(shape).GetRadius(), 0.0f));

			case PhysicsShapeType::Capsule:
			{
				const auto& capsule = static_cast<const PhysicsCapsuleShape&>(shape);

				return BuildHull(GetRoundPoints(capsule.GetRadius(), (std::max)(0.0f, capsule.GetHeight() * 0.5f - capsule.GetRadius())));
			}

			case PhysicsShapeType::Pyramid:
			{
				const XMFLOAT3 half = static_cast<const PhysicsPyramidShape&>(shape).GetHalfExtents();

				const XMFLOAT3 points[] = { { -half.x, -half.y, -half.z }, { half.x, -half.y, -half.z }, { half.x, -half.y, half.z },
					{ -half.x, -half.y, half.z }, { 0.0f, half.y, 0.0f } };

				return BuildHull(points);
			}

			case PhysicsShapeType::Convex:
				return BuildHull(static_cast<const PhysicsConvexShape&>(shape).GetPoints());

			case PhysicsShapeType::Mesh:
			case PhysicsShapeType::HeightField:
			case PhysicsShapeType::Compound:
			default:
				return {};
		}
	}

	// calls function(pointer to the shape, placement) for the shape, or for each part of a compound
	template<class Function>
	void ForEachPart(const NavigationSource& source, const Function& function)
	{
		const Placement placement = GetPlacement(source.pose);

		if (source.shape->GetType() != PhysicsShapeType::Compound)
		{
			function(source.shape, placement);
			return;
		}

		for (const PhysicsCompoundPart& part : static_cast<const PhysicsCompoundShape&>(*source.shape).GetParts())
		{
			const Placement partPlacement{
				XMVectorAdd(XMVector3Rotate(XMLoadFloat3(&part.position), placement.rotation), placement.position),
				XMQuaternionMultiply(XMQuaternionNormalize(XMLoadFloat4(&part.rotation)), placement.rotation) };

			function(part.shape, partPlacement);
		}
	}
}

NavigationBounds NavigationGeometry::GetBounds(const NavigationSource& source)
{
	NavigationBounds bounds = EmptyBounds();

	ForEachPart(source, [&](const std::shared_ptr<const PhysicsShape>& pShape, const Placement& placement)
		{
			const PhysicsShape& shape = *pShape;

			const auto addBox = [&](const XMFLOAT3& low, const XMFLOAT3& high)
				{
					for (unsigned int i = 0; i < 8; i++)
						Grow(bounds, placement.Apply({ (i & 1) ? high.x : low.x, (i & 2) ? high.y : low.y, (i & 4) ? high.z : low.z }));
				};

			const auto addHalf = [&](const XMFLOAT3& half) { addBox({ -half.x, -half.y, -half.z }, half); };

			const auto addPoints = [&](const std::vector<XMFLOAT3>& points)
				{
					for (const XMFLOAT3& point : points)
						Grow(bounds, placement.Apply(point));
				};

			switch (shape.GetType())
			{
				case PhysicsShapeType::Box:
					addHalf(static_cast<const PhysicsBoxShape&>(shape).GetHalfExtents());
					break;

				case PhysicsShapeType::Sphere:
				{
					const float radius = static_cast<const PhysicsSphereShape&>(shape).GetRadius();
					addHalf({ radius, radius, radius });
					break;
				}

				case PhysicsShapeType::Capsule:
				{
					const auto& capsule = static_cast<const PhysicsCapsuleShape&>(shape);
					addHalf({ capsule.GetRadius(), (std::max)(capsule.GetRadius(), capsule.GetHeight() * 0.5f), capsule.GetRadius() });
					break;
				}

				case PhysicsShapeType::Pyramid:
					addHalf(static_cast<const PhysicsPyramidShape&>(shape).GetHalfExtents());
					break;

				case PhysicsShapeType::Convex:
					addPoints(static_cast<const PhysicsConvexShape&>(shape).GetPoints());
					break;

				case PhysicsShapeType::Mesh:
					addPoints(static_cast<const PhysicsMeshShape&>(shape).GetVertices());
					break;

				case PhysicsShapeType::HeightField:
				{
					const auto& field = static_cast<const PhysicsHeightFieldShape&>(shape);
					addBox({ 0.0f, field.GetLowestHeight(), 0.0f },
						{ field.GetSize(), field.GetLowestHeight() + field.GetHeightRange(), field.GetSize() });
					break;
				}

				case PhysicsShapeType::Compound:
				default:
					THROW_INTERNAL_ERROR_IF("A shape can't be part of a navigation mesh", true);
			}
		});

	return bounds;
}

void NavigationGeometry::Collect(const NavigationSource& source, const NavigationBounds& box, std::vector<Part>& out)
{
	ForEachPart(source, [&](const std::shared_ptr<const PhysicsShape>& shape, const Placement& placement)
		{
			Part part;
			XMStoreFloat3(&part.position, placement.position);
			XMStoreFloat4(&part.rotation, placement.rotation);
			part.area = source.area;
			part.isObstacle = source.isObstacle;

			if (shape->GetType() != PhysicsShapeType::HeightField)
				part.shape = shape;
			else
			{
				part.cells = CopyCells(static_cast<const PhysicsHeightFieldShape&>(*shape), placement, box);

				if (part.cells.heights.empty())
					return;
			}

			out.push_back(std::move(part));
		});
}

void NavigationGeometry::Add(const Part& part, const NavigationBounds& box, float minNormalY, Triangles& out)
{
	const Placement placement{ XMLoadFloat3(&part.position), XMLoadFloat4(&part.rotation) };

	if (part.shape == nullptr)
	{
		AddHeightField(part, placement, box, minNormalY, out);
	}
	else if (part.shape->GetType() == PhysicsShapeType::Mesh)
	{
		const auto& mesh = static_cast<const PhysicsMeshShape&>(*part.shape);
		const std::vector<std::uint32_t>& indices = mesh.GetIndices();

		for (size_t i = 0; i + 2 < indices.size(); i += 3)
		{
			const XMFLOAT3 corners[3] = { placement.Apply(mesh.GetVertices()[indices[i]]), placement.Apply(mesh.GetVertices()[indices[i + 1]]),
				placement.Apply(mesh.GetVertices()[indices[i + 2]]) };

			AddTriangle(corners, part, box, minNormalY, out);
		}
	}
	else
		AddFaces(GetFaces(*part.shape), placement, true, part, box, minNormalY, out);
}

void NavigationGeometry::GetChanges(const NavigationSource& source, std::vector<std::uint64_t>& revisions, std::vector<NavigationBounds>& changed)
{
	const PhysicsShapeType type = source.shape->GetType();

	// nothing else changes
	if (type != PhysicsShapeType::HeightField && type != PhysicsShapeType::Compound)
		return;

	size_t index = 0;

	ForEachPart(source, [&](const std::shared_ptr<const PhysicsShape>& shape, const Placement& placement)
		{
			if (shape->GetType() != PhysicsShapeType::HeightField)
				return;

			const auto& field = static_cast<const PhysicsHeightFieldShape&>(*shape);

			if (index == revisions.size())
				revisions.push_back(field.GetRevision());
			else if (revisions[index] != field.GetRevision())
			{
				changed.push_back(GetChangedBounds(field, placement, field.GetChangedSince(revisions[index])));
				revisions[index] = field.GetRevision();
			}

			index++;
		});
}

bool NavigationGeometry::Compare(const NavigationSource& before, const NavigationSource& after, std::vector<NavigationBounds>& changed)
{
	if (before.shape->GetType() != PhysicsShapeType::HeightField || after.shape->GetType() != PhysicsShapeType::HeightField)
		return false;

	const auto& first = static_cast<const PhysicsHeightFieldShape&>(*before.shape);
	const auto& second = static_cast<const PhysicsHeightFieldShape&>(*after.shape);

	if (first.GetSamplesPerSide() != second.GetSamplesPerSide() || first.GetSize() != second.GetSize()
		|| first.GetLowestHeight() != second.GetLowestHeight() || first.GetHeightRange() != second.GetHeightRange())
		return false;

	const std::uint32_t samples = first.GetSamplesPerSide();
	GridRect differs;

	for (std::uint32_t z = 0; z < samples; z++)
	{
		const std::uint16_t* a = first.GetHeights().data() + size_t{ z } * samples;
		const std::uint16_t* b = second.GetHeights().data() + size_t{ z } * samples;

		if (std::equal(a, a + samples, b))
			continue;

		std::uint32_t begin = 0;
		std::uint32_t end = samples;

		while (a[begin] == b[begin])
			begin++;

		while (a[end - 1] == b[end - 1])
			end--;

		differs.Include({ begin, z, end - begin, 1 });
	}

	// a shape without holes may have no array of them
	if (first.GetHoles() != second.GetHoles())
		for (std::uint32_t z = 0; z < samples - 1; z++)
			for (std::uint32_t x = 0; x < samples - 1; x++)
				if (first.IsHole(x, z) != second.IsHole(x, z))
					differs.Include({ x, z, 1, 1 });

	if (!differs.IsEmpty())
		changed.push_back(GetChangedBounds(second, GetPlacement(after.pose), differs));

	return true;
}
