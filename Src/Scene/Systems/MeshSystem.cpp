#include "MeshSystem.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"

#include "Scene/Scene.h"
#include "Scene/Material.h"
#include "Scene/RenderTechnique.h"
#include "Scene/SceneIndexAllocator.h"
#include "Scene/SurfaceShader.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/LodComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/ViewModelComponent.h"
#include "Scene/Systems/LodSelection.h"
#include "Scene/MirroredObjects.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>

#include <chrono>

namespace
{
	// what surface shaders do to the shape of the mesh in the depth buffer and shadow maps, if anything
	std::optional<SurfaceShapeComponent> GetSurfaceShape(MeshComponent& mesh)
	{
		std::optional<SurfaceShapeComponent> shape;

		for (Mesh& part : mesh.meshes)
			for (RenderTechnique& technique : part.GetTechniques())
				for (RenderGraphicsGeometryStep& step : technique.GetSteps())
				{
					const Material* material = step.GetMaterial();

					if (material == nullptr || material->GetSurfaceShader() == nullptr)
						continue;

					const SurfaceShaderDescription& description = material->GetSurfaceShader()->GetDescription();

					if (!description.movesVertices && !description.clips)
						continue;

					if (!shape)
						shape.emplace();

					if (description.movesVertices)
						shape->boundsPadding = std::max(shape->boundsPadding, description.boundsPadding);

					shape->changesEachFrame |= description.movesVertices || description.usesTime;
					shape->materials.push_back(material);
				}

		return shape;
	}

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

	// lit meshes of view models are drawn with a variant of their material, which is lit in one pass
	void MakeViewModel(Graphics& graphics, Mesh& part)
	{
		if (!part.HasTechnique(RenderJob::JobType::GBuffer))
			return;

		for (RenderGraphicsGeometryStep& step : part.GetTechnique(RenderJob::JobType::GBuffer).GetSteps())
		{
			Material* material = step.GetMaterial();

			THROW_INTERNAL_ERROR_IF("Lit meshes of view models need a material", material == nullptr);

			std::shared_ptr<Material> variant = material->GetViewModelVariant(graphics);

			// the constants of a new variant need their space before they are written. Does nothing if nothing grew
			graphics.GetGraphicsBufferAllocatorManager()->Update(graphics);

			variant->InitializeGraphicResources(graphics, graphics.GetRenderer().GetPipeline());

			step.SetMaterial(std::move(variant));
		}

		part.SetViewModel();
	}
}

bool MeshSystem::HasSurfaceShapeChanged(SurfaceShapeComponent& shape)
{
	std::uint64_t revision = 0;

	for (const Material* material : shape.materials)
		revision += material->GetSurfaceRevision();

	const bool hasChanged = shape.changesEachFrame || revision != shape.seenRevision;

	shape.seenRevision = revision;

	return hasChanged;
}

