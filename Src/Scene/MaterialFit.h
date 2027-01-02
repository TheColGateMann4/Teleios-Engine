#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"

class Scene;
struct MaterialData;

// empty if the meshes of the entity which use the material 'name' can be made again with one of that data, else why not.
// A material which asks for more of the vertices than they have would only fail when it is drawn
std::string FindMaterialProblem(Scene& scene, Entity entity, const std::string& name, const MaterialData& data);

// the living entities which have it in their MaterialComponent
std::vector<Entity> FindMaterialUsers(const Scene& scene, const std::string& name);
