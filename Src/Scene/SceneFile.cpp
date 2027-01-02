#include "SceneFile.h"
#include "Assets/AssetFile.h"
#include "Assets/AssetLibrary.h"
#include "Audio/AudioSystem.h"
#include "Physics/PhysicsShape.h"
#include "Scene/MeshReplacement.h"
#include "Physics/PhysicsWorld.h"
#include "Macros/ErrorMacros.h"
#include "Graphics/Core/Graphics.h"
#include "Scene/Material.h"
#include "Scene/AssetPreparation.h"
#include "Scene/ModelShapes.h"
#include "Scene/PhysicsJoints.h"
#include "Scene/PhysicsSleep.h"
#include "Scene/PreparationNeeds.h"
#include "Scene/SceneModelLoad.h"
#include "Scene/Scene.h"
#include "Scene/SceneActions.h"
#include "Scene/Prefab.h"
#include "Scene/SceneAssets.h"
#include "Scene/SceneContent.h"
#include "Scene/SceneTableTypes.h"
#include "Scene/SceneSurfaceTable.h"
#include "Scene/SceneTerrainTypes.h"
#include "Terrain/TerrainAssets.h"

#include "Components/DataComponents.h"
#include "Components/AnimatorComponent.h"
#include "Components/DestroyedComponent.h"
#include "Components/HierarchyComponent.h"
#include "Components/IdComponent.h"
#include "Components/MeshComponent.h"
#include "Components/MeshReplacementComponent.h"
#include "Components/MeshSourceComponent.h"
#include "Components/NameComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/RagdollComponent.h"
#include "Components/PrefabComponent.h"
#include "Components/SkinComponent.h"
#include "Components/TerrainComponent.h"
#include "Components/UnsavedComponent.h"
#include "Components/TransformComponent.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <unordered_set>

// The content: whether it has settings and those, materials, shapes, entities with their hierarchy, then the components
// of each entity, then the tables. Prefabs have no settings.

void Describe(EnumBuilder<ModelShapeType>& type)
{
	type.SetName("ModelShapeType");
	type.Value("Mesh", ModelShapeType::Mesh);
	type.Value("Convex", ModelShapeType::Convex);
	type.Value("ConvexParts", ModelShapeType::ConvexParts);
}

namespace
{
	// larger ids only come from damaged data, and counting on from them would wrap around
	constexpr std::uint64_t maxEntityId = 1ull << 62;

	struct SavedSettings
	{
		SceneEnvironment environment;
		PostProcessSettings postProcess;
		float timeScale = 1.0f;
	};

	struct SavedMaterial
	{
		std::string name;
		std::string filePath;
		bool isSkinned = false;
		MaterialProperties::MaterialProperties properties;
		std::vector<AssetPath> textures; // the maps, so that moved ones are found
	};

	struct SavedPart
	{
		std::uint32_t shape = 0; // index into the table of shapes, before the compound
		DirectX::XMFLOAT3 position = {};
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		std::optional<float> friction;
		std::optional<float> restitution;
	};

	// a shape of ModelShapes is made again from its model, without its triangles
	struct SavedModelShape
	{
		AssetPath model;
		float importScale = 1.0f;
		ModelShapeType type = ModelShapeType::Mesh;
		std::optional<DirectX::XMFLOAT3> rootScale;
	};

	struct SavedShape
	{
		PhysicsShapeType type = PhysicsShapeType::Box;
		DirectX::XMFLOAT3 halfExtents = {};
		float radius = 0.0f;
		float height = 0.0f;
		std::vector<DirectX::XMFLOAT3> points; // of convex shapes and meshes
		std::vector<std::uint32_t> indices;
		std::vector<SavedPart> parts;
		std::optional<SavedModelShape> model;

		// of height fields one of these, into the table of the file with that name
		std::optional<std::uint32_t> terrainTile; // the surface of that tile
		std::optional<std::uint32_t> heightField;
	};

	struct SavedEntity
	{
		std::uint64_t id = 0;
		std::string name;
		std::uint32_t nameIndex = 0;
		std::vector<std::uint64_t> children;
	};

	void Describe(TypeBuilder<SavedSettings>& type)
	{
		type.SetName("SceneSettings");
		type.Field("environment", &SavedSettings::environment);
		type.Field("postProcess", &SavedSettings::postProcess);
		type.Field("timeScale", &SavedSettings::timeScale).SetLimits(0.0, std::numeric_limits<float>::max());
	}

	void Describe(TypeBuilder<SavedMaterial>& type)
	{
		type.SetName("SceneMaterial");
		type.Field("name", &SavedMaterial::name);
		type.Field("filePath", &SavedMaterial::filePath);
		type.Field("isSkinned", &SavedMaterial::isSkinned);
		type.Field("properties", &SavedMaterial::properties);
		type.Field("textures", &SavedMaterial::textures);
	}

	void Describe(TypeBuilder<SavedPart>& type)
	{
		type.SetName("ShapePart");
		type.Field("shape", &SavedPart::shape);
		type.Field("position", &SavedPart::position);
		type.Field("rotation", &SavedPart::rotation);
		type.Field("friction", &SavedPart::friction);
		type.Field("restitution", &SavedPart::restitution);
	}

	void Describe(TypeBuilder<SavedModelShape>& type)
	{
		type.SetName("ModelShape");
		type.Field("model", &SavedModelShape::model);
		type.Field("importScale", &SavedModelShape::importScale);
		type.Field("type", &SavedModelShape::type);
		type.Field("rootScale", &SavedModelShape::rootScale);
	}

	void Describe(TypeBuilder<SavedShape>& type)
	{
		type.SetName("Shape");
		type.Field("type", &SavedShape::type);
		type.Field("halfExtents", &SavedShape::halfExtents);
		type.Field("radius", &SavedShape::radius);
		type.Field("height", &SavedShape::height);
		type.Field("points", &SavedShape::points);
		type.Field("indices", &SavedShape::indices);
		type.Field("parts", &SavedShape::parts);
		type.Field("model", &SavedShape::model);
		type.Field("terrainTile", &SavedShape::terrainTile);
		type.Field("heightField", &SavedShape::heightField);
	}

	// each shape once, the parts of a compound before it
	struct ShapeTable
	{
		std::vector<const PhysicsShape*> shapes;
		std::unordered_map<const PhysicsShape*, std::uint32_t> indices;
		std::unordered_map<const PhysicsShape*, ModelShapeDescription> models; // of those which come from a model

		// height fields, with the tile whose surface they are, if there is one
		struct HeightField
		{
			std::shared_ptr<const PhysicsHeightFieldShape> shape;
			std::shared_ptr<const TerrainTileData> tile;
		};

		std::unordered_map<const PhysicsShape*, HeightField> heightFields;
		std::vector<std::shared_ptr<const TerrainTileData>> tiles; // of the saved entities
		std::vector<std::shared_ptr<const PhysicsShape>> owners; // of the shapes, by index

		void Add(const std::shared_ptr<const PhysicsShape>& added, const TerrainComponent* terrain)
		{
			const PhysicsShape& shape = *added;

			if (indices.contains(&shape))
				return;

			if (shape.GetType() == PhysicsShapeType::HeightField)
			{
				HeightField field{ std::static_pointer_cast<const PhysicsHeightFieldShape>(added), nullptr };

				// the own collider of a changed tile follows it, also if that has not happened yet
				if (terrain != nullptr && terrain->tile != nullptr
					&& (terrain->collider == added || TerrainAssets::IsShapeOf(*field.shape, *terrain->tile)))
					field.tile = terrain->tile;
				else
				{
					const auto found = std::ranges::find_if(tiles, [&](const auto& tile) { return TerrainAssets::IsShapeOf(*field.shape, *tile); });

					if (found != tiles.end())
						field.tile = *found;
				}

				heightFields.emplace(&shape, std::move(field));
			}

			if (const std::optional<ModelShapeDescription> model = ModelShapes::FindDescription(shape))
				models.emplace(&shape, *model);
			else if (shape.GetType() == PhysicsShapeType::Compound)
				for (const PhysicsCompoundPart& part : static_cast<const PhysicsCompoundShape&>(shape).GetParts())
					Add(part.shape, terrain);

			indices.emplace(&shape, static_cast<std::uint32_t>(shapes.size()));
			shapes.push_back(&shape);
			owners.push_back(added);
		}
	};

