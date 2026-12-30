#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Mesh.h"
#include "Scene/Components/LightSphereComponent.h"

class Graphics;

namespace LightSphereMesh
{
	// root constant telling the pixel shader which light the sphere shows
	std::shared_ptr<RootSignatureConstants> CreateLightIndexConstant();

	Mesh Build(Graphics& graphics, Entity entity, const LightSphereComponent& lightSphere);

	// replaces the vertex and index buffers, after diameter or tesselation changed
	void UpdateGeometry(Graphics& graphics, Mesh& mesh, const LightSphereComponent& lightSphere);
}
