#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Ecs/Entity.h"

class Registry;

// values of one drawn object, which leave it in one instanced draw with others of its mesh and material.
// Belongs to the entity with the MeshComponent, such as the ones of a model below its root
struct InstancePropertiesComponent
{
	// multiplies the diffuse colour, the alpha the opacity of transparent materials
	DirectX::XMFLOAT4 tint = { 1.0f, 1.0f, 1.0f, 1.0f };
	// free for surface shaders
	DirectX::XMFLOAT4 data = { 0.0f, 0.0f, 0.0f, 0.0f };
};

// adds or replaces the component of every entity with a mesh, of 'root' and below. Returns how many
size_t SetInstancePropertiesInHierarchy(Registry& registry, Entity root, const InstancePropertiesComponent& properties);