	SavedShape ToSaved(const PhysicsShape& shape, const ShapeTable& table, SceneAssets& assets, SceneTableCollector& tables)
	{
		SavedShape saved;
		saved.type = shape.GetType();

		if (const auto found = table.models.find(&shape); found != table.models.end())
		{
			const ModelShapeDescription& model = found->second;

			saved.model = SavedModelShape{ assets.Save(model.path, AssetType::Model), model.importScale, model.type, model.rootScale };

			return saved;
		}

		switch (saved.type)
		{
			case PhysicsShapeType::Box:
				saved.halfExtents = static_cast<const PhysicsBoxShape&>(shape).GetHalfExtents();
				break;

			case PhysicsShapeType::Sphere:
				saved.radius = static_cast<const PhysicsSphereShape&>(shape).GetRadius();
				break;

			case PhysicsShapeType::Capsule:
				saved.radius = static_cast<const PhysicsCapsuleShape&>(shape).GetRadius();
				saved.height = static_cast<const PhysicsCapsuleShape&>(shape).GetHeight();
				break;

			case PhysicsShapeType::Pyramid:
				saved.halfExtents = static_cast<const PhysicsPyramidShape&>(shape).GetHalfExtents();
				break;

			case PhysicsShapeType::Convex:
				saved.points = static_cast<const PhysicsConvexShape&>(shape).GetPoints();
				break;

			case PhysicsShapeType::Mesh:
				saved.points = static_cast<const PhysicsMeshShape&>(shape).GetVertices();
				saved.indices = static_cast<const PhysicsMeshShape&>(shape).GetIndices();
				break;

			case PhysicsShapeType::Compound:
				for (const PhysicsCompoundPart& part : static_cast<const PhysicsCompoundShape&>(shape).GetParts())
					saved.parts.push_back({ table.indices.at(part.shape.get()), part.position, part.rotation, part.friction, part.restitution });
				break;

			case PhysicsShapeType::HeightField:
			{
				const ShapeTable::HeightField& field = table.heightFields.at(&shape);

				if (field.tile != nullptr)
					saved.terrainTile = tables.Add<TerrainTileTable>(field.tile);
				else
					saved.heightField = tables.Add<HeightFieldTable>(field.shape);
				break;
			}

			default:
				THROW_INTERNAL_ERROR("Unknown physics shape type");
		}

		return saved;
	}

	// bodies of these need something which takes long
	bool NeedsCooking(PhysicsShapeType type)
	{
		return type == PhysicsShapeType::Convex || type == PhysicsShapeType::Mesh || type == PhysicsShapeType::Pyramid;
	}

	constexpr const char* missingPhysics = "Scene has physics bodies, which need a physics world";

	// PhysX asserts on inertia which is not finite, so sizes of damaged data are kept in a sane range
	constexpr float smallestShapeSize = 0.0001f;
	constexpr float largestShapeSize = 1.0e6f;

	void CheckSize(float size)
	{
		THROW_INTERNAL_ERROR_IF("Size of a physics shape is out of range", !(size >= smallestShapeSize && size <= largestShapeSize));
	}

	void CheckPoint(const DirectX::XMFLOAT3& point)
	{
		for (const float value : { point.x, point.y, point.z })
		{
			THROW_INTERNAL_ERROR_IF("Point of a physics shape is out of range", !(std::fabs(value) <= largestShapeSize));
		}
	}

	void CheckShape(const SavedShape& shape)
	{
		if (shape.type == PhysicsShapeType::Box || shape.type == PhysicsShapeType::Pyramid)
		{
			CheckSize(shape.halfExtents.x);
			CheckSize(shape.halfExtents.y);
			CheckSize(shape.halfExtents.z);
		}

		if (shape.type == PhysicsShapeType::Sphere || shape.type == PhysicsShapeType::Capsule)
			CheckSize(shape.radius);

		if (shape.type == PhysicsShapeType::Capsule)
			CheckSize(shape.height);

		for (const DirectX::XMFLOAT3& point : shape.points)
			CheckPoint(point);

		for (const SavedPart& part : shape.parts)
			CheckPoint(part.position);
	}

	// 'shapes' are the ones before this one. The constructors check the rest
	std::shared_ptr<const PhysicsShape> CreateShape(const SavedShape& saved, const std::vector<std::shared_ptr<const PhysicsShape>>& shapes,
		const SceneTableContents* tables)
	{
		switch (saved.type)
		{
			case PhysicsShapeType::Box:
				return std::make_shared<PhysicsBoxShape>(saved.halfExtents);

			case PhysicsShapeType::Sphere:
				return std::make_shared<PhysicsSphereShape>(saved.radius);

			case PhysicsShapeType::Capsule:
				return std::make_shared<PhysicsCapsuleShape>(saved.radius, saved.height);

			case PhysicsShapeType::Pyramid:
				return std::make_shared<PhysicsPyramidShape>(saved.halfExtents);

			case PhysicsShapeType::Convex:
				return std::make_shared<PhysicsConvexShape>(saved.points);

			case PhysicsShapeType::Mesh:
				return std::make_shared<PhysicsMeshShape>(saved.points, saved.indices);

			case PhysicsShapeType::Compound:
			{
				std::vector<PhysicsCompoundPart> parts;

				// the parts were checked to come before. The constructor refuses compounds
				for (const SavedPart& part : saved.parts)
				{
					parts.push_back({ shapes[part.shape], part.position, part.rotation, part.friction, part.restitution });
				}

				return std::make_shared<PhysicsCompoundShape>(std::move(parts));
			}

			case PhysicsShapeType::HeightField:
			{
				THROW_INTERNAL_ERROR_IF("A height field has no data", tables == nullptr || (!saved.terrainTile && !saved.heightField));

				const SceneTableEntry& entry = saved.terrainTile ? tables->Get<TerrainTileTable>(*saved.terrainTile)
					: tables->Get<HeightFieldTable>(*saved.heightField);

				THROW_INTERNAL_ERROR_IF(entry.problem.c_str(), entry.object == nullptr);

				if (saved.terrainTile)
					return TerrainAssets::GetSharedShape(std::static_pointer_cast<const TerrainTileData>(entry.object));

				return std::static_pointer_cast<const PhysicsHeightFieldShape>(entry.object);
			}

			default:
				THROW_INTERNAL_ERROR("Unknown physics shape type");
		}
	}

	// nullptr and the reason for values which are refused, and for a model which can't be loaded
	std::shared_ptr<const PhysicsShape> TryCreateShape(const SavedShape& saved, const std::vector<std::shared_ptr<const PhysicsShape>>& shapes,
		SceneModelLoad& models, const SceneTableContents& tables, std::string& reason)
	{
		try
		{
			if (saved.model)
			{
				const std::string path = models.ResolveModel(saved.model->model);

				return ModelShapes::GetShared({ path, saved.model->importScale, saved.model->type, saved.model->rootScale },
					[&]() { return models.Require(path); });
			}

			CheckShape(saved);

			return CreateShape(saved, shapes, &tables);
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			reason = exception.GetErrorString();
		}
		catch (const ErrorHandler::Exception& exception)
		{
			reason = exception.what();
		}
		catch (const std::exception& exception)
		{
			reason = exception.what();
		}

		return nullptr;
	}

