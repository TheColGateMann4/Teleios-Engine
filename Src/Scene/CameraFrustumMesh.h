#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Mesh.h"
#include "Scene/Components/CameraComponent.h"

class Graphics;

// lines showing what a camera sees, drawn while it is selected in the hierarchy
namespace CameraFrustumMesh
{
	// steps are created disabled
	Mesh Build(Graphics& graphics, Entity entity, const CameraSettings& settings);

	// replaces the vertex buffer and bounds, after the settings changed
	void UpdateGeometry(Graphics& graphics, Mesh& mesh, const CameraSettings& settings);
}
