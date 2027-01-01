#include "MeshReplacement.h"

#include "Graphics/Core/Graphics.h"

#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/MeshReplacementComponent.h"
#include "Scene/Systems/MeshSystem.h"

#include "Ecs/Registry.h"

void MeshReplacement::Apply(Graphics& graphics, Registry& registry, unsigned int indexCount, std::vector<unsigned int>& changedCasters)
{
	std::vector<Entity> entities;

	registry.ForEach<MeshReplacementComponent, MeshComponent>([&](Entity entity, const MeshReplacementComponent&, const MeshComponent&)
		{
			entities.push_back(entity);
		});

	if (entities.empty())
		return;

	std::vector<std::uint8_t> removedIndices(indexCount, 0);
	bool removesJobs = false;

	for (const Entity entity : entities)
	{
		MeshComponent& mesh = registry.Get<MeshComponent>(entity);

		if (mesh.sceneIndex == UINT_MAX)
			continue;

		// the shadow views which saw it have to draw again, also if the new mesh casts none
		if (MeshSystem::CastsShadow(mesh))
			changedCasters.push_back(mesh.sceneIndex);

		removedIndices[mesh.sceneIndex] = 1;
		removesJobs = true;
	}

	// jobs hold raw pointers to steps, so they go first
	if (removesJobs)
		graphics.GetRenderer().RemoveRenderData(removedIndices);

	for (const Entity entity : entities)
	{
		MeshComponent& mesh = registry.Get<MeshComponent>(entity);

		// the GPU may still be using their buffers
		graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(mesh.meshes));

		mesh.meshes = std::move(registry.Get<MeshReplacementComponent>(entity).meshes);
		mesh.initialized = false;
		mesh.canWait = false; // it would be gone for some frames

		registry.Remove<MeshReplacementComponent>(entity);
	}
}
