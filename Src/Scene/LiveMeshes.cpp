#include "LiveMeshes.h"

#include "Error/ErrorHandler.h"
#include "Scene/Material.h"
#include "Scene/MaterialFit.h"
#include "Scene/MeshReplacement.h"
#include "Scene/SceneAssets.h"
#include "Scene/SceneModelLoad.h"
#include "Scene/SceneObjects.h"
#include "Scene/SceneTables.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/LodComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/MeshReplacementComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Components/ViewModelComponent.h"
#include "Scene/Systems/LodSelection.h"

#include <cstring>
#include <format>

namespace
{
	constexpr float largestSize = 1.0e6f;
	constexpr unsigned int largestTesselation = 256; // as when a scene is loaded

	size_t GetSourceCount(const Registry& registry, Entity entity)
	{
		const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

		return sources != nullptr ? sources->meshes.size() : 0;
	}

	// takes the meshes of the entity out of the scene, which needs no Graphics yet
	void Replace(Registry& registry, Entity entity, std::vector<Mesh> meshes)
	{
		if (MeshReplacementComponent* pending = registry.TryGet<MeshReplacementComponent>(entity))
			pending->meshes = std::move(meshes);
		else
		{
			MeshReplacementComponent replacement;
			replacement.meshes = std::move(meshes);
			registry.Add<MeshReplacementComponent>(entity, std::move(replacement));
		}
	}

	// the meshes as the sources, materials and levels of detail of the entity are now. Nothing is changed if it throws
	void RemakeMeshes(Scene& scene, Entity entity, const SceneLoadContext& context)
	{
		Registry& registry = scene.GetRegistry();
		const bool hasMeshes = registry.Has<MeshComponent>(entity);

		if (GetSourceCount(registry, entity) == 0)
		{
			if (hasMeshes)
				Replace(registry, entity, {});

			return;
		}

		if (context.graphics == nullptr)
		{
			THROW_INTERNAL_ERROR_IF("Making the meshes again needs a Graphics", hasMeshes);

			return;
		}

		// what the making may change when a mesh fails
		const std::vector<MeshSource> sources = registry.Get<MeshSourceComponent>(entity).meshes;
		const MaterialComponent* materials = registry.TryGet<MaterialComponent>(entity);
		const std::optional<MaterialComponent> materialsBefore = materials != nullptr ? std::optional(*materials) : std::nullopt;
		const LodComponent* lod = registry.TryGet<LodComponent>(entity);
		const std::optional<LodComponent> lodBefore = lod != nullptr ? std::optional(*lod) : std::nullopt;

		// jobs point to the steps of the meshes, which stay in place while the component is moved
		std::optional<MeshComponent> old;

		if (hasMeshes)
		{
			old = std::move(registry.Get<MeshComponent>(entity));
			registry.Remove<MeshComponent>(entity);
		}

		const auto restore = [&]()
			{
				registry.Remove<MeshComponent>(entity);

				if (old)
					registry.Add<MeshComponent>(entity, std::move(*old));

				if (!registry.Has<MeshSourceComponent>(entity))
					registry.Add<MeshSourceComponent>(entity);

				registry.Get<MeshSourceComponent>(entity).meshes = sources;

				registry.Remove<MaterialComponent>(entity);

				if (materialsBefore)
					registry.Add<MaterialComponent>(entity, *materialsBefore);

				registry.Remove<LodComponent>(entity);

				if (lodBefore)
					registry.Add<LodComponent>(entity, *lodBefore);
			};

		std::vector<std::string> issues;

		try
		{
			// the same way as when a scene is loaded
			SceneAssets assets(context.assets);
			SceneModelLoad models;
			models.Begin(assets);

			const std::vector<std::byte> noData;
			ObjectReader reader(noData);
			const std::vector<std::shared_ptr<const PhysicsShape>> shapes;
			const std::vector<std::string> shapeIssues;
			const SceneTableContents tables;

			ComponentLoadContext load(scene, reader, context, shapes, shapeIssues, models, tables, issues);
			models.CreateMeshes(*context.graphics, load, std::span(&entity, 1));
		}
		catch (...)
		{
			restore();
			throw;
		}

		if (!issues.empty() || !registry.Has<MeshComponent>(entity))
		{
			restore();

			const std::string problem = issues.empty() ? "The meshes can't be made" : issues.front();
			THROW_INTERNAL_ERROR(problem.c_str());
		}

		if (!old)
			return;

		MeshComponent built = std::move(registry.Get<MeshComponent>(entity));
		registry.Remove<MeshComponent>(entity);
		registry.Add<MeshComponent>(entity, std::move(*old));

		Replace(registry, entity, std::move(built.meshes));
	}