bool MeshSystem::CastsShadow(MeshComponent& mesh)
{
	for (Mesh& part : mesh.meshes)
		if (part.HasTechnique(RenderJob::JobType::Depth))
			return true;

	return false;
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

bool MeshSystem::IsViewModel(const Registry& registry, Entity entity)
{
	while (!entity.IsNull())
	{
		if (registry.Has<ViewModelComponent>(entity))
			return true;

		const HierarchyComponent* hierarchy = registry.TryGet<HierarchyComponent>(entity);
		entity = hierarchy ? hierarchy->parent : Entity{};
	}

	return false;
}

void MeshSystem::CheckViewModels(Registry& registry)
{
	registry.ForEach<MeshComponent>([&](Entity entity, MeshComponent& mesh)
		{
			if (!mesh.initialized)
				return;

			const bool isViewModel = IsViewModel(registry, entity);

			for (Mesh& part : mesh.meshes)
			{
				// others, such as debug lines, are drawn as always
				const bool isLit = part.HasTechnique(RenderJob::JobType::GBuffer) || part.HasTechnique(RenderJob::JobType::Transparent);

				THROW_OBJECT_STATE_ERROR_IF("ViewModelComponent has to be added before the meshes of the entity are initialized, and can't be removed",
					isViewModel ? isLit : part.HasTechnique(RenderJob::JobType::ViewModel));
			}
		});
}

void MeshSystem::CheckLevelsOfDetail(Registry& registry)
{
	registry.ForEach<LodComponent, MeshComponent>([&](Entity, const LodComponent& lod, const MeshComponent& mesh)
		{
			THROW_OBJECT_STATE_ERROR_IF("LodComponent has to be added before the meshes of the entity are initialized", mesh.initialized && !lod.initialized);
		});
}

bool MeshSystem::InitializeNewMeshes(Graphics& graphics, Scene& scene, SceneIndexAllocator& sceneIndices, std::vector<Entity>& changed, LodSelection& lods,
	double milliseconds)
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

	const auto start = std::chrono::steady_clock::now();
	unsigned int waitingCount = 0; // initialized of those which can wait

	for (const auto& [id, entity] : newEntities)
	{
		MeshComponent& mesh = registry.Get<MeshComponent>(entity);

		if (mesh.canWait)
		{
			// a handful in any case, so that every update gets further
			constexpr unsigned int minimum = 8;

			if (waitingCount >= minimum && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= milliseconds)
				continue;

			waitingCount++;
		}

		if (const MaterialComponent* materials = registry.TryGet<MaterialComponent>(entity))
			SetMaterials(scene, mesh, *materials);

		if (IsViewModel(registry, entity))
			for (Mesh& part : mesh.meshes)
				MakeViewModel(graphics, part);

		for (Mesh& part : mesh.meshes)
			part.Initialize(graphics, pipeline);

		// added after Mesh::Initialize, since meshes create implicit techniques there
		// replaced meshes keep theirs, see MeshReplacement
		if (mesh.sceneIndex == UINT_MAX)
			mesh.sceneIndex = sceneIndices.Allocate();

		for (Mesh& part : mesh.meshes)
		{
			for (RenderTechnique& technique : part.GetTechniques())
				for (RenderGraphicsGeometryStep& step : technique.GetSteps())
					step.SetSceneIndex(mesh.sceneIndex);
		}

		LodComponent* lod = registry.TryGet<LodComponent>(entity);

		if (lod)
		{
			const std::vector<std::uint8_t> masks = LevelOfDetail::GetMeshLevelMasks(lod->levels, mesh.meshes.size());

			for (size_t i = 0; i < mesh.meshes.size(); i++)
				for (RenderTechnique& technique : mesh.meshes[i].GetTechniques())
					for (RenderGraphicsGeometryStep& step : technique.GetSteps())
						step.SetLevelMask(masks[i]);

			lods.Add(mesh.sceneIndex, lod->levels, CastsShadow(mesh));
			lod->initialized = true;
		}

		// jobs keep pointers to steps, so no steps can be added from now on. Jobs copy what is set above
		for (Mesh& part : mesh.meshes)
			part.SubmitJobs(renderer);

		std::optional<SurfaceShapeComponent> shape = GetSurfaceShape(mesh);

		UpdateBoundingBox(mesh);

		mesh.initialized = true;

		// after the last use of the references to components
		// also one of meshes which the entity had before, whose materials may be gone
		registry.Remove<SurfaceShapeComponent>(entity);

		if (shape)
			registry.Add<SurfaceShapeComponent>(entity, std::move(*shape));

		changed.push_back(entity);
	}

	return true;
}

void MeshSystem::CollectChanges(Registry& registry, const std::vector<Entity>& changed, unsigned int indexCount,
	std::vector<DirectX::XMMATRIX>& transforms, std::vector<BoundingBox>& bounds, std::vector<unsigned int>& changedIndices, std::vector<unsigned int>& changedCasters, LodSelection* lods, MirroredObjects* mirrored)
{
	transforms.resize(indexCount);
	bounds.resize(indexCount);

	if (mirrored)
		mirrored->Reserve(indexCount);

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

		// here, since animation replaces the box of skinned meshes
		BoundingBox box = mesh->boundingBox;

		if (const SurfaceShapeComponent* shape = registry.TryGet<SurfaceShapeComponent>(entity); shape && box.min.x <= box.max.x)
		{
			const float padding = shape->boundsPadding;

			box.min = { box.min.x - padding, box.min.y - padding, box.min.z - padding };
			box.max = { box.max.x + padding, box.max.y + padding, box.max.z + padding };
		}

		transforms[mesh->sceneIndex] = worldMatrix;
		bounds[mesh->sceneIndex] = box.GetTransformed(worldMatrix);
		changedIndices.push_back(mesh->sceneIndex);
		mesh->boundingBoxChanged = false;

		if (mirrored)
			mirrored->Set(mesh->sceneIndex, worldMatrix);

		if (lods)
			lods->SetBounds(mesh->sceneIndex, box, worldMatrix);

		if (CastsShadow(*mesh))
			changedCasters.push_back(mesh->sceneIndex);
	}
}
