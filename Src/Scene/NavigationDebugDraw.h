#pragma once
#include "Navigation/NavigationCrowd.h"

#include <span>
#include <vector>

struct CameraComponent;

struct NavigationDebugOptions
{
	bool polygons = false;
	bool tileBorders = false;
	bool paths = false;
	float radius = 60.0f; // around the camera, of polygons and borders

	bool IsAnything() const
	{
		return polygons || tileBorders || paths;
	}
};

// draws a navigation mesh and paths as lines over the picture, through walls, with ImGui. Between the beginning and the
// end of its frame, such as in OnUpdate. Costs nothing while everything is off
class NavigationDebugDraw
{
public:
	void Draw(const NavigationDebugOptions& options, const NavigationMesh& mesh, const NavigationCrowd* crowd,
		std::span<const NavigationCrowd::AgentId> agents, const CameraComponent& camera);

private:
	std::vector<NavigationDebugLine> m_lines; // kept while the mesh doesn't change
	std::uint64_t m_revision = 0;
	DirectX::XMFLOAT3 m_center = {};
	float m_radius = 0.0f;
};