	// the entity and everything below it
	void CollectTree(const Registry& registry, Entity entity, std::vector<Entity>& entities)
	{
		entities.push_back(entity);

		if (const HierarchyComponent* hierarchy = registry.TryGet<HierarchyComponent>(entity))
			for (const Entity child : hierarchy->children)
				CollectTree(registry, child, entities);
	}

	// whether meshes are view models is decided when they are made, also for those below
	void RemakeTree(Scene& scene, Entity entity, const SceneLoadContext& context)
	{
		Registry& registry = scene.GetRegistry();
		std::vector<Entity> entities;
		CollectTree(registry, entity, entities);

		// checked first, so that none is changed if one can't be
		for (const Entity child : entities)
		{
			const size_t meshCount = MeshReplacement::GetMeshCount(registry, child);

			THROW_INTERNAL_ERROR_IF("Making the meshes again needs a Graphics", meshCount != 0 && context.graphics == nullptr);
			THROW_INTERNAL_ERROR_IF("Meshes which were made by hand can't become or stop being view models",
				meshCount != 0 && GetSourceCount(registry, child) != meshCount);
		}

		for (const Entity child : entities)
			if (GetSourceCount(registry, child) != 0)
				RemakeMeshes(scene, child, context);
	}

	void CheckPrimitive(const PrimitiveDescription& shape)
	{
		const auto isSize = [](float value) { return value > 0.0f && value <= largestSize; };

		THROW_INTERNAL_ERROR_IF("Size of the basic shape is out of range",
			!(isSize(shape.halfExtents.x) && isSize(shape.halfExtents.z) && isSize(shape.radius) && isSize(shape.height)
				&& (isSize(shape.halfExtents.y) || (shape.type == PrimitiveType::Plane && shape.halfExtents.y == 0.0f))));
	}

	std::string FindMeshProblem(const Scene& scene, Entity entity)
	{
		const Registry& registry = scene.GetRegistry();

		if (GetSourceCount(registry, entity) != 0 || MeshReplacement::GetMeshCount(registry, entity) != 0)
			return "The entity has meshes already";

		return {};
	}
}

void LiveMeshes::Remake(Scene& scene, Entity entity, const SceneLoadContext& context)
{
	RemakeMeshes(scene, entity, context);
}

