#include "SceneModelLoad.h"

#include "Animation/SkinData.h"
#include "Assets/AssetLibrary.h"
#include "Assets/ModelContent.h"
#include "Error/ErrorHandler.h"
#include "Graphics/Core/Graphics.h"
#include "Macros/ErrorMacros.h"

#include "CameraFrustumMesh.h"
#include "ComponentTypes.h"
#include "GeneratedMesh.h"
#include "LightSphereMesh.h"
#include "Material.h"
#include "ModelImporter.h"
#include "ModelMesh.h"
#include "PrimitiveMesh.h"
#include "SceneModelTypes.h"

#include "Components/CameraComponent.h"
#include "Components/LightSphereComponent.h"
#include "Components/LodComponent.h"
#include "Components/MaterialComponent.h"
#include "Components/MeshComponent.h"
#include "Components/MeshSourceComponent.h"
#include "Components/SkinComponent.h"

#include "Systems/LodSelection.h"

#include <format>

namespace
{
	// gets meshes whose material is gone
	constexpr const char* fallbackMaterial = "$missing";
	constexpr const char* skinnedFallbackMaterial = "$missing#skinned";

	constexpr float largestSize = 1.0e6f;
	constexpr unsigned int largestTesselation = 256;

	bool IsSize(float value)
	{
		return value >= 0.0f && value <= largestSize;
	}

	// what one mesh needs of its material
	struct BuiltMesh
	{
		bool isLit = false;
		bool isSkinned = false;
		std::string modelMaterial; // of the model, empty for other meshes
		std::string renamedFrom; // the file name which the saved material name may start with
	};

	bool FitsMaterial(Scene& scene, const std::string& name, bool isSkinned)
	{
		if (!scene.HasMaterial(name))
			return false;

		const std::shared_ptr<Material> material = scene.GetMaterial(name);

		return material != nullptr && material->IsSkinned() == isSkinned;
	}

	std::string GetFallbackMaterial(Graphics& graphics, Scene& scene, bool isSkinned)
	{
		const std::string name = isSkinned ? skinnedFallbackMaterial : fallbackMaterial;

		// as a material of a model, it isn't saved
		if (!scene.HasMaterial(name))
		{
			MaterialProperties::MaterialProperties properties;
			properties.albedo = { 0.5f, 0.5f, 0.5f };
			properties.roughness = 1.0f;
			properties.metalness = 0.0f;
			properties.reflective = { 1.0f, 1.0f, 1.0f };

			scene.AddMaterial(name, std::make_shared<Material>(graphics, "", properties, isSkinned), true);
		}

		return name;
	}
}

void SceneModelLoad::Begin(SceneAssets& assets)
{
	m_pAssets = &assets;

	// another load may go into another scene
	for (auto& [key, model] : m_models)
		model.hasMaterials = false;
}

std::string SceneModelLoad::ResolveModel(const AssetPath& model)
{
	std::string path = m_pAssets->Resolve(model, AssetType::Model);

	if (path != model.path)
	{
		const std::string previous = ModelImporter::GetModelName(model.path);
		const std::string current = ModelImporter::GetModelName(path);

		if (previous != current)
			m_renamedModels[current] = previous;
	}

	return path;
}

SceneModelLoad::Model& SceneModelLoad::GetModel(const std::string& path)
{
	const auto [found, isNew] = m_models.try_emplace(GetAssetPathKey(path));
	Model& model = found->second;

	if (isNew)
	{
		try
		{
			model.data = ModelContent::LoadShared(path);
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			model.error = exception.GetErrorString();
		}
		catch (const ErrorHandler::Exception& exception)
		{
			model.error = exception.what();
		}
		catch (const std::exception& exception)
		{
			model.error = exception.what();
		}
	}

	return model;
}

std::shared_ptr<const ModelData> SceneModelLoad::Require(const std::string& path)
{
	const Model& model = GetModel(path);

	THROW_INTERNAL_ERROR_IF(std::format("The model {} can't be loaded: {}", path, model.error).c_str(), model.data == nullptr);

	return model.data;
}

void SceneModelLoad::CreateMeshes(Graphics& graphics, ComponentLoadContext& context, std::span<const Entity> entities)
{
	for (const Entity entity : entities)
		if (context.scene.GetRegistry().Has<MeshSourceComponent>(entity))
			CreateEntityMeshes(graphics, context, entity);
}

