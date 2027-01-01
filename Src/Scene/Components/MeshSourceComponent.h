#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/Components/PrimitiveComponent.h"

class MeshGeometry;

enum class MeshSourceType
{
	Primitive, // a basic shape
	ModelMesh, // a mesh of a node of a model
	LightSphere, // the ball of a point light, sized by LightSphereComponent
	CameraFrustum, // the lines of a camera, shaped by CameraComponent
	Generated // vertices and indices made in code
};

// what one mesh of a MeshComponent was made from
struct MeshSource
{
	MeshSourceType type = MeshSourceType::Primitive;

	// of Primitive. Later changes of a PrimitiveComponent don't rebuild the mesh, so the source keeps its own
	PrimitiveDescription primitive;

	// of ModelMesh
	std::string path; // of the source file of the model
	float importScale = 1.0f;
	std::uint32_t node = 0;
	std::string nodeName; // finds the node if its number changed
	std::uint32_t mesh = 0; // of the node

	// of Generated. Null if a loaded file had none which can be used
	std::shared_ptr<const MeshGeometry> geometry;
};

// what the meshes of an entity were made from, so that scene files can make them again. Whoever creates meshes fills it:
// without it a MeshComponent can't be saved. Stays on a scene without meshes, such as on a server
struct MeshSourceComponent
{
	// saved data: one for each mesh of the MeshComponent, in its order
	std::vector<MeshSource> meshes;
};