void LiveMeshes::ExtendPrimitive(ComponentType& type)
{
	type.apply = [apply = type.apply](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();
			const PrimitiveDescription before = registry.Get<PrimitiveComponent>(entity).description;

			apply(scene, entity, reader, context);

			const PrimitiveDescription after = registry.Get<PrimitiveComponent>(entity).description;

			if (std::memcmp(&before, &after, sizeof(before)) == 0)
				return;

			const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);
			const bool hasSource = sources != nullptr && !sources->meshes.empty() && sources->meshes.front().type == MeshSourceType::Primitive;
			const PrimitiveDescription sourceBefore = hasSource ? sources->meshes.front().primitive : PrimitiveDescription();

			try
			{
				CheckPrimitive(after);

				// the first mesh is the one of the component, further ones are levels of detail
				if (hasSource)
				{
					registry.Get<MeshSourceComponent>(entity).meshes.front().primitive = after;
					RemakeMeshes(scene, entity, context);
				}
			}
			catch (...)
			{
				registry.Get<PrimitiveComponent>(entity).description = before;

				if (hasSource)
					registry.Get<MeshSourceComponent>(entity).meshes.front().primitive = sourceBefore;

				throw;
			}
		};

	type.findAddProblem = FindMeshProblem;

	type.add = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();
			const std::string material = SceneObjects::AddDefaultMaterial(scene, context.graphics);

			MeshSource source;
			source.type = MeshSourceType::Primitive;

			registry.Add<PrimitiveComponent>(entity);
			registry.Remove<MaterialComponent>(entity);
			registry.Add<MaterialComponent>(entity).materials = { material };
			registry.Remove<MeshSourceComponent>(entity);
			registry.Add<MeshSourceComponent>(entity).meshes.push_back(source);

			try
			{
				RemakeMeshes(scene, entity, context);
			}
			catch (...)
			{
				registry.Remove<PrimitiveComponent>(entity);
				registry.Remove<MaterialComponent>(entity);
				registry.Remove<MeshSourceComponent>(entity);
				throw;
			}
		};

	// with its mesh and materials
	type.remove = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();

			THROW_OBJECT_STATE_ERROR_IF("The levels of detail have to be removed first",
				registry.Has<LodComponent>(entity) || GetSourceCount(registry, entity) > 1);

			registry.Remove<PrimitiveComponent>(entity);
			registry.Remove<MaterialComponent>(entity);
			registry.Remove<MeshSourceComponent>(entity);

			RemakeMeshes(scene, entity, context);
		};
}

void LiveMeshes::ExtendLightSphere(ComponentType& type)
{
	type.apply = [apply = type.apply](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();
			const float diameter = registry.Get<LightSphereComponent>(entity).diameter;
			const unsigned int tesselation = registry.Get<LightSphereComponent>(entity).tesselation;

			apply(scene, entity, reader, context);

			const LightSphereComponent& sphere = registry.Get<LightSphereComponent>(entity);

			if (sphere.diameter == diameter && sphere.tesselation == tesselation)
				return;

			try
			{
				THROW_INTERNAL_ERROR_IF("Size or tesselation of the light sphere is out of range",
					!(sphere.diameter > 0.0f && sphere.diameter <= largestSize) || sphere.tesselation < 3 || sphere.tesselation > largestTesselation);

				RemakeMeshes(scene, entity, context);
			}
			catch (...)
			{
				registry.Get<LightSphereComponent>(entity).diameter = diameter;
				registry.Get<LightSphereComponent>(entity).tesselation = tesselation;
				throw;
			}
		};

	type.findAddProblem = [](const Scene& scene, Entity entity) -> std::string
		{
			if (!scene.GetRegistry().Has<PointLightComponent>(entity))
				return "A light sphere shows a point light, which the entity doesn't have";

			return FindMeshProblem(scene, entity);
		};

	type.add = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();

			MeshSource source;
			source.type = MeshSourceType::LightSphere;

			registry.Add<LightSphereComponent>(entity);
			registry.Remove<MeshSourceComponent>(entity);
			registry.Add<MeshSourceComponent>(entity).meshes.push_back(source);

			try
			{
				RemakeMeshes(scene, entity, context);
			}
			catch (...)
			{
				registry.Remove<LightSphereComponent>(entity);
				registry.Remove<MeshSourceComponent>(entity);
				throw;
			}
		};

	type.remove = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();

			registry.Remove<LightSphereComponent>(entity);
			registry.Remove<MeshSourceComponent>(entity);

			RemakeMeshes(scene, entity, context);
		};
}

void LiveMeshes::ExtendViewModel(ComponentType& type)
{
	type.add = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			scene.GetRegistry().Add<ViewModelComponent>(entity);

			try
			{
				RemakeTree(scene, entity, context);
			}
			catch (...)
			{
				scene.GetRegistry().Remove<ViewModelComponent>(entity);
				throw;
			}
		};

	type.remove = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			scene.GetRegistry().Remove<ViewModelComponent>(entity);

			try
			{
				RemakeTree(scene, entity, context);
			}
			catch (...)
			{
				scene.GetRegistry().Add<ViewModelComponent>(entity);
				throw;
			}
		};
}

