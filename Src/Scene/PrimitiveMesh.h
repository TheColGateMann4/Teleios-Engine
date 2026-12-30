#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Mesh.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Audio/AudioGeometry.h"

class Graphics;
class PhysicsShape;

// generated meshes of basic shapes, their origin is in the middle of the bounds
namespace PrimitiveMesh
{
	// the material is set by MeshSystem before the mesh is initialized
	Mesh Build(Graphics& graphics, Entity entity, const PrimitiveDescription& description);

	// collision shape matching the mesh. Plane has none, give it a thin box if it has to collide
	std::shared_ptr<const PhysicsShape> GetPhysicsShape(const PrimitiveDescription& description);

	// triangles of the mesh for Scene::AddAudioGeometry
	AudioMeshDescription GetAudioMesh(const PrimitiveDescription& description, const AudioMaterial& material);
}