void SceneModelLoad::CreateEntityMeshes(Graphics& graphics, ComponentLoadContext& context, Entity entity)
{
	Scene& scene = context.scene;
	Registry& registry = scene.GetRegistry();

	std::vector<MeshSource>& sources = registry.Get<MeshSourceComponent>(entity).meshes;

	MeshComponent component;
	std::vector<BuiltMesh> built;
	std::vector<unsigned int> newIndices(sources.size(), UINT_MAX); // by the index of the source

	for (size_t i = 0; i < sources.size(); i++)
	{
		const MeshSource& source = sources[i];
		BuiltMesh result;

		const bool isBuilt = context.Try(entity, std::format("mesh {}", i), [&]()
			{
				switch (source.type)
				{
					case MeshSourceType::Primitive:
					{
						const PrimitiveDescription& shape = source.primitive;

						THROW_INTERNAL_ERROR_IF("Size of the basic shape is out of range",
							!(IsSize(shape.halfExtents.x) && IsSize(shape.halfExtents.y) && IsSize(shape.halfExtents.z) && IsSize(shape.radius) && IsSize(shape.height)));

						component.meshes.push_back(PrimitiveMesh::Build(graphics, entity, shape));
						result.isLit = true;

						break;
					}

					case MeshSourceType::ModelMesh:
					{
						Model& model = GetModel(source.path);
						const std::shared_ptr<const ModelData> data = Require(source.path);

						const std::optional<std::uint32_t> node = SceneModelTypes::FindNode(*data, source.node, source.nodeName);

						THROW_INTERNAL_ERROR_IF(std::format("The model {} has no node {}", source.path, source.nodeName).c_str(), !node);
						THROW_INTERNAL_ERROR_IF(std::format("Node {} of the model {} has less meshes", source.nodeName, source.path).c_str(),
							source.mesh >= data->nodes[*node].meshes.size());

						const std::uint32_t meshIndex = data->nodes[*node].meshes[source.mesh];
						const AssetId asset = AssetLibrary::GetShared().Require(source.path, AssetType::Model);
						const auto skin = data->skins.find(*node);

						if (!model.hasMaterials)
						{
							ModelImporter::AddMaterials(graphics, scene, *data, source.path);
							model.hasMaterials = true;
						}

						result.isLit = true;
						result.isSkinned = skin != data->skins.end();

						const std::string modelName = ModelImporter::GetModelName(source.path);
						result.modelMaterial = ModelImporter::GetMaterialName(*data, modelName, meshIndex, result.isSkinned);

						if (const auto renamed = m_renamedModels.find(modelName); renamed != m_renamedModels.end())
							result.renamedFrom = renamed->second;

						if (result.isSkinned)
						{
							// without one the bones of the mesh would be read from nowhere
							THROW_INTERNAL_ERROR_IF("The skin of the mesh is missing", !registry.Has<SkinComponent>(entity));

							// scaled once for all entities of the node
							if (model.skinScale != source.importScale)
							{
								model.skins.clear();
								model.skinScale = source.importScale;
							}

							auto scaled = model.skins.find(*node);

							if (scaled == model.skins.end())
								scaled = model.skins.emplace(*node, ScaleSkin(skin->second, source.importScale)).first;

							component.meshes.push_back(ModelMesh::BuildSkinned(graphics, entity, data->meshes[meshIndex], source.importScale,
								scaled->second.meshes.at(source.mesh), ModelImporter::GetSkinnedGeometryKey(asset, source.importScale, *node, meshIndex)));
						}
						else
							component.meshes.push_back(ModelMesh::Build(graphics, entity, data->meshes[meshIndex], source.importScale,
								ModelImporter::GetGeometryKey(asset, source.importScale, meshIndex)));

						break;
					}

					case MeshSourceType::LightSphere:
					{
						LightSphereComponent* sphere = registry.TryGet<LightSphereComponent>(entity);

						THROW_INTERNAL_ERROR_IF("The entity has no light sphere", sphere == nullptr);
						THROW_INTERNAL_ERROR_IF("Size or tesselation of the light sphere is out of range",
							!(sphere->diameter > 0.0f && sphere->diameter <= largestSize) || sphere->tesselation < 3 || sphere->tesselation > largestTesselation);

						if (sphere->lightIndexConstant == nullptr)
							sphere->lightIndexConstant = LightSphereMesh::CreateLightIndexConstant();

						component.meshes.push_back(LightSphereMesh::Build(graphics, entity, *sphere));

						break;
					}

					case MeshSourceType::CameraFrustum:
					{
						const CameraComponent* camera = registry.TryGet<CameraComponent>(entity);

						THROW_INTERNAL_ERROR_IF("The entity has no camera", camera == nullptr);

						component.meshes.push_back(CameraFrustumMesh::Build(graphics, entity, camera->settings));

						break;
					}

					case MeshSourceType::Generated:
					{
						THROW_INTERNAL_ERROR_IF("The mesh has no geometry which can be used", source.geometry == nullptr);

						component.meshes.push_back(GeneratedMesh::Build(graphics, entity, *source.geometry));
						result.isLit = true;

						break;
					}

					default:
						THROW_INTERNAL_ERROR("Unknown kind of mesh");
				}
			});

		if (isBuilt)
		{
			newIndices[i] = static_cast<unsigned int>(built.size());
			built.push_back(std::move(result));
		}
	}

	const bool isComplete = built.size() == sources.size();

	// sources, materials and levels of detail follow the meshes which are there
	MaterialComponent* materials = registry.TryGet<MaterialComponent>(entity);

	if (!isComplete)
	{
		std::vector<MeshSource> keptSources;
		std::vector<std::string> keptMaterials;

		for (size_t i = 0; i < sources.size(); i++)
			if (newIndices[i] != UINT_MAX)
			{
				keptSources.push_back(std::move(sources[i]));

				if (materials != nullptr)
					keptMaterials.push_back(i < materials->materials.size() ? materials->materials[i] : std::string());
			}

		sources = std::move(keptSources);

		if (materials != nullptr)
			materials->materials = std::move(keptMaterials);
	}

	if (built.empty())
	{
		registry.Remove<MeshSourceComponent>(entity);

		if (materials != nullptr)
			registry.Remove<MaterialComponent>(entity);

		if (registry.Has<LodComponent>(entity))
			registry.Remove<LodComponent>(entity);

		return;
	}

	const bool hasLitMesh = std::ranges::any_of(built, &BuiltMesh::isLit);

	if (hasLitMesh && materials == nullptr)
		materials = &registry.Add<MaterialComponent>(entity);

	if (materials != nullptr)
	{
		materials->materials.resize(built.size());

		for (size_t i = 0; i < built.size(); i++)
		{
			const BuiltMesh& mesh = built[i];
			std::string& name = materials->materials[i];

			// the name of a material of a renamed model follows it
			if (!mesh.renamedFrom.empty() && !scene.HasMaterial(name) && name.starts_with(mesh.renamedFrom + '@'))
				name = mesh.modelMaterial.substr(0, mesh.modelMaterial.find('@')) + name.substr(mesh.renamedFrom.size());

			if (FitsMaterial(scene, name, mesh.isSkinned))
				continue;

			const bool wasFallback = name == fallbackMaterial || name == skinnedFallbackMaterial;

			if (!mesh.modelMaterial.empty() && FitsMaterial(scene, mesh.modelMaterial, mesh.isSkinned))
			{
				if (!wasFallback)
					context.issues.push_back(std::format("Entity {}: there is no material \"{}\" for its mesh, the one of the model is used",
						scene.GetDisplayName(entity), name));

				name = mesh.modelMaterial;
			}
			else
			{
				if (!wasFallback)
					context.issues.push_back(std::format("Entity {}: there is no material \"{}\" for its mesh, a plain one is used",
						scene.GetDisplayName(entity), name));

				name = GetFallbackMaterial(graphics, scene, mesh.isSkinned);
			}
		}
	}

	if (LodComponent* lod = registry.TryGet<LodComponent>(entity))
	{
		const bool isValid = context.Try(entity, "LodComponent", [&]()
			{
				if (!isComplete)
				{
					for (LodLevel& level : lod->levels)
					{
						std::vector<unsigned int> meshes;

						for (const unsigned int mesh : level.meshes)
						{
							THROW_INTERNAL_ERROR_IF("Level of detail showed a mesh which doesn't exist", mesh >= newIndices.size());

							if (newIndices[mesh] != UINT_MAX)
								meshes.push_back(newIndices[mesh]);
						}

						level.meshes = std::move(meshes);
					}

					std::erase_if(lod->levels, [](const LodLevel& level) { return level.meshes.empty(); });
				}

				static_cast<void>(LevelOfDetail::GetMeshLevelMasks(lod->levels, built.size()));
			});

		if (!isValid)
			registry.Remove<LodComponent>(entity);
	}

	registry.Add<MeshComponent>(entity, std::move(component));
}
