#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"

#include <DirectXMath.h>

#include <functional>

struct ModelData;
class PhysicsShape;
class Registry;

enum class ModelShapeType
{
	Mesh, // all triangles, only for static and kinematic bodies
	Convex, // one hull around everything
	ConvexParts // compound with one hull for each mesh of each node
};

struct ModelShapeDescription
{
	std::string path; // of the source
	float importScale = 1.0f;
	ModelShapeType type = ModelShapeType::Mesh;

	// of the root entity, empty for the one which the file gives it
	std::optional<DirectX::XMFLOAT3> rootScale;
};

// collision shapes of imported models, which need no GPU. A shape is in the space of the root entity
// with its scale, but without its position and rotation, which a body takes from the entity
namespace ModelShapes
{
	// scale which the root entity has when the model is added
	DirectX::XMFLOAT3 GetFileRootScale(const ModelData& model);

	// a shape of its own for the model which was loaded from the path of the description, safe on worker threads.
	// Throws for skinned meshes, a model without triangles and a flat one as Convex
	std::shared_ptr<const PhysicsShape> Build(const ModelData& model, const ModelShapeDescription& description);

	// shapes are shared while someone holds them, the model is only loaded if nobody does. Main thread only
	std::shared_ptr<const PhysicsShape> GetShared(const ModelShapeDescription& description);

	// the same, with a function which gives the model of the path of the description if it is needed
	std::shared_ptr<const PhysicsShape> GetShared(const ModelShapeDescription& description,
		const std::function<std::shared_ptr<const ModelData>()>& loadModel);

	// the shared shape of the description if someone holds one. Main thread only
	std::shared_ptr<const PhysicsShape> FindShared(const ModelShapeDescription& description);

	// shares a shape which Build made elsewhere, such as in a job, from 'resolved', which has the root scale filled in.
	// Returns the one which is shared already if there is one. Main thread only
	std::shared_ptr<const PhysicsShape> Share(const ModelShapeDescription& description, const ModelShapeDescription& resolved,
		std::shared_ptr<const PhysicsShape> shape);

	// shared shape for the root entity of a model, throws if it has no ModelComponent
	std::shared_ptr<const PhysicsShape> GetShared(const Registry& registry, Entity root, ModelShapeType type);

	// what a shared shape was made from, with the root scale filled in. Empty for other shapes. Main thread only
	std::optional<ModelShapeDescription> FindDescription(const PhysicsShape& shape);
}