	template<class T>
	void ReadObject(ObjectReader& reader, T& object)
	{
		THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !reader.Read(object));
	}

	// a count of elements which take at least 'minSize' bytes each
	std::uint32_t ReadCount(ObjectReader& reader, size_t minSize)
	{
		const std::uint32_t count = reader.GetValues().ReadCount(minSize);

		THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !reader.IsValid());

		return count;
	}

	std::string ReadString(ObjectReader& reader)
	{
		std::string text = reader.GetValues().ReadString();

		THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !reader.IsValid());

		return text;
	}

	template<class T>
	T ReadValue(ObjectReader& reader)
	{
		const T value = reader.GetValues().Read<T>();

		THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !reader.IsValid());

		return value;
	}

	// components of types which are saved, but not in this state
	void ReportUnsaved(const Scene& scene, Entity entity, std::vector<std::string>& issues)
	{
		const Registry& registry = scene.GetRegistry();

		const auto report = [&](const char* name, const char* reason)
			{
				if (!ComponentTypes::Find(name)->has(registry, entity))
					issues.push_back(std::format("Entity {}: {} can't be saved, {}", scene.GetDisplayName(entity), name, reason));
			};

		// not for meshes which are taken away at the next update
		if (const MeshReplacementComponent* pending = registry.TryGet<MeshReplacementComponent>(entity);
			registry.Has<MeshComponent>(entity) && (pending == nullptr || !pending->meshes.empty()))
		{
			const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

			if (sources == nullptr || sources->meshes.size() != MeshReplacement::GetMeshCount(registry, entity))
				issues.push_back(std::format("Entity {}: MeshComponent can't be saved, its meshes have no MeshSourceComponent which fits them",
					scene.GetDisplayName(entity)));
		}

		if (registry.Has<AnimatorComponent>(entity))
			report("AnimatorComponent", "its animations don't come from a model");

		// what is saved of the animator is its clips, without a pose which code gives
		if (const RagdollComponent* ragdoll = registry.TryGet<RagdollComponent>(entity);
			ragdoll != nullptr && ragdoll->state != RagdollComponent::State::Animated)
			issues.push_back(std::format("Entity {}: a running ragdoll can't be saved", scene.GetDisplayName(entity)));
		else if (const AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(entity); animator != nullptr && animator->HasPose())
			issues.push_back(std::format("Entity {}: a pose given by code can't be saved", scene.GetDisplayName(entity)));

		if (registry.Has<SkinComponent>(entity))
			report("SkinComponent", "the entity has no mesh of a model");
	}

	// a material which can't be made, such as with a missing texture, is reported
	void CreateMaterial(Graphics& graphics, Scene& scene, const std::string& name, const MaterialData& data, std::vector<std::string>& issues)
	{
		if (scene.HasMaterial(name))
			return;

		std::string reason;

		try
		{
			scene.AddMaterial(name, std::make_shared<Material>(graphics, data.filePath, data.properties, data.isSkinned));

			return;
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			reason = exception.GetErrorString();
		}
		catch (const ErrorHandler::Exception& exception)
		{
			reason = exception.what();
		}
		catch (const std::exception& exception)
		{
			reason = exception.what();
		}

		issues.push_back(std::format("Material {} can't be made: {}", name, reason));
	}

	// throws unless the children form trees
	void CheckHierarchy(const std::vector<SavedEntity>& entities, const std::unordered_map<std::uint64_t, size_t>& indices)
	{
		constexpr size_t none = std::numeric_limits<size_t>::max();

		std::vector<size_t> parents(entities.size(), none);

		for (size_t i = 0; i < entities.size(); i++)
			for (const std::uint64_t child : entities[i].children)
			{
				const auto found = indices.find(child);

				THROW_INTERNAL_ERROR_IF("An entity has a child which doesn't exist", found == indices.end());
				THROW_INTERNAL_ERROR_IF("An entity is a child twice", parents[found->second] != none);

				parents[found->second] = i;
			}

		// 0 not visited, 1 on the path which is walked, 2 leads to a root
		std::vector<std::uint8_t> states(entities.size(), 0);
		std::vector<size_t> path;

		for (size_t i = 0; i < entities.size(); i++)
		{
			size_t current = i;

			for (; current != none && states[current] == 0; current = parents[current])
			{
				states[current] = 1;
				path.push_back(current);
			}

			THROW_INTERNAL_ERROR_IF("Entities are children of each other", current != none && states[current] == 1);

			for (const size_t visited : path)
				states[visited] = 2;

			path.clear();
		}
	}

	void TurnVelocities(Scene& scene, Entity entity, const DirectX::XMFLOAT4& from, const DirectX::XMFLOAT4& to)
	{
		const PhysicsComponent* physics = scene.GetRegistry().TryGet<PhysicsComponent>(entity);

		if (physics == nullptr || physics->body->GetMotionType() != PhysicsMotionType::Dynamic)
			return;

		PhysicsBody& body = *physics->body;

		// back by the saved rotation, then by the new one
		const DirectX::XMVECTOR turn = DirectX::XMQuaternionMultiply(DirectX::XMQuaternionConjugate(DirectX::XMLoadFloat4(&from)),
			DirectX::XMLoadFloat4(&to));

		DirectX::XMFLOAT3 linear = body.GetLinearVelocity();
		DirectX::XMFLOAT3 angular = body.GetAngularVelocity();

		DirectX::XMStoreFloat3(&linear, DirectX::XMVector3Rotate(DirectX::XMLoadFloat3(&linear), turn));
		DirectX::XMStoreFloat3(&angular, DirectX::XMVector3Rotate(DirectX::XMLoadFloat3(&angular), turn));

		body.SetLinearVelocity(linear);
		body.SetAngularVelocity(angular);
	}
}

SceneSaveResult SceneFile::Save(const Scene& scene, const AssetLibrary* library, const std::unordered_set<std::string>* leftOutMaterials)
{
	return Write(scene, Entity(), library, nullptr, leftOutMaterials);
}

SceneSaveResult SceneFile::Write(const Scene& scene, Entity prefabRoot, const AssetLibrary* library, FragmentContent* fragment,
	const std::unordered_set<std::string>* leftOutMaterials)
{
	const bool isPrefab = !prefabRoot.IsNull();
	const bool isPart = isPrefab || fragment != nullptr; // without settings, and only with what its entities use
	const Registry& registry = scene.GetRegistry();

	SceneSaveResult result;
	SceneAssets assets(library);

	std::vector<std::pair<std::uint64_t, Entity>> entities; // by id

	if (fragment != nullptr)
	{
		for (const Entity entity : fragment->entities)
			entities.emplace_back(registry.Get<IdComponent>(entity).id, entity);
	}
	else if (isPrefab)
	{
		std::vector<Entity> open = { prefabRoot };

		while (!open.empty())
		{
			const Entity entity = open.back();
			open.pop_back();

			if (!scene.IsAlive(entity))
				continue;

			entities.emplace_back(registry.Get<IdComponent>(entity).id, entity);

			const std::vector<Entity>& children = registry.Get<HierarchyComponent>(entity).children;
			open.insert(open.end(), children.begin(), children.end());
		}
	}
	else
	{
		registry.ForEach<IdComponent>([&](Entity entity, const IdComponent& id)
			{
				if (scene.IsAlive(entity) && !registry.Has<UnsavedComponent>(entity))
					entities.emplace_back(id.id, entity);
			});
	}

	std::ranges::sort(entities, {}, [](const auto& entry) { return entry.first; });

	// in a prefab only their order counts, so the same prefab comes out of each of its instances
	if (isPrefab)
		for (size_t i = 0; i < entities.size(); i++)
			entities[i].first = i;

	std::unordered_map<Entity, std::uint64_t> ids;

	for (const auto& [id, entity] : entities)
		ids.emplace(entity, id);

	// what is being written, for the issues of references
	Entity writtenEntity;
	const std::string* writtenType = nullptr;

	// references to entities which are not saved become null
	const auto toId = [&](Entity entity)
		{
			const auto found = ids.find(entity);

			if (found != ids.end())
				return found->second;

			// a fragment keeps the id, so that the reference is there again when it comes back
			if (fragment != nullptr && scene.IsAlive(entity))
				return registry.Get<IdComponent>(entity).id;

			if (isPrefab && writtenType != nullptr && scene.IsAlive(entity))
				result.issues.push_back(std::format("Entity {}: {} refers to {}, which is not part of the prefab",
					scene.GetDisplayName(writtenEntity), *writtenType, scene.GetDisplayName(entity)));

			return ObjectWriter::nullEntityId;
		};

	ObjectWriter writer(toId);
	PacketWriter& values = writer.GetValues();

	SceneTableCollector tables(assets);

	// settings
	values.Write(static_cast<std::uint8_t>(!isPart));

	if (!isPart)
	{
		writer.Write(SavedSettings{ scene.m_environment, scene.m_postProcess, scene.m_timeScale });
		values.Write(toId(scene.m_activeCamera));
	}

	// a prefab or fragment only has the materials of its entities
	std::unordered_set<std::string> usedMaterials;

	if (isPart)
		for (const auto& [id, entity] : entities)
			if (const MaterialComponent* component = registry.TryGet<MaterialComponent>(entity))
				usedMaterials.insert(component->materials.begin(), component->materials.end());

	// materials, the map is sorted by name
	{
		std::vector<SavedMaterial> materials;

		for (const auto& [name, data] : scene.GetMaterialData())
		{
			if ((isPart && !usedMaterials.contains(name)) || (leftOutMaterials != nullptr && leftOutMaterials->contains(name)))
				continue;

			materials.push_back({ name, data.filePath, data.isSkinned, data.properties, assets.SaveTextures(data) });

			// which texture it shows is kept in a table, the description of the properties leaves it out
			if (data.properties.renderTexture != nullptr)
				tables.Add<MaterialTextureTable>(std::make_shared<const SceneMaterialTexture>(SceneMaterialTexture{ name, data.properties.renderTexture, {} }));

			// its parameters may have been changed since the material was added. One whose shader isn't registered is
			// drawn with the standard surface, its own is only in the data
			if (!data.properties.surface.shader.empty())
			{
				const auto material = scene.m_materials.find(name);
				const bool isMade = material != scene.m_materials.end() && !material->second->GetProperties().surface.shader.empty();

				tables.Add<SurfaceMaterialTable>(std::make_shared<const SceneSurfaceMaterial>(SceneSurfaceMaterial{ name,
					isMade ? material->second->GetProperties().surface : data.properties.surface }));
			}
		}

		values.Write(static_cast<std::uint32_t>(materials.size()));

		for (const SavedMaterial& material : materials)
			writer.Write(material);
	}

	// shapes
	ShapeTable shapes;

	for (const auto& [id, entity] : entities)
		if (const TerrainComponent* terrain = registry.TryGet<TerrainComponent>(entity); terrain != nullptr && terrain->tile != nullptr)
			shapes.tiles.push_back(terrain->tile);

	for (const auto& [id, entity] : entities)
		if (const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity))
			shapes.Add(physics->description.shape, registry.TryGet<TerrainComponent>(entity));

	values.Write(static_cast<std::uint32_t>(shapes.shapes.size()));

	for (const PhysicsShape* shape : shapes.shapes)
		writer.Write(ToSaved(*shape, shapes, assets, tables));

	// entities
	values.Write(static_cast<std::uint32_t>(entities.size()));

	for (const auto& [id, entity] : entities)
	{
		const NameComponent& name = registry.Get<NameComponent>(entity);

		values.Write(id);
		values.WriteString(name.name);
		values.Write(static_cast<std::uint32_t>(isPrefab ? 0 : name.index));

		std::vector<std::uint64_t> children;

		for (const Entity child : registry.Get<HierarchyComponent>(entity).children)
			if (ids.contains(child))
				children.push_back(ids.at(child));

		values.WriteArray(children);
	}

	// components: the names which are used, then those of each entity
	{
		const std::vector<ComponentType> table = ComponentTypes::GetAllWithUnknown(registry, result.issues);
		std::vector<std::vector<std::uint32_t>> used(entities.size()); // indices into the table
		std::vector<std::uint32_t> nameIndices(table.size(), UINT32_MAX);

		ComponentSaveContext context(scene, writer, shapes.indices, assets, tables, result.issues);
		const std::string& prefabName = GetType<PrefabComponent>().GetName();

		context.isPrefab = isPrefab;

		// as toId does it
		context.isKept = [&](Entity entity) { return ids.contains(entity) || (fragment != nullptr && scene.IsAlive(entity)); };

		for (size_t i = 0; i < entities.size(); i++)
			for (std::uint32_t type = 0; type < table.size(); type++)
				// a prefab which is made from an instance doesn't become its own origin
				if (table[type].has(registry, entities[i].second) && !(entities[i].second == prefabRoot && table[type].name == prefabName)
					&& (!table[type].canWrite || table[type].canWrite(context, entities[i].second)))
				{
					used[i].push_back(type);
					nameIndices[type] = 0;
				}

		std::vector<const std::string*> names;

		for (std::uint32_t type = 0; type < table.size(); type++)
			if (nameIndices[type] != UINT32_MAX)
			{
				nameIndices[type] = static_cast<std::uint32_t>(names.size());
				names.push_back(&table[type].name);
			}

		values.Write(static_cast<std::uint32_t>(names.size()));

		for (const std::string* name : names)
			values.WriteString(*name);

		for (size_t i = 0; i < entities.size(); i++)
		{
			const Entity entity = entities[i].second;

			values.Write(static_cast<std::uint32_t>(used[i].size()));

			for (const std::uint32_t type : used[i])
			{
				values.Write(nameIndices[type]);

				writtenEntity = entity;
				writtenType = &table[type].name;
				table[type].write(context, entity);
				writtenType = nullptr;
			}

			ReportUnsaved(scene, entity, result.issues);
		}

		std::vector<Entity> written;

		for (const auto& [id, entity] : entities)
			written.push_back(entity);

		PhysicsJoints::ReportUnsaved(scene, written, result.issues);
	}

	SceneActions::ReportUnsaved(scene, entities, !isPart, result.issues);

	// last, as the components fill them
	tables.Write(values);

	if (fragment != nullptr)
	{
		fragment->tables = tables.GetContents();

		// a changed tile changes on with its entity, so the fragment keeps how it is now
		for (SceneTableEntry& entry : fragment->tables.ChangeEntries<TerrainTileTable>())
		{
			const auto tile = std::static_pointer_cast<TerrainTileData>(entry.object);

			if (tile->changes.GetRevision() == 0)
				continue;

			const auto copy = std::make_shared<TerrainTileData>(*tile);
			copy->changes = {};
			entry.object = copy;
		}

		fragment->shapes = std::move(shapes.owners);

		// these follow their tiles
		for (std::shared_ptr<const PhysicsShape>& shape : fragment->shapes)
			if (shape->GetType() == PhysicsShapeType::HeightField)
				shape = nullptr;
	}

	result.data = writer.Finish();

	return result;
}

