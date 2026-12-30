#include "MeshSystem.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"

#include "Scene/Scene.h"
#include "Scene/Material.h"
#include "Scene/RenderTechnique.h"
#include "Scene/SceneIndexAllocator.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	void SetMaterials(Scene& scene, MeshComponent& mesh, const MaterialComponent& materials)
	{
		THROW_INTERNAL_ERROR_IF("Entity needs one material for each mesh", materials.materials.size() != mesh.meshes.size());

		for (size_t i = 0; i < mesh.meshes.size(); i++)
		{
			const std::shared_ptr<Material> material = scene.GetMaterial(materials.materials[i]);

			for (RenderTechnique& technique : mesh.meshes[i].GetTechniques())
				for (RenderGraphicsGeometryStep& step : technique.GetSteps())
					step.SetMaterial(material);
		}
	}

	bool CastsShadow(MeshComponent& mesh)
	{
		for (Mesh& part : mesh.meshes)
			if (part.HasTechnique(RenderJob::JobType::Depth))
				return true;

		return false;
	}
}

void MeshSystem::UpdateBoundingBox(MeshComponent& mesh)
{
	mesh.boundingBox = {};

	for (Mesh& part : mesh.meshes)
		for (RenderTechnique& technique : part.GetTechniques())
			for (RenderGraphicsGeometryStep& step : technique.GetSteps())
				mesh.boundingBox.Add(step.GetBoundingBox());

	mesh.boundingBoxChanged = true;
}

bool MeshSystem::InitializeNewMeshes(Graphics& graphics, Scene& scene, SceneIndexAllocator& sceneIndices, std::vector<Entity>& changed)
{
	Registry& registry = scene.GetRegistry();
	Renderer& renderer = graphics.GetRenderer();
	Pipeline& pipeline = renderer.GetPipeline();

	std::vector<std::pair<std::uint64_t, Entity>> newEntities; // id and entity

	registry.ForEach<MeshComponent>([&](Entity entity, const MeshComponent& mesh)
		{
			if (!mesh.initialized)
				newEntities.emplace_back(registry.Get<IdComponent>(entity).id, entity);
			else if (mesh.boundingBoxChanged)
				changed.push_back(entity);
		});

	if (newEntities.empty())
		return false;

	// oldest first, so jobs are drawn in creation order
	std::ranges::sort(newEntities, {}, [](const auto& newEntity) { return newEntity.first; });

	for (const auto& [id, entity] : newEntities)
	{
		MeshComponent& mesh = registry.Get<MeshComponent>(entity);

		if (const MaterialComponent* materials = registry.TryGet<MaterialComponent>(entity))
			SetMaterials(scene, mesh, *materials);

		for (Mesh& part : mesh.meshes)
			part.Initialize(graphics, pipeline);

		// added after Mesh::Initialize, since meshes create implicit techniques there
		mesh.sceneIndex = sceneIndices.Allocate();

		for (Mesh& part : mesh.meshes)
		{
			for (RenderTechnique& technique : part.GetTechniques())
				for (RenderGraphicsGeometryStep& step : technique.GetSteps())
					step.SetSceneIndex(mesh.sceneIndex);

			// jobs keep pointers to steps, so no steps can be added from now on
			part.SubmitJobs(renderer);
		}

		UpdateBoundingBox(mesh);

		mesh.initialized = true;

		changed.push_back(entity);
	}

	return true;
}

bool MeshSystem::CollectChanges(Registry& registry, const std::vector<Entity>& changed, unsigned int indexCount,
	std::vector<DirectX::XMMATRIX>& transforms, std::vector<BoundingBox>& bounds, std::vector<unsigned int>& changedIndices)
{
	bool shadowCastersChanged = false;

	transforms.resize(indexCount);
	bounds.resize(indexCount);

	for (const Entity entity : changed)
	{
		// null for entities which were destroyed since
		MeshComponent* mesh = registry.TryGet<MeshComponent>(entity);
		const TransformComponent* transform = registry.TryGet<TransformComponent>(entity);

		if (mesh == nullptr || transform == nullptr || !mesh->initialized)
			continue;

		THROW_INTERNAL_ERROR_IF("Mesh had no scene index", mesh->sceneIndex >= transforms.size());

		const DirectX::XMMATRIX worldMatrix = transform->GetWorldTransform();

		// entities can be listed more than once, the second time nothing differs
		if (!mesh->boundingBoxChanged && IsEqual(transforms[mesh->sceneIndex], worldMatrix))
			continue;

		transforms[mesh->sceneIndex] = worldMatrix;
		bounds[mesh->sceneIndex] = mesh->boundingBox.GetTransformed(worldMatrix);
		changedIndices.push_back(mesh->sceneIndex);
		mesh->boundingBoxChanged = false;

		shadowCastersChanged = shadowCastersChanged || CastsShadow(*mesh);
	}

	return shadowCastersChanged;
}
