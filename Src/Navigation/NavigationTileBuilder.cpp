#include "NavigationTileBuilder.h"

#include <recastnavigation/DetourAlloc.h>
#include <recastnavigation/DetourNavMesh.h>
#include <recastnavigation/DetourNavMeshBuilder.h>
#include <recastnavigation/Recast.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <memory>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	template<class T, void (*Free)(T*)>
	struct Deleter
	{
		void operator()(T* object) const
		{
			Free(object);
		}
	};

	using HeightfieldPointer = std::unique_ptr<rcHeightfield, Deleter<rcHeightfield, rcFreeHeightField>>;
	using CompactPointer = std::unique_ptr<rcCompactHeightfield, Deleter<rcCompactHeightfield, rcFreeCompactHeightfield>>;
	using ContourPointer = std::unique_ptr<rcContourSet, Deleter<rcContourSet, rcFreeContourSet>>;
	using PolyPointer = std::unique_ptr<rcPolyMesh, Deleter<rcPolyMesh, rcFreePolyMesh>>;
	using DetailPointer = std::unique_ptr<rcPolyMeshDetail, Deleter<rcPolyMeshDetail, rcFreePolyMeshDetail>>;

	// the columns of the field which a convex part covers are filled, so that nothing walks inside of it
	bool FillSolid(rcContext& context, rcHeightfield& field, const NavigationGeometry::Solid& solid, int walkableClimb)
	{
		const float cellSize = field.cs;

		const int beginX = (std::max)(0, static_cast<int>(std::floor((solid.bounds.min.x - field.bmin[0]) / cellSize)));
		const int endX = (std::min)(field.width, static_cast<int>(std::floor((solid.bounds.max.x - field.bmin[0]) / cellSize)) + 1);
		const int beginZ = (std::max)(0, static_cast<int>(std::floor((solid.bounds.min.z - field.bmin[2]) / cellSize)));
		const int endZ = (std::min)(field.height, static_cast<int>(std::floor((solid.bounds.max.z - field.bmin[2]) / cellSize)) + 1);

		for (int z = beginZ; z < endZ; z++)
			for (int x = beginX; x < endX; x++)
			{
				const float centerX = field.bmin[0] + (static_cast<float>(x) + 0.5f) * cellSize;
				const float centerZ = field.bmin[2] + (static_cast<float>(z) + 0.5f) * cellSize;

				float low = solid.bounds.min.y;
				float high = solid.bounds.max.y;
				bool isOutside = false;

				for (const XMFLOAT4& plane : solid.planes)
				{
					const float rest = plane.w - plane.x * centerX - plane.z * centerZ;

					if (plane.y > 1e-5f)
						high = (std::min)(high, rest / plane.y);
					else if (plane.y < -1e-5f)
						low = (std::max)(low, rest / plane.y);
					else if (rest < 0.0f)
					{
						isOutside = true;
						break;
					}
				}

				if (isOutside || high <= low)
					continue;

				const int spanMin = std::clamp(static_cast<int>(std::floor((low - field.bmin[1]) / field.ch)), 0, RC_SPAN_MAX_HEIGHT - 1);
				const int spanMax = std::clamp(static_cast<int>(std::ceil((high - field.bmin[1]) / field.ch)), spanMin + 1, RC_SPAN_MAX_HEIGHT);

				// no area of its own: its top keeps the one of the triangles there
				if (!rcAddSpan(&context, field, x, z, static_cast<unsigned short>(spanMin), static_cast<unsigned short>(spanMax), RC_NULL_AREA, walkableClimb))
					return false;
			}

		return true;
	}

	void MarkVolume(rcContext& context, rcCompactHeightfield& compact, const NavigationVolume& volume, float agentRadius)
	{
		const XMFLOAT4& rotation = volume.rotation;
		const float turn = std::atan2(2.0f * (rotation.w * rotation.y + rotation.x * rotation.z),
			1.0f - 2.0f * (rotation.y * rotation.y + rotation.x * rotation.x));

		const float grow = volume.area == NavigationAreas::forbidden ? agentRadius : 0.0f;
		const float halfX = volume.halfExtents.x + grow;
		const float halfZ = volume.halfExtents.z + grow;

		const float cosine = std::cos(turn);
		const float sine = std::sin(turn);
		const float corners[4][2] = { { -halfX, -halfZ }, { -halfX, halfZ }, { halfX, halfZ }, { halfX, -halfZ } };

		float points[12];

		for (int i = 0; i < 4; i++)
		{
			points[3 * i] = volume.center.x + corners[i][0] * cosine + corners[i][1] * sine;
			points[3 * i + 1] = volume.center.y;
			points[3 * i + 2] = volume.center.z - corners[i][0] * sine + corners[i][1] * cosine;
		}

		rcMarkConvexPolyArea(&context, points, 4, volume.center.y - volume.halfExtents.y, volume.center.y + volume.halfExtents.y,
			static_cast<unsigned char>(volume.area), compact);
	}

	// the reason of a failure, empty without one
	std::string BuildData(const NavigationTileBuilder::Input& input, std::vector<std::uint8_t>& data)
	{
		const NavigationSettings& settings = input.settings;
		const float minNormalY = std::cos(DirectX::XMConvertToRadians(settings.maxSlope));

		const NavigationBounds inputBox = NavigationTileBuilder::GetInputBox(settings, input.x, input.z);

		NavigationGeometry::Triangles triangles;

		for (const NavigationGeometry::Part& part : input.parts)
			NavigationGeometry::Add(part, inputBox, minNormalY, triangles);

		// without a walkable triangle there is no tile
		if (std::all_of(triangles.areas.begin(), triangles.areas.end(), [](std::uint8_t area) { return area == NavigationAreas::forbidden; }))
			return {};

		float low = FLT_MAX;
		float high = -FLT_MAX;

		for (const XMFLOAT3& vertex : triangles.vertices)
		{
			low = (std::min)(low, vertex.y);
			high = (std::max)(high, vertex.y);
		}

		rcConfig config = {};
		config.cs = settings.cellSize;
		config.ch = settings.cellHeight;
		config.walkableSlopeAngle = settings.maxSlope;
		config.walkableHeight = static_cast<int>(std::ceil(settings.agentHeight / settings.cellHeight - 1e-4f));
		config.walkableClimb = static_cast<int>(std::floor(settings.stepHeight / settings.cellHeight + 1e-4f));
		config.walkableRadius = static_cast<int>(std::ceil(settings.agentRadius / settings.cellSize - 1e-4f));
		config.tileSize = static_cast<int>(std::lround(settings.tileSize / settings.cellSize));
		config.borderSize = config.walkableRadius + 3;
		config.width = config.tileSize + 2 * config.borderSize;
		config.height = config.width;
		config.maxEdgeLen = static_cast<int>(12.0f / settings.cellSize);
		config.maxSimplificationError = settings.maxEdgeError;
		config.minRegionArea = static_cast<int>(settings.minRegionArea / (settings.cellSize * settings.cellSize));
		config.mergeRegionArea = config.minRegionArea * 8;
		config.maxVertsPerPoly = DT_VERTS_PER_POLYGON;
		config.detailSampleDist = settings.heightSampleDistance;
		config.detailSampleMaxError = settings.maxHeightError;

		// heights of all tiles are on the same steps, so that their borders meet
		config.bmin[0] = inputBox.min.x;
		config.bmin[1] = std::floor(low / config.ch) * config.ch - config.ch;
		config.bmin[2] = inputBox.min.z;
		config.bmax[0] = inputBox.max.x;
		config.bmax[1] = high + settings.agentHeight + config.ch;
		config.bmax[2] = inputBox.max.z;

		if ((config.bmax[1] - config.bmin[1]) / config.ch >= static_cast<float>(RC_SPAN_MAX_HEIGHT))
			return "The tile is too high for its cell height";

		rcContext context(false);

		const HeightfieldPointer field(rcAllocHeightfield());

		if (!field || !rcCreateHeightfield(&context, *field, config.width, config.height, config.bmin, config.bmax, config.cs, config.ch))
			return "No memory for the voxels";

		for (size_t i = 0; i < triangles.areas.size(); i++)
			if (!rcRasterizeTriangle(&context, &triangles.vertices[3 * i].x, &triangles.vertices[3 * i + 1].x, &triangles.vertices[3 * i + 2].x,
				triangles.areas[i], *field, config.walkableClimb))
				return "No memory for the voxels";

		for (const NavigationGeometry::Solid& solid : triangles.solids)
			if (!FillSolid(context, *field, solid, config.walkableClimb))
				return "No memory for the voxels";

		rcFilterLowHangingWalkableObstacles(&context, config.walkableClimb, *field);
		rcFilterLedgeSpans(&context, config.walkableHeight, config.walkableClimb, *field);
		rcFilterWalkableLowHeightSpans(&context, config.walkableHeight, *field);

		const CompactPointer compact(rcAllocCompactHeightfield());

		if (!compact || !rcBuildCompactHeightfield(&context, config.walkableHeight, config.walkableClimb, *field, *compact))
			return "The compact heightfield could not be built";

		if (!rcErodeWalkableArea(&context, config.walkableRadius, *compact))
			return "The walkable area could not be narrowed";

		for (const NavigationVolume& volume : input.volumes)
			MarkVolume(context, *compact, volume, settings.agentRadius);

		if (!rcBuildDistanceField(&context, *compact) || !rcBuildRegions(&context, *compact, config.borderSize, config.minRegionArea, config.mergeRegionArea))
			return "The regions could not be built";

		const ContourPointer contours(rcAllocContourSet());

		if (!contours || !rcBuildContours(&context, *compact, config.maxSimplificationError, config.maxEdgeLen, *contours))
			return "The outlines could not be built";

		const PolyPointer polys(rcAllocPolyMesh());

		if (!polys || !rcBuildPolyMesh(&context, *contours, config.maxVertsPerPoly, *polys))
			return "The polygons could not be built";

		if (polys->npolys == 0)
			return {};

		const DetailPointer detail(rcAllocPolyMeshDetail());

		if (!detail || !rcBuildPolyMeshDetail(&context, *polys, *compact, config.detailSampleDist, config.detailSampleMaxError, *detail))
			return "The height details could not be built";

		// the bit of the area, for filters which keep out of areas
		for (int i = 0; i < polys->npolys; i++)
			polys->flags[i] = static_cast<unsigned short>(1u << (polys->areas[i] % NavigationAreas::count));

		dtNavMeshCreateParams params = {};
		params.verts = polys->verts;
		params.vertCount = polys->nverts;
		params.polys = polys->polys;
		params.polyAreas = polys->areas;
		params.polyFlags = polys->flags;
		params.polyCount = polys->npolys;
		params.nvp = polys->nvp;
		params.detailMeshes = detail->meshes;
		params.detailVerts = detail->verts;
		params.detailVertsCount = detail->nverts;
		params.detailTris = detail->tris;
		params.detailTriCount = detail->ntris;
		params.tileX = input.x;
		params.tileY = input.z;
		params.walkableHeight = settings.agentHeight;
		params.walkableRadius = settings.agentRadius;
		params.walkableClimb = settings.stepHeight;
		rcVcopy(params.bmin, polys->bmin);
		rcVcopy(params.bmax, polys->bmax);
		params.cs = config.cs;
		params.ch = config.ch;
		params.buildBvTree = true;

		unsigned char* bytes = nullptr;
		int size = 0;

		if (!dtCreateNavMeshData(&params, &bytes, &size))
			return "The tile has too many vertices for the library";

		data.assign(bytes, bytes + size);
		dtFree(bytes);

		return {};
	}
}

float NavigationTileBuilder::GetBorder(const NavigationSettings& settings)
{
	return (std::ceil(settings.agentRadius / settings.cellSize - 1e-4f) + 3.0f) * settings.cellSize;
}

NavigationBounds NavigationTileBuilder::GetTileBox(const NavigationSettings& settings, std::int32_t x, std::int32_t z)
{
	const float size = settings.tileSize;

	return { { static_cast<float>(x) * size, -FLT_MAX, static_cast<float>(z) * size },
		{ static_cast<float>(x + 1) * size, FLT_MAX, static_cast<float>(z + 1) * size } };
}

NavigationBounds NavigationTileBuilder::GetInputBox(const NavigationSettings& settings, std::int32_t x, std::int32_t z)
{
	NavigationBounds box = GetTileBox(settings, x, z);
	const float border = GetBorder(settings);

	box.min.x -= border;
	box.min.z -= border;
	box.max.x += border;
	box.max.z += border;

	return box;
}

NavigationTileBuilder::Output NavigationTileBuilder::Build(const Input& input)
{
	const auto start = std::chrono::steady_clock::now();

	Output output;
	output.error = BuildData(input, output.data);
	output.milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();

	return output;
}