struct SceneContent::Data
{
	// what depends on what a load has
	struct Tables
	{
		const Graphics* graphics = nullptr;
		std::uint64_t audio = 0; // instance of the audio system, 0 without one
		const AssetLibrary* assets = nullptr;
		SceneTableContents contents;
		std::vector<std::string> materialIssues;
		std::unordered_map<std::string, std::shared_ptr<RenderTexture>> materialTextures;
		std::unordered_set<std::string> leftOutMaterials;
	};

	// stands behind the values which were read so far, and has the names of the content
	explicit Data(std::span<const std::byte> data)
		:
		components(data),
		tableValues(components.GetValues())
	{}

	Data(const Data&) = delete;
	Data(Data&&) = delete;
	Data& operator=(const Data&) = delete;
	Data& operator=(Data&&) = delete;

	bool hasSettings = false;
	SavedSettings settings;
	std::uint64_t activeCameraId = 0;
	std::vector<SavedMaterial> materials;
	std::vector<std::shared_ptr<const SavedShape>> savedShapes; // shared with the jobs which make shapes
	std::vector<std::string> damagedShapes; // why a saved shape can't be used, empty for the others
	std::vector<SavedEntity> entities;
	// for each entity the last one which has to be created with it: of its hierarchy, and what its components refer to
	std::vector<size_t> reach;
	std::vector<std::string> typeNames;
	std::vector<std::uint32_t> usedTypes; // indices of the type names which a component has
	size_t rootCount = 0;

	ObjectReader components; // stands before the components
	PacketReader tableValues; // stands behind them

	// made by the first Create. A shape which is refused is null, with its reason
	bool hasShapes = false;
	std::vector<std::shared_ptr<const PhysicsShape>> shapes;
	std::vector<std::string> shapeIssues;

	std::vector<std::shared_ptr<const PhysicsShape>> preparedShapes; // by index, null where none was made ahead
	std::optional<SceneTableContents> keptTables; // of a fragment, instead of reading them
	SceneModelLoad models;
	std::vector<std::unique_ptr<Tables>> tables;

	void CreateShapes(const SceneTableContents& contents);
	const Tables& GetTables(const SceneLoadContext& load, SceneAssets& assets);
};

SceneContent::SceneContent(std::span<const std::byte> data)
	:
	m_data(std::make_unique<Data>(data))
{
	ObjectReader& reader = m_data->components;

	THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !reader.IsValid());

	const std::uint8_t hasSettings = ReadValue<std::uint8_t>(reader);

	THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", hasSettings > 1);

	m_data->hasSettings = hasSettings != 0;

	if (m_data->hasSettings)
	{
		ReadObject(reader, m_data->settings);
		m_data->activeCameraId = ReadValue<std::uint64_t>(reader);
	}

	m_data->materials.resize(ReadCount(reader, sizeof(std::uint32_t)));

	for (SavedMaterial& material : m_data->materials)
		ReadObject(reader, material);

	{
		const std::uint32_t count = ReadCount(reader, sizeof(std::uint32_t));

		for (std::uint32_t i = 0; i < count; i++)
		{
			const size_t issueCount = reader.GetIssues().size();

			SavedShape shape;
			ReadObject(reader, shape);

			for (const SavedPart& part : shape.parts)
			{
				THROW_INTERNAL_ERROR_IF("Part of a compound shape doesn't come before it", part.shape >= m_data->savedShapes.size());
			}

			// a shape with other values would be another one without anyone noticing
			m_data->damagedShapes.emplace_back(reader.GetIssues().size() != issueCount ? "a physics shape is damaged" : "");
			m_data->savedShapes.push_back(std::make_shared<const SavedShape>(std::move(shape)));
		}
	}

	std::vector<SavedEntity>& entities = m_data->entities;
	entities.resize(ReadCount(reader, sizeof(std::uint64_t) + 3 * sizeof(std::uint32_t)));

	std::unordered_map<std::uint64_t, size_t> entityIndices;
	size_t childCount = 0;

	for (size_t i = 0; i < entities.size(); i++)
	{
		SavedEntity& entity = entities[i];

		entity.id = ReadValue<std::uint64_t>(reader);
		entity.name = ReadString(reader);
		entity.nameIndex = ReadValue<std::uint32_t>(reader);
		entity.children.resize(ReadCount(reader, sizeof(std::uint64_t)));
		childCount += entity.children.size();

		for (std::uint64_t& child : entity.children)
			child = ReadValue<std::uint64_t>(reader);

		THROW_INTERNAL_ERROR_IF("An id of an entity is too large", entity.id >= maxEntityId);
		THROW_INTERNAL_ERROR_IF("A name index is too large", entity.nameIndex == UINT32_MAX);
		THROW_INTERNAL_ERROR_IF("Ids of entities appear twice or are not in order", i > 0 && entity.id <= entities[i - 1].id);

		entityIndices.emplace(entity.id, i);
	}

	CheckHierarchy(entities, entityIndices);
	m_data->rootCount = entities.size() - childCount;

	m_data->typeNames.resize(ReadCount(reader, sizeof(std::uint32_t)));

	for (std::string& name : m_data->typeNames)
		name = ReadString(reader);

	// a copy walks over the components, to check them and to get to the tables behind them
	{
		ObjectReader scan = reader;
		std::vector<bool> isUsed(m_data->typeNames.size(), false);
		std::vector<std::uint64_t> referenced;
		std::vector<size_t>& reach = m_data->reach;
		reach.resize(entities.size());

		for (size_t i = 0; i < entities.size(); i++)
		{
			reach[i] = i;
			const std::uint32_t count = ReadCount(scan, 2 * sizeof(std::uint32_t));

			for (std::uint32_t j = 0; j < count; j++)
			{
				const std::uint32_t index = ReadValue<std::uint32_t>(scan);

				THROW_INTERNAL_ERROR_IF("A component has a type which doesn't exist", index >= m_data->typeNames.size());

				const bool isJoints = m_data->typeNames[index] == PhysicsJoints::typeName;

				referenced.clear();
				scan.Skip(referenced);

				THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !scan.IsValid());

				for (const std::uint64_t id : referenced)
					if (const auto found = entityIndices.find(id); found != entityIndices.end())
					{
						reach[i] = (std::max)(reach[i], found->second);

						// a body must not move on its own before its joint is there, also one which comes earlier
						if (isJoints)
							reach[found->second] = (std::max)(reach[found->second], i);
					}

				if (!isUsed[index])
				{
					isUsed[index] = true;
					m_data->usedTypes.push_back(index);
				}
			}
		}

		m_data->tableValues = scan.GetValues();
	}

	// a hierarchy is created as a whole
	{
		std::vector<size_t> parents(entities.size(), SIZE_MAX);

		for (size_t i = 0; i < entities.size(); i++)
			for (const std::uint64_t child : entities[i].children)
				parents[entityIndices.at(child)] = i;

		std::vector<size_t> roots(entities.size());
		std::vector<size_t> lastOfTree(entities.size(), 0);

		for (size_t i = 0; i < entities.size(); i++)
		{
			size_t root = i;

			while (parents[root] != SIZE_MAX)
				root = parents[root];

			roots[i] = root;
			lastOfTree[root] = i;
		}

		for (size_t i = 0; i < entities.size(); i++)
			m_data->reach[i] = (std::max)(m_data->reach[i], lastOfTree[roots[i]]);
	}
}

