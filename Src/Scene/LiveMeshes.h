#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/ComponentTypes.h"

// components whose meshes are made again at once when ComponentAccess changes them, as a loaded scene would make them.
// The new meshes are drawn from the next update on, the old ones are retired. A scene which has meshes needs the
// Graphics in the context for such a change, one without only changes the components
namespace LiveMeshes
{
	// makes the meshes of the entity again, as it is described now. Nothing is changed if it throws
	void Remake(Scene& scene, Entity entity, const SceneLoadContext& context);

	// set the functions for editing of the types
	void ExtendPrimitive(ComponentType& type);
	void ExtendLightSphere(ComponentType& type);
	void ExtendViewModel(ComponentType& type);
	void ExtendLevelsOfDetail(ComponentType& type);
	void ExtendMaterialList(ComponentType& type);
}
