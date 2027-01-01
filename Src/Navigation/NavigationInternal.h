#pragma once
// only for the implementation files of navigation: the only header which has types of the library
#include "Navigation/NavigationMesh.h"

#include <recastnavigation/DetourNavMesh.h>
#include <recastnavigation/DetourNavMeshQuery.h>

struct NavigationMeshAccess
{
	static dtNavMesh& GetNative(NavigationMesh& mesh);
};

namespace NavigationInternal
{
	dtQueryFilter MakeFilter(const NavigationFilter& filter);

	// the polygon nearest to the point, 0 without one within the extents
	dtPolyRef FindPoly(const dtNavMeshQuery& query, const DirectX::XMFLOAT3& point, const DirectX::XMFLOAT3& halfExtents,
		const dtQueryFilter& filter, DirectX::XMFLOAT3& nearest);
}