SceneContent::~SceneContent() = default;

bool SceneContent::HasSettings() const
{
	return m_data->hasSettings;
}

size_t SceneContent::GetRootCount() const
{
	return m_data->rootCount;
}

std::string SceneContent::GetExceptionReason()
{
	try
	{
		throw;
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		return exception.GetErrorString();
	}
	catch (const ErrorHandler::Exception& exception)
	{
		return exception.what();
	}
	catch (const std::exception& exception)
	{
		return exception.what();
	}
}

void SceneContent::Data::CreateShapes(const SceneTableContents& contents)
{
	if (hasShapes)
		return;

	shapes.clear();
	shapeIssues.clear();

	for (size_t i = 0; i < savedShapes.size(); i++)
	{
		const SavedShape& shape = *savedShapes[i];
		std::string reason = damagedShapes[i];

		for (const SavedPart& part : shape.parts)
			if (reason.empty() && shapes[part.shape] == nullptr)
				reason = shapeIssues[part.shape];

		std::shared_ptr<const PhysicsShape> createdShape;

		if (reason.empty() && i < preparedShapes.size())
			createdShape = preparedShapes[i];

		if (reason.empty() && createdShape == nullptr)
			createdShape = TryCreateShape(shape, shapes, models, contents, reason);

		shapes.push_back(std::move(createdShape));
		shapeIssues.push_back(std::move(reason));
	}

	hasShapes = true;
}

const SceneContent::Data::Tables& SceneContent::Data::GetTables(const SceneLoadContext& load, SceneAssets& assets)
{
	const std::uint64_t audio = load.audio != nullptr ? load.audio->GetInstanceId() : 0;

	for (const std::unique_ptr<Tables>& entry : tables)
		if (entry->graphics == load.graphics && entry->audio == audio && entry->assets == load.assets)
			return *entry;

	std::unique_ptr<Tables> result = std::make_unique<Tables>();
	result->graphics = load.graphics;
	result->audio = audio;
	result->assets = load.assets;

	if (keptTables)
		result->contents = *keptTables;
	else
	{
		PacketReader values = tableValues;
		result->contents = SceneTableContents::Read(values, load, assets);
	}

	// materials which show a render texture
	for (const SceneTableEntry& entry : result->contents.GetEntries<MaterialTextureTable>())
	{
		THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", entry.object == nullptr);

		const SceneMaterialTexture& link = *std::static_pointer_cast<SceneMaterialTexture>(entry.object);
		const auto found = std::ranges::find(materials, link.material, &SavedMaterial::name);

		THROW_INTERNAL_ERROR_IF("A material which shows a render texture doesn't exist", found == materials.end());

		if (link.texture != nullptr)
			result->materialTextures.emplace(link.material, link.texture);
		else
		{
			result->materialIssues.push_back(std::format("Material {} was left out: {}", link.material, link.problem));
			result->leftOutMaterials.insert(link.material);
		}
	}

	tables.push_back(std::move(result));

	return *tables.back();
}

// creates the entities of a content in one go, or in steps of groups of entities which belong together
class SceneContent::Builder
{
public:
	// in steps it is always added to the scene, and there is no placement
	Builder(SceneContent& content, Scene& scene, const SceneLoadContext& load, const PrefabPlacement* placement, SceneLoadResult& result, bool isStepped,
		const FragmentPlacement* fragment = nullptr);

	Builder(const Builder&) = delete;
	Builder& operator=(const Builder&) = delete;

public:
	// checks what can be checked before anything is created, then creates the entities. In steps only their handles
	void Start();

	// the next group of entities which are whole together, or all without steps. The last one finishes
	void CreateNext(bool canMeshesWait);

	bool IsStarted() const;
	bool IsDone() const;
	float GetProgress() const;

	// these are not removed by Cancel and not part of the result
	void Release(const std::unordered_set<Entity>& entities);

	// removes what was created, unless it is done
	void Cancel();

private:
	void Activate(size_t index);
	void AttachToParents();
	void ReadComponents(size_t index);
	void AddMaterials();
	void RunAfterComponents();
	void RestoreGravity();
	void RestoreSleep(bool isHeld);
	void Finish();

private:
	Data& m_data;
	Scene& m_scene;
	const SceneLoadContext m_load;
	const PrefabPlacement* m_pPlacement;
	SceneLoadResult& m_result;
	const bool m_isStepped;
	const FragmentPlacement* m_pFragment;

	SceneAssets m_assets;
	std::vector<std::pair<const std::string*, const ComponentType*>> m_types;
	const Data::Tables* m_pTables = nullptr;
	bool m_isRestored = false;

	std::unordered_map<std::uint64_t, Entity> m_created; // by the ids of the content
	std::vector<std::pair<std::uint64_t, unsigned int>> m_ids; // in steps: id and name index of each entity
	ObjectReader m_reader;
	size_t m_issueCount = 0;
	std::optional<ComponentLoadContext> m_context;
	std::vector<std::uint32_t> m_silenced; // components which were left out for a missing audio system, by type

	std::vector<Entity> m_withoutGravity; // dynamic bodies, until everything they may rest on is there
	std::unordered_set<Entity> m_sleeping; // in steps: those which slept when they were saved, held until the end
	std::unordered_set<Entity> m_released;

	size_t m_next = 0;
	bool m_isStarted = false;
	bool m_isDone = false;
};

SceneContent::Builder::Builder(SceneContent& content, Scene& scene, const SceneLoadContext& load, const PrefabPlacement* placement,
	SceneLoadResult& result, bool isStepped, const FragmentPlacement* fragment)
	:
	m_data(*content.m_data),
	m_scene(scene),
	m_load(load),
	m_pPlacement(placement),
	m_result(result),
	m_isStepped(isStepped),
	m_pFragment(fragment),
	m_assets(load.assets),
	m_reader(content.m_data->components)
{

}

