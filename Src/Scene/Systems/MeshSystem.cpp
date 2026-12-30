#include "MeshSystem.h"

#include "EntityOrder.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Bindables/RootSignatureConstants.h"

#include "Scene/Scene.h"
#include "Scene/Material.h"
#include "Scene/RenderTechnique.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

namespace
{
	std::shared_ptr<RootSignatureConstants> CreateSceneIndexConstant()
	{
		DynamicConstantBuffer::Layout layout;
		layout.Add<DynamicConstantBuffer::ElementType::Uint>("modelSceneIndex");

		layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

		DynamicConstantBuffer::Data bufferData(layout);
		*bufferData.Get<DynamicConstantBuffer::ElementType::Uint>("modelSceneIndex") = 0;

		return std::make_shared<RootSignatureConstants>(bufferData, ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 3}});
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
}

bool MeshSystem::InitializeNewMeshes(Graphics& graphics, Scene& scene)
{
	Registry& registry = scene.GetRegistry();
	Renderer& renderer = graphics.GetRenderer();
	Pipeline& pipeline = renderer.GetPipeline();

	bool initializedAny = false;

	// oldest first, so jobs are drawn in creation order
	for (const Entity entity : GetEntitiesByAge<MeshComponent>(registry))
	{
		MeshComponent& mesh = registry.Get<MeshComponent>(entity);

		if (mesh.initialized)
			continue;

		if (const MaterialComponent* materials = registry.TryGet<MaterialComponent>(entity))
			SetMaterials(scene, mesh, *materials);

		for (Mesh& part : mesh.meshes)
			part.Initialize(graphics, pipeline);

		// added after Mesh::Initialize, since meshes create implicit techniques there
		mesh.sceneIndexConstant = CreateSceneIndexConstant();

		for (Mesh& part : mesh.meshes)
		{
			for (RenderTechnique& technique : part.GetTechniques())
				for (RenderGraphicsGeometryStep& step : technique.GetSteps())
					step.AddBindable(mesh.sceneIndexConstant);

			// jobs keep pointers to steps, so no steps can be added from now on
			part.SubmitJobs(renderer);
		}

		UpdateBoundingBox(mesh);

		mesh.initialized = true;
		initializedAny = true;
	}

	return initializedAny;
}

bool MeshSystem::AssignSceneIndices(Registry& registry, std::vector<DirectX::XMMATRIX>& transforms)
{
	bool shadowCastersMoved = false;

	transforms.clear();

	registry.ForEach<MeshComponent, TransformComponent>([&](Entity, MeshComponent& mesh, TransformComponent& transform)
		{
			const unsigned int sceneIndex = static_cast<unsigned int>(transforms.size());
			const DirectX::XMMATRIX worldMatrix = transform.GetWorldTransform();

			transforms.push_back(worldMatrix);

			if (mesh.sceneIndexConstant != nullptr)
			{
				unsigned int* constantIndex = mesh.sceneIndexConstant->GetData().Get<DynamicConstantBuffer::ElementType::Uint>("modelSceneIndex");

				if (*constantIndex != sceneIndex)
				{
					*constantIndex = sceneIndex;
					mesh.sceneIndexConstant->SetUpdated(true);
				}
			}

			mesh.sceneIndex = sceneIndex;

			// the matrix of new meshes is zeroed, so they count as moved
			if (!IsEqual(mesh.lastWorldMatrix, worldMatrix))
			{
				shadowCastersMoved = shadowCastersMoved || CastsShadow(mesh);
				mesh.lastWorldMatrix = worldMatrix;
			}
		});

	return shadowCastersMoved;
}

void MeshSystem::UpdateVisibility(const Registry& registry, const Frustum& frustum, std::vector<bool>& visibility)
{
	visibility.assign(registry.Count<MeshComponent>(), false);

	registry.ForEach<MeshComponent, TransformComponent>([&](Entity, const MeshComponent& mesh, const TransformComponent& transform)
		{
			visibility.at(mesh.sceneIndex) = frustum.HasInside(mesh.boundingBox + transform.GetWorldPosition());
		});
}