void LiveMeshes::ExtendLevelsOfDetail(ComponentType& type)
{
	type.apply = [apply = type.apply](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();
			const std::vector<LodLevel> before = registry.Get<LodComponent>(entity).levels;

			apply(scene, entity, reader, context);

			const bool isSame = std::ranges::equal(before, registry.Get<LodComponent>(entity).levels, [](const LodLevel& first, const LodLevel& second)
				{
					return first.minScreenSize == second.minScreenSize && first.meshes == second.meshes;
				});

			const size_t meshCount = GetSourceCount(registry, entity);

			if (isSame || meshCount == 0)
				return;

			try
			{
				static_cast<void>(LevelOfDetail::GetMeshLevelMasks(registry.Get<LodComponent>(entity).levels, meshCount));
				RemakeMeshes(scene, entity, context);
			}
			catch (...)
			{
				registry.Get<LodComponent>(entity).levels = before;
				throw;
			}
		};

	type.findAddProblem = [](const Scene& scene, Entity entity) -> std::string
		{
			if (GetSourceCount(scene.GetRegistry(), entity) == 0)
				return "Levels of detail need meshes";

			return {};
		};

	// one level which shows all meshes
	type.add = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();

			LodComponent lod;
			LodLevel& level = lod.levels.emplace_back();

			for (unsigned int i = 0; i < GetSourceCount(registry, entity); i++)
				level.meshes.push_back(i);

			registry.Add<LodComponent>(entity, std::move(lod));

			try
			{
				RemakeMeshes(scene, entity, context);
			}
			catch (...)
			{
				registry.Remove<LodComponent>(entity);
				throw;
			}
		};

	type.remove = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();
			const LodComponent before = registry.Get<LodComponent>(entity);

			// all meshes would be drawn over each other
			for (const LodLevel& level : before.levels)
			{
				THROW_OBJECT_STATE_ERROR_IF("Levels of detail which show different meshes can't be removed",
					level.meshes.size() < GetSourceCount(registry, entity));
			}

			registry.Remove<LodComponent>(entity);

			try
			{
				RemakeMeshes(scene, entity, context);
			}
			catch (...)
			{
				registry.Add<LodComponent>(entity, before);
				throw;
			}
		};
}

void LiveMeshes::ExtendMaterialList(ComponentType& type)
{
	// it comes and goes with the meshes
	type.add = nullptr;
	type.remove = nullptr;

	type.apply = [apply = type.apply](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext& context)
		{
			Registry& registry = scene.GetRegistry();
			const std::vector<std::string> before = registry.Get<MaterialComponent>(entity).materials;

			apply(scene, entity, reader, context);

			const std::vector<std::string> after = registry.Get<MaterialComponent>(entity).materials;

			if (after == before)
				return;

			try
			{
				const size_t meshCount = GetSourceCount(registry, entity);

				THROW_INTERNAL_ERROR_IF("The entity needs one material for each mesh", meshCount != 0 && after.size() != meshCount);

				const std::unordered_set<std::string> names = scene.GetMaterialNames();

				for (size_t i = 0; i < after.size(); i++)
					if ((i >= before.size() || after[i] != before[i]) && !names.contains(after[i]))
					{
						const std::string problem = std::format("There is no material \"{}\"", after[i]);
						THROW_INTERNAL_ERROR(problem.c_str());
					}

				// one which needs more of the vertices than they have would only fail when it is drawn
				if (context.graphics != nullptr && meshCount != 0)
					for (const std::string& name : std::unordered_set<std::string>(after.begin(), after.end()))
						if (const std::optional<MaterialData> data = scene.FindMaterialData(name))
							if (const std::string problem = FindMaterialProblem(scene, entity, name, *data); !problem.empty())
							{
								THROW_INTERNAL_ERROR(problem.c_str());
							}

				if (meshCount != 0)
					RemakeMeshes(scene, entity, context);
			}
			catch (...)
			{
				registry.Get<MaterialComponent>(entity).materials = before;
				throw;
			}
		};
}