void SceneContent::Builder::Start()
{
	Data& data = m_data;

	data.models.Begin(m_assets);

	// everything which can be checked is checked before anything is created
	m_types.resize(data.typeNames.size());

	for (size_t i = 0; i < m_types.size(); i++)
		m_types[i] = { &data.typeNames[i], ComponentTypes::Find(data.typeNames[i]) };

	for (const std::uint32_t index : data.usedTypes)
	{
		const ComponentType* type = m_types[index].second;

		THROW_OBJECT_STATE_ERROR_IF(missingPhysics, type != nullptr && type->needsPhysics && m_load.physics == nullptr);
	}

	// before anything is created, since damaged tables throw
	m_pTables = &data.GetTables(m_load, m_assets);

	// height fields take their data from the tables
	data.CreateShapes(m_pTables->contents);

	m_isRestored = m_pPlacement == nullptr && !m_load.isAdditive && data.hasSettings && m_scene.GetRegistry().GetEntityCount() == 0;

	m_reader.SetIdToEntity([this](std::uint64_t id)
		{
			const auto found = m_created.find(id);

			if (found != m_created.end())
				return found->second;

			// what the fragment refers to outside of itself
			if (m_pFragment != nullptr)
				if (const auto outside = m_pFragment->living->find(id); outside != m_pFragment->living->end())
					return outside->second;

			return Entity();
		});

	// entities and hierarchy
	m_result.entities.reserve(data.entities.size());

	for (const SavedEntity& saved : data.entities)
	{
		Entity entity;

		if (m_isStepped)
		{
			// ids and names as if they were all created now. The handles are nothing to anyone until they are activated
			m_ids.emplace_back(m_scene.m_nextId++, m_scene.m_nameCounters[saved.name]++);
			entity = m_scene.m_registry.Create();
		}
		else
			entity = m_isRestored || (m_pFragment != nullptr && m_pFragment->keepsIds)
				? m_scene.AddEntity(saved.name, saved.id, saved.nameIndex) : m_scene.CreateEntity(saved.name);

		m_result.entities.push_back(entity);
		m_created.emplace(saved.id, entity);
	}

	if (!m_isStepped)
		for (const SavedEntity& saved : data.entities)
			for (const std::uint64_t child : saved.children)
				m_scene.SetParent(m_created.at(child), m_created.at(saved.id));

	// components
	// issues of the settings, materials and shapes
	m_result.issues = m_reader.GetIssues();
	m_result.issues.insert(m_result.issues.end(), m_pTables->materialIssues.begin(), m_pTables->materialIssues.end());
	m_issueCount = m_reader.GetIssues().size();

	// before the components, since some of them need the place of the entity in the world
	if (m_pFragment != nullptr)
		AttachToParents();

	m_context.emplace(m_scene, m_reader, m_load, data.shapes, data.shapeIssues, data.models, m_pTables->contents, m_result.issues);
	m_silenced.resize(m_types.size(), 0);

	// before the meshes which refer to them are drawn
	if (m_isStepped)
		AddMaterials();

	m_isStarted = true;
}

void SceneContent::Builder::AttachToParents()
{
	for (const FragmentPlacement::Root& root : m_pFragment->roots)
	{
		if (root.parent == ObjectWriter::nullEntityId)
			continue;

		const Entity entity = m_created.at(root.id);
		const auto parent = m_pFragment->living->find(root.parent);

		if (parent == m_pFragment->living->end())
		{
			m_result.issues.push_back(std::format("Entity {}: its parent is missing, it has none now", m_scene.GetDisplayName(entity)));
			continue;
		}

		m_scene.SetParent(entity, parent->second);

		// a copy stays at the end
		if (!m_pFragment->keepsIds)
			continue;

		std::vector<Entity>& children = m_scene.GetRegistry().Get<HierarchyComponent>(parent->second).children;
		children.pop_back();

		auto position = children.begin();

		// without those which are destroyed, but not removed yet
		for (size_t place = 0; position != children.end() && place < root.place; ++position)
			if (m_scene.IsAlive(*position))
				place++;

		children.insert(position, entity);
	}
}

void SceneContent::Builder::Activate(size_t index)
{
	const Entity entity = m_result.entities[index];

	// the game can have destroyed it, through a component of another entity which refers to it
	if (m_scene.IsAlive(entity))
		m_scene.SetUpEntity(entity, m_data.entities[index].name, m_ids[index].first, m_ids[index].second);
}

void SceneContent::Builder::ReadComponents(size_t index)
{
	const Entity entity = m_result.entities[index];
	ComponentLoadContext& context = *m_context;

	const bool isThere = m_scene.IsAlive(entity);

	const std::uint32_t count = ReadCount(m_reader, 2 * sizeof(std::uint32_t));

	for (std::uint32_t j = 0; j < count; j++)
	{
		const std::uint32_t typeIndex = ReadValue<std::uint32_t>(m_reader);
		const auto& [name, type] = m_types[typeIndex];

		if (!isThere)
			m_reader.Skip();
		else if (type != nullptr && type->needsAudio && m_load.audio == nullptr)
		{
			m_reader.Skip();
			m_silenced[typeIndex]++;
		}
		else if (type == nullptr)
		{
			if (m_load.keepsUnknownComponents)
				DataComponentTypes::CreateUnknown(*name).read(context, entity);
			else
				m_reader.Skip();

			// a fragment keeps all of them, so nothing is lost
			if (m_pFragment == nullptr)
				m_result.issues.push_back(std::format("Entity {}: component {} is not known", m_scene.GetDisplayName(entity), *name));
		}
		else
			type->read(context, entity);

		THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !m_reader.IsValid());

		for (; m_issueCount < m_reader.GetIssues().size(); m_issueCount++)
			m_result.issues.push_back(std::format("Entity {}: {}", m_scene.GetDisplayName(entity), m_reader.GetIssues()[m_issueCount]));
	}
}

void SceneContent::Builder::CreateNext(bool canMeshesWait)
{
	const size_t count = m_data.entities.size();
	const size_t first = m_next;
	size_t end = count;

	if (m_isStepped && first < count)
	{
		// up to the entity which nothing before it reaches past
		size_t reach = first;

		for (end = first; end <= reach; end++)
			reach = (std::max)(reach, m_data.reach[end]);
	}

	const std::span<const Entity> group = std::span<const Entity>(m_result.entities).subspan(first, end - first);

	if (m_isStepped)
	{
		for (size_t i = first; i < end; i++)
			Activate(i);

		for (size_t i = first; i < end; i++)
			for (const std::uint64_t child : m_data.entities[i].children)
				if (const Entity parent = m_result.entities[i], entity = m_created.at(child); m_scene.IsAlive(parent) && m_scene.IsAlive(entity))
					m_scene.SetParent(entity, parent);
	}

	for (size_t i = first; i < end; i++)
		ReadComponents(i);

	m_next = end;

	if (m_isStepped)
	{
		RunAfterComponents();

		for (const std::function<void()>& function : m_context->afterBodies)
			function();

		m_context->afterBodies.clear();

		Registry& registry = m_scene.GetRegistry();

		if (m_load.graphics != nullptr)
		{
			std::vector<Entity> alive;

			for (const Entity entity : group)
				if (m_scene.IsAlive(entity))
					alive.push_back(entity);

			m_data.models.CreateMeshes(*m_load.graphics, *m_context, alive);

			for (const Entity entity : alive)
				if (MeshComponent* mesh = registry.TryGet<MeshComponent>(entity))
					mesh->canWait = canMeshesWait;
		}

		// what a body rests on may only come with a later step
		for (const Entity entity : group)
			if (PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity);
				physics != nullptr && physics->body->GetMotionType() == PhysicsMotionType::Dynamic && physics->body->GetGravityEnabled() && end < count)
			{
				physics->body->SetGravityEnabled(false);
				m_withoutGravity.push_back(entity);
			}

		// what holds them may only come with a later group, until then they must not move
		RestoreSleep(end < count);
	}

	if (m_next == count)
		Finish();
}

void SceneContent::Builder::AddMaterials()
{
	// materials which are there are never changed
	for (const SavedMaterial& material : m_data.materials)
	{
		if (m_scene.HasMaterial(material.name) || (m_load.graphics == nullptr && m_scene.GetMaterialData().contains(material.name))
			|| m_pTables->leftOutMaterials.contains(material.name))
			continue;

		MaterialData materialData{ material.filePath, material.properties, material.isSkinned };

		if (const auto found = m_pTables->materialTextures.find(material.name); found != m_pTables->materialTextures.end())
			materialData.properties.renderTexture = found->second;

		m_assets.ResolveTextures(material.textures, materialData);
		ApplySurfaceMaterial(m_pTables->contents, material.name, materialData);

		// without Graphics the data is only kept, so that saving it again doesn't lose the shader
		if (m_load.graphics == nullptr)
		{
			m_scene.AddMaterialData(material.name, std::move(materialData));
			continue;
		}

		MaterialData drawn = materialData;

		if (std::string issue = RemoveMissingSurfaceShader(material.name, drawn); !issue.empty())
			m_result.issues.push_back(std::move(issue));

		// what keeps unknown things keeps the shader too, only the material which draws has the standard surface
		m_scene.AddMaterialData(material.name, m_load.keepsUnknownComponents ? std::move(materialData) : drawn);
		CreateMaterial(*m_load.graphics, m_scene, material.name, drawn, m_result.issues);
	}
}

void SceneContent::Builder::RunAfterComponents()
{
	for (const std::function<void()>& function : m_context->afterComponents)
		function();

	m_context->afterComponents.clear();
}

void SceneContent::Builder::RestoreGravity()
{
	Registry& registry = m_scene.GetRegistry();

	const auto findBody = [&registry](Entity entity) -> PhysicsBody*
		{
			PhysicsComponent* physics = registry.IsValid(entity) ? registry.TryGet<PhysicsComponent>(entity) : nullptr;

			return physics != nullptr ? physics->body.get() : nullptr;
		};

	// those which slept when they were saved and were left alone since
	std::unordered_set<Entity> sleepers;

	for (const Entity entity : m_sleeping)
		if (const PhysicsBody* body = findBody(entity); body != nullptr && body->IsSleeping())
			sleepers.insert(entity);

	for (const Entity entity : m_withoutGravity)
		if (PhysicsBody* body = findBody(entity))
		{
			body->SetGravityEnabled(true);

			if (!sleepers.contains(entity))
				body->WakeUp(); // it can have fallen asleep meanwhile
		}

	// also those without gravity: what they touch has to be found
	for (const Entity entity : sleepers)
		findBody(entity)->RestoreSleep();

	m_withoutGravity.clear();
	m_sleeping.clear();
}

void SceneContent::Builder::RestoreSleep(bool isHeld)
{
	// instances and copies are at another place, where nothing may be below them
	if (m_pPlacement == nullptr && (m_pFragment == nullptr || m_pFragment->keepsIds))
		for (const Entity entity : m_context->sleeping)
		{
			if (!isHeld)
				PhysicsSleep::Restore(m_scene, entity);
			else if (PhysicsComponent* physics = m_scene.GetRegistry().TryGet<PhysicsComponent>(entity))
			{
				physics->body->PutToSleep();
				m_sleeping.insert(entity);
			}
		}

	m_context->sleeping.clear();
}

void SceneContent::Builder::Finish()
{
	const Data& data = m_data;

	// once for each type, a level can have many sounds
	for (size_t i = 0; i < m_silenced.size(); i++)
		if (m_silenced[i] != 0)
			m_result.issues.push_back(std::format("{} components of type {} were left out, there is no audio system", m_silenced[i], *m_types[i].first));

	// what is left are the tables
	THROW_INTERNAL_ERROR_IF("There is data after the end of the scene", m_reader.GetValues().GetRemaining() != m_data.tableValues.GetRemaining());

	if (!m_isStepped)
	{
		// an instance is put at its place before bodies and sounds are made there
		DirectX::XMFLOAT4 savedRotation = {};

		if (m_pPlacement != nullptr)
		{
			const auto isRoot = [this](Entity entity) { return m_scene.GetRegistry().Get<HierarchyComponent>(entity).parent.IsNull(); };
			const Entity root = *std::ranges::find_if(m_result.entities, isRoot);
			TransformComponent& transform = m_scene.GetRegistry().Get<TransformComponent>(root);
			DirectX::XMStoreFloat4(&savedRotation, transform.GetQuaternionRotation());

			PhysicsPose saved{ transform.GetPosition(), savedRotation };
			PhysicsPose placed = saved;

			if (m_pPlacement->position)
			{
				transform.SetPosition(*m_pPlacement->position);
				placed.position = *m_pPlacement->position;
			}

			if (m_pPlacement->rotation)
			{
				transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&*m_pPlacement->rotation));
				placed.rotation = *m_pPlacement->rotation;
			}

			// exactly where it was saved, what is in the world stays bit for bit
			if (std::memcmp(&saved, &placed, sizeof(PhysicsPose)) != 0)
				m_context->placementMove.emplace(saved, placed);

			if (!m_pPlacement->parent.IsNull())
				m_scene.SetParent(root, m_pPlacement->parent);

			m_result.roots.push_back(root);
		}

		RunAfterComponents();

		// velocities turn with the root, which alone can have a body
		if (m_pPlacement != nullptr && m_pPlacement->rotation)
			TurnVelocities(m_scene, m_result.roots.front(), savedRotation, *m_pPlacement->rotation);

		for (const std::function<void()>& function : m_context->afterBodies)
			function();

		// after the joints, which wake their bodies
		RestoreSleep(false);

		// settings and materials last, so that a failed load doesn't change them. Nothing from here on throws for bad content
		AddMaterials();

		// after the materials which the meshes refer to
		if (m_load.graphics != nullptr)
			m_data.models.CreateMeshes(*m_load.graphics, *m_context, m_result.entities);
	}

	// without what was given away or destroyed since
	if (m_isStepped)
		std::erase_if(m_result.entities, [this](Entity entity) { return m_released.contains(entity) || !m_scene.IsAlive(entity); });

	// also those which are below a parent again
	if (m_pFragment != nullptr)
	{
		for (const FragmentPlacement::Root& root : m_pFragment->roots)
			m_result.roots.push_back(m_created.at(root.id));

		std::ranges::sort(m_result.roots, {}, [this](Entity entity) { return m_scene.GetRegistry().Get<IdComponent>(entity).id; });
	}
	else if (m_pPlacement == nullptr)
		for (const Entity entity : m_result.entities)
			if (m_scene.GetRegistry().Get<HierarchyComponent>(entity).parent.IsNull())
				m_result.roots.push_back(entity);

	RestoreGravity();

	m_isDone = true;

	if (!m_isRestored)
		return;

	m_scene.m_environment = data.settings.environment;
	m_scene.m_postProcess = data.settings.postProcess;
	m_scene.SetTimeScale(data.settings.timeScale);

	if (const auto found = m_created.find(data.activeCameraId); found != m_created.end())
	{
		if (m_scene.GetRegistry().Has<CameraComponent>(found->second))
			m_scene.SetActiveCamera(found->second);
		else
			m_result.issues.push_back("The active camera of the file is no camera");
	}
}

bool SceneContent::Builder::IsStarted() const
{
	return m_isStarted;
}

bool SceneContent::Builder::IsDone() const
{
	return m_isDone;
}

float SceneContent::Builder::GetProgress() const
{
	return m_data.entities.empty() ? 0.0f : static_cast<float>(m_next) / static_cast<float>(m_data.entities.size());
}

void SceneContent::Builder::Release(const std::unordered_set<Entity>& entities)
{
	m_released.insert(entities.begin(), entities.end());
}

void SceneContent::Builder::Cancel()
{
	if (m_isDone)
		return;

	// what was released stays
	RestoreGravity();

	Registry& registry = m_scene.GetRegistry();

	for (const Entity entity : m_result.entities)
	{
		if (!registry.IsValid(entity) || m_released.contains(entity))
			continue;

		// a handle which was never activated is nothing to the scene. Everything below a root goes with it
		if (const HierarchyComponent* hierarchy = registry.TryGet<HierarchyComponent>(entity); hierarchy == nullptr)
			registry.Destroy(entity);
		else if (hierarchy->parent.IsNull())
			m_scene.DestroyEntity(entity);
	}

	m_result.entities.clear();
}

void SceneContent::SetObjects(SceneTableContents tables, std::vector<std::shared_ptr<const PhysicsShape>> shapes)
{
	m_data->keptTables = std::move(tables);
	m_data->preparedShapes = std::move(shapes);
}

void SceneContent::Create(Scene& scene, const SceneLoadContext& load, const PrefabPlacement* placement, SceneLoadResult& result,
	const FragmentPlacement* fragment)
{
	Builder builder(*this, scene, load, placement, result, false, fragment);

	builder.Start();
	builder.CreateNext(false);
}

SceneCreation::SceneCreation(std::shared_ptr<SceneContentAsset> asset, Scene& scene, const SceneLoadContext& context)
	:
	m_asset(std::move(asset)),
	m_context(context),
	m_builder(std::make_unique<SceneContent::Builder>(m_asset->content, scene, context, nullptr, m_result, true))
{
	m_pScene = &scene;
}

SceneCreation::~SceneCreation()
{
	m_builder->Cancel();
}

std::unique_ptr<SceneCreation> SceneCreation::FromAsset(Scene& scene, AssetId id, const SceneLoadContext& context)
{
	const AssetLibrary& library = context.assets != nullptr ? *context.assets : AssetLibrary::GetShared();
	std::shared_ptr<SceneContentAsset> asset = SceneContentAsset::Take(library, id);

	if (asset == nullptr)
	{
		try
		{
			asset = std::make_shared<SceneContentAsset>(library, id);
		}
		catch (...)
		{
			const AssetInfo* info = library.GetInfo(id);

			THROW_INTERNAL_ERROR(std::format("{}: {}", info != nullptr ? info->path : id.ToString(), SceneContent::GetExceptionReason()).c_str());
		}
	}

	return std::unique_ptr<SceneCreation>(new SceneCreation(std::move(asset), scene, context));
}

bool SceneCreation::Step(double milliseconds)
{
	const auto start = std::chrono::steady_clock::now();
	const auto isOutOfTime = [&]()
		{
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= milliseconds;
		};

	if (m_builder->IsDone())
		return true;

	if (!m_builder->IsStarted())
	{
		// what takes long is done by jobs and waited for
		if (JobSystem* jobs = m_pScene->GetJobSystem())
		{
			AssetPreparation preparation = AssetPreparation::PrepareContent(*jobs, m_context, m_asset->content);
			preparation.Wait();
		}

		m_builder->Start();
	}

	// at least one group, so that every call gets further
	do
		m_builder->CreateNext(std::isfinite(milliseconds));
	while (!m_builder->IsDone() && !isOutOfTime());

	return m_builder->IsDone();
}

float SceneCreation::GetProgress() const
{
	return m_builder->GetProgress();
}

void SceneCreation::Release(const std::unordered_set<Entity>& entities)
{
	m_builder->Release(entities);
}

const SceneLoadResult& SceneCreation::GetResult() const
{
	return m_result;
}

SceneLoadResult SceneFile::LoadNamed(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context, const std::string& name)
{
	std::optional<SceneContent> content;

	try
	{
		content.emplace(data);
	}
	catch (...)
	{
		THROW_INTERNAL_ERROR(std::format("{}: {}", name, SceneContent::GetExceptionReason()).c_str());
	}

	return LoadContent(scene, *content, context, name);
}

SceneLoadResult SceneFile::LoadContent(Scene& scene, SceneContent& content, const SceneLoadContext& context, const std::string& name)
{
	// what takes long is done by jobs and waited for
	AssetPreparation preparation;

	if (JobSystem* jobs = scene.GetJobSystem())
	{
		preparation = AssetPreparation::PrepareContent(*jobs, context, content);
		preparation.Wait();
	}

	SceneLoadResult result;
	std::string reason;

	try
	{
		content.Create(scene, context, nullptr, result);

		return result;
	}
	catch (...)
	{
		reason = SceneContent::GetExceptionReason();
	}

	// children go with their parents, the others are destroyed on their own
	for (const Entity entity : result.entities)
		scene.DestroyEntity(entity);

	THROW_INTERNAL_ERROR(std::format("{}: {}", name, reason).c_str());
}

SceneLoadResult SceneFile::Load(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context)
{
	return LoadNamed(scene, data, context, "Scene content");
}

SceneSaveResult SceneFile::SaveToFile(const Scene& scene, const std::filesystem::path& path, const AssetLibrary* library,
	const std::unordered_set<std::string>* leftOutMaterials)
{
	SceneSaveResult result = Save(scene, library, leftOutMaterials);

	AssetFile::Write(path, AssetType::Scene, version, result.data);

	return result;
}

SceneLoadResult SceneFile::LoadFromFile(Scene& scene, const std::filesystem::path& path, const SceneLoadContext& context)
{
	return LoadNamed(scene, AssetFile::Read(path, AssetType::Scene, version), context, path.string());
}

SceneLoadResult SceneFile::LoadAsset(Scene& scene, std::string_view path, const SceneLoadContext& context)
{
	const AssetLibrary& library = context.assets != nullptr ? *context.assets : AssetLibrary::GetShared();

	return LoadAsset(scene, library.Require(path, AssetType::Scene), context);
}

SceneLoadResult SceneFile::LoadAsset(Scene& scene, AssetId id, const SceneLoadContext& context)
{
	const AssetLibrary& library = context.assets != nullptr ? *context.assets : AssetLibrary::GetShared();

	if (const std::shared_ptr<SceneContentAsset> prepared = SceneContentAsset::Take(library, id))
		return LoadContent(scene, prepared->content, context, library.GetInfo(id)->path);

	const std::vector<std::byte> content = library.Load(id, AssetType::Scene, version);

	return LoadNamed(scene, content, context, library.GetInfo(id)->path);
}

void SceneContent::CollectNeeds(PreparationNeeds& needs) const
{
	const Data& data = *m_data;

	ObjectReader reader = data.components;

	for (size_t i = 0; i < data.entities.size(); i++)
	{
		const std::uint32_t count = ReadCount(reader, 2 * sizeof(std::uint32_t));

		for (std::uint32_t j = 0; j < count; j++)
		{
			const ComponentType* type = ComponentTypes::Find(data.typeNames[ReadValue<std::uint32_t>(reader)]);

			if (type != nullptr && type->collect)
				type->collect(reader, needs);
			else
				reader.Skip();

			THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !reader.IsValid());
		}
	}

	for (const std::shared_ptr<const SavedShape>& shape : data.savedShapes)
		if (shape->model)
			needs.modelShapes.push_back({ needs.assets.Resolve(shape->model->model, AssetType::Model), shape->model->importScale,
				shape->model->type, shape->model->rootScale });

	SceneTables::CollectNeeds(data.tableValues, needs);
}

std::string SceneContent::FindMissingSystem(const SceneLoadContext& context) const
{
	for (const std::uint32_t index : m_data->usedTypes)
	{
		const ComponentType* type = ComponentTypes::Find(m_data->typeNames[index]);

		if (type != nullptr && type->needsPhysics && context.physics == nullptr)
			return missingPhysics;
	}

	return {};
}

std::vector<std::pair<size_t, std::function<std::shared_ptr<const PhysicsShape>()>>> SceneContent::GetShapeJobs() const
{
	const Data& data = *m_data;
	std::vector<std::pair<size_t, std::function<std::shared_ptr<const PhysicsShape>()>>> jobs;

	// they are made already
	if (data.hasShapes)
		return jobs;

	for (size_t i = 0; i < data.savedShapes.size(); i++)
	{
		const std::shared_ptr<const SavedShape>& shape = data.savedShapes[i];

		// those of models are made with their model
		if (shape->model || !data.damagedShapes[i].empty() || !NeedsCooking(shape->type)
			|| (i < data.preparedShapes.size() && data.preparedShapes[i] != nullptr))
			continue;

		jobs.emplace_back(i, [shape]()
			{
				CheckShape(*shape);

				return CreateShape(*shape, {}, nullptr);
			});
	}

	return jobs;
}

void SceneContent::SetPreparedShape(size_t index, std::shared_ptr<const PhysicsShape> shape)
{
	m_data->preparedShapes.resize(m_data->savedShapes.size());
	m_data->preparedShapes.at(index) = std::move(shape);
}

SceneContent::PreparedTables SceneContent::PrepareTables(const SceneLoadContext& context)
{
	Data& data = *m_data;
	SceneAssets assets(context.assets);

	const size_t count = data.tables.size();
	const Data::Tables& tables = data.GetTables(context, assets);

	PreparedTables result;
	result.problem = !tables.materialIssues.empty() ? tables.materialIssues.front() : tables.contents.FindProblem();

	for (const SavedMaterial& material : data.materials)
	{
		if (tables.leftOutMaterials.contains(material.name))
			continue;

		MaterialData& materialData = result.materials.emplace_back(MaterialData{ material.filePath, material.properties, material.isSkinned });

		if (const auto found = tables.materialTextures.find(material.name); found != tables.materialTextures.end())
			materialData.properties.renderTexture = found->second;

		assets.ResolveTextures(material.textures, materialData);
		ApplySurfaceMaterial(tables.contents, material.name, materialData);
		RemoveMissingSurfaceShader(material.name, materialData);
	}

	{
		const std::span<const SceneTableEntry> tiles = tables.contents.GetEntries<TerrainTileTable>();

		for (const SceneTableEntry& entry : tiles)
			if (entry.object != nullptr)
				result.terrains.push_back(std::static_pointer_cast<const TerrainTileData>(entry.object));

		for (const std::shared_ptr<const SavedShape>& shape : data.savedShapes)
			if (shape->terrainTile && *shape->terrainTile < tiles.size() && tiles[*shape->terrainTile].object != nullptr)
				result.colliderTerrains.push_back(std::static_pointer_cast<const TerrainTileData>(tiles[*shape->terrainTile].object));
	}

	// the load reads them again, so that it reports what is wrong at that time
	if (!result.problem.empty() && data.tables.size() > count)
		data.tables.pop_back();

	return result;
}

namespace
{
	using SceneContentCache = std::map<std::pair<const AssetLibrary*, std::uint64_t>, std::weak_ptr<SceneContentAsset>>;

	SceneContentCache& GetSceneContents()
	{
		static SceneContentCache cache;

		return cache;
	}
}

SceneContentAsset::SceneContentAsset(const AssetLibrary& library_, AssetId id_)
	:
	library(&library_),
	id(id_),
	data(library_.Load(id_, AssetType::Scene, SceneFile::version)),
	content(data)
{

}

std::shared_ptr<SceneContentAsset> SceneContentAsset::Share(std::shared_ptr<SceneContentAsset> asset)
{
	SceneContentCache& cache = GetSceneContents();
	std::erase_if(cache, [](const auto& entry) { return entry.second.expired(); });

	std::weak_ptr<SceneContentAsset>& cached = cache[{ asset->library, asset->id.GetValue() }];

	if (std::shared_ptr<SceneContentAsset> existing = cached.lock())
		return existing;

	cached = asset;

	return asset;
}

std::shared_ptr<SceneContentAsset> SceneContentAsset::Take(const AssetLibrary& library, AssetId id)
{
	SceneContentCache& cache = GetSceneContents();
	const auto found = cache.find({ &library, id.GetValue() });

	if (found == cache.end())
		return nullptr;

	std::shared_ptr<SceneContentAsset> asset = found->second.lock();
	cache.erase(found);

	return asset;
}
