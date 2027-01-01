#include "SceneFile.h"
#include "Assets/AssetFile.h"
#include "Assets/AssetLibrary.h"
#include "Audio/AudioSystem.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Macros/ErrorMacros.h"
#include "Graphics/Core/Graphics.h"
#include "Scene/Material.h"
#include "Scene/ModelShapes.h"
#include "Scene/SceneModelLoad.h"
#include "Scene/Scene.h"
#include "Scene/SceneAssets.h"
#include "Scene/SceneTableTypes.h"

#include "Components/AnimatorComponent.h"
#include "Components/DestroyedComponent.h"
#include "Components/HierarchyComponent.h"
#include "Components/IdComponent.h"
#include "Components/MeshComponent.h"
#include "Components/MeshSourceComponent.h"
#include "Components/NameComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/SkinComponent.h"

#include <algorithm>
#include <format>

// The content: settings, materials, shapes, entities with their hierarchy, then the components of each entity.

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
	}

	// each shape once, the parts of a compound before it
	struct ShapeTable
	{
		std::vector<const PhysicsShape*> shapes;
		std::unordered_map<const PhysicsShape*, std::uint32_t> indices;
		std::unordered_map<const PhysicsShape*, ModelShapeDescription> models; // of those which come from a model

		void Add(const PhysicsShape& shape)
		{
			if (indices.contains(&shape))
				return;

			if (const std::optional<ModelShapeDescription> model = ModelShapes::FindDescription(shape))
				models.emplace(&shape, *model);
			else if (shape.GetType() == PhysicsShapeType::Compound)
				for (const PhysicsCompoundPart& part : static_cast<const PhysicsCompoundShape&>(shape).GetParts())
					Add(*part.shape);

			indices.emplace(&shape, static_cast<std::uint32_t>(shapes.size()));
			shapes.push_back(&shape);
		}
	};

	SavedShape ToSaved(const PhysicsShape& shape, const ShapeTable& table, SceneAssets& assets)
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

			default:
				THROW_INTERNAL_ERROR("Unknown physics shape type");
		}

		return saved;
	}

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
	std::shared_ptr<const PhysicsShape> CreateShape(const SavedShape& saved, const std::vector<std::shared_ptr<const PhysicsShape>>& shapes)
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

			default:
				THROW_INTERNAL_ERROR("Unknown physics shape type");
		}
	}

	// nullptr and the reason for values which are refused, and for a model which can't be loaded
	std::shared_ptr<const PhysicsShape> TryCreateShape(const SavedShape& saved, const std::vector<std::shared_ptr<const PhysicsShape>>& shapes,
		SceneModelLoad& models, std::string& reason)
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

			return CreateShape(saved, shapes);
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

		if (const MeshComponent* mesh = registry.TryGet<MeshComponent>(entity))
		{
			const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

			if (sources == nullptr || sources->meshes.size() != mesh->meshes.size())
				issues.push_back(std::format("Entity {}: MeshComponent can't be saved, its meshes have no MeshSourceComponent which fits them",
					scene.GetDisplayName(entity)));
		}

		if (registry.Has<AnimatorComponent>(entity))
			report("AnimatorComponent", "its animations don't come from a model");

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
}

SceneSaveResult SceneFile::Save(const Scene& scene, const AssetLibrary* library)
{
	const Registry& registry = scene.GetRegistry();

	SceneSaveResult result;
	SceneAssets assets(library);

	std::vector<std::pair<std::uint64_t, Entity>> entities; // by id

	registry.ForEach<IdComponent>([&](Entity entity, const IdComponent& id)
		{
			if (scene.IsAlive(entity))
				entities.emplace_back(id.id, entity);
		});

	std::ranges::sort(entities, {}, [](const auto& entry) { return entry.first; });

	std::unordered_map<Entity, std::uint64_t> ids;

	for (const auto& [id, entity] : entities)
		ids.emplace(entity, id);

	// references to entities which are not saved become null
	const auto toId = [&ids](Entity entity)
		{
			const auto found = ids.find(entity);

			return found == ids.end() ? ObjectWriter::nullEntityId : found->second;
		};

	ObjectWriter writer(toId);
	PacketWriter& values = writer.GetValues();

	SceneTableCollector tables(assets);

	// settings
	writer.Write(SavedSettings{ scene.m_environment, scene.m_postProcess, scene.m_timeScale });
	values.Write(toId(scene.m_activeCamera));

	// materials, the map is sorted by name
	{
		std::vector<SavedMaterial> materials;

		for (const auto& [name, data] : scene.GetMaterialData())
		{
			materials.push_back({ name, data.filePath, data.isSkinned, data.properties, assets.SaveTextures(data) });

			// which texture it shows is kept in a table, the description of the properties leaves it out
			if (data.properties.renderTexture != nullptr)
				tables.Add<MaterialTextureTable>(std::make_shared<const SceneMaterialTexture>(SceneMaterialTexture{ name, data.properties.renderTexture, {} }));
		}

		values.Write(static_cast<std::uint32_t>(materials.size()));

		for (const SavedMaterial& material : materials)
			writer.Write(material);
	}

	// shapes
	ShapeTable shapes;

	for (const auto& [id, entity] : entities)
		if (const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity))
			shapes.Add(*physics->description.shape);

	values.Write(static_cast<std::uint32_t>(shapes.shapes.size()));

	for (const PhysicsShape* shape : shapes.shapes)
		writer.Write(ToSaved(*shape, shapes, assets));

	// entities
	values.Write(static_cast<std::uint32_t>(entities.size()));

	for (const auto& [id, entity] : entities)
	{
		const NameComponent& name = registry.Get<NameComponent>(entity);

		values.Write(id);
		values.WriteString(name.name);
		values.Write(static_cast<std::uint32_t>(name.index));

		std::vector<std::uint64_t> children;

		for (const Entity child : registry.Get<HierarchyComponent>(entity).children)
			if (ids.contains(child))
				children.push_back(ids.at(child));

		values.WriteArray(children);
	}

	// components: the names which are used, then those of each entity
	{
		const std::vector<ComponentType>& table = ComponentTypes::GetAll();
		std::vector<std::vector<std::uint32_t>> used(entities.size()); // indices into the table
		std::vector<std::uint32_t> nameIndices(table.size(), UINT32_MAX);

		ComponentSaveContext context(scene, writer, shapes.indices, assets, tables, result.issues);

		for (size_t i = 0; i < entities.size(); i++)
			for (std::uint32_t type = 0; type < table.size(); type++)
				if (table[type].has(registry, entities[i].second) && (!table[type].canWrite || table[type].canWrite(context, entities[i].second)))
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
				table[type].write(context, entity);
			}

			ReportUnsaved(scene, entity, result.issues);
		}
	}

	// last, as the components fill them
	tables.Write(values);

	result.data = writer.Finish();

	return result;
}

void SceneFile::Read(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& load, SceneLoadResult& result)
{
	std::unordered_map<std::uint64_t, Entity> created; // by the ids of the file
	SceneAssets assets(load.assets);
	SceneModelLoad models(assets);

	ObjectReader reader(data, [&created](std::uint64_t id)
		{
			const auto found = created.find(id);

			return found == created.end() ? Entity() : found->second;
		});

	THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !reader.IsValid());

	// everything which can be checked is read and checked before anything is created
	SavedSettings settings;
	ReadObject(reader, settings);

	const std::uint64_t activeCameraId = ReadValue<std::uint64_t>(reader);

	std::vector<SavedMaterial> materials(ReadCount(reader, sizeof(std::uint32_t)));

	for (SavedMaterial& material : materials)
		ReadObject(reader, material);

	// a shape which is refused is null, with its reason
	std::vector<std::shared_ptr<const PhysicsShape>> shapes;
	std::vector<std::string> shapeIssues;
	{
		const std::uint32_t count = ReadCount(reader, sizeof(std::uint32_t));

		for (std::uint32_t i = 0; i < count; i++)
		{
			const size_t issueCount = reader.GetIssues().size();

			SavedShape shape;
			ReadObject(reader, shape);

			for (const SavedPart& part : shape.parts)
			{
				THROW_INTERNAL_ERROR_IF("Part of a compound shape doesn't come before it", part.shape >= shapes.size());
			}

			std::string reason;

			// a shape with other values would be another one without anyone noticing
			if (reader.GetIssues().size() != issueCount)
				reason = "a physics shape is damaged";

			for (const SavedPart& part : shape.parts)
				if (reason.empty() && shapes[part.shape] == nullptr)
					reason = shapeIssues[part.shape];

			std::shared_ptr<const PhysicsShape> createdShape;

			if (reason.empty())
				createdShape = TryCreateShape(shape, shapes, models, reason);

			shapes.push_back(std::move(createdShape));
			shapeIssues.push_back(std::move(reason));
		}
	}

	std::vector<SavedEntity> entities(ReadCount(reader, sizeof(std::uint64_t) + 3 * sizeof(std::uint32_t)));
	std::unordered_map<std::uint64_t, size_t> entityIndices;

	for (size_t i = 0; i < entities.size(); i++)
	{
		SavedEntity& entity = entities[i];

		entity.id = ReadValue<std::uint64_t>(reader);
		entity.name = ReadString(reader);
		entity.nameIndex = ReadValue<std::uint32_t>(reader);
		entity.children.resize(ReadCount(reader, sizeof(std::uint64_t)));

		for (std::uint64_t& child : entity.children)
			child = ReadValue<std::uint64_t>(reader);

		THROW_INTERNAL_ERROR_IF("An id of an entity is too large", entity.id >= maxEntityId);
		THROW_INTERNAL_ERROR_IF("A name index is too large", entity.nameIndex == UINT32_MAX);
		THROW_INTERNAL_ERROR_IF("Ids of entities appear twice or are not in order", i > 0 && entity.id <= entities[i - 1].id);

		entityIndices.emplace(entity.id, i);
	}

	CheckHierarchy(entities, entityIndices);

	std::vector<std::pair<std::string, const ComponentType*>> types(ReadCount(reader, sizeof(std::uint32_t)));

	for (auto& [name, type] : types)
	{
		name = ReadString(reader);
		type = ComponentTypes::Find(name);
	}

	SceneTableContents tables;
	size_t tableSize = 0;

	// a copy walks over the components, to check what they need and to get to the tables behind them
	{
		ObjectReader scan = reader;

		for (size_t i = 0; i < entities.size(); i++)
		{
			const std::uint32_t count = ReadCount(scan, 2 * sizeof(std::uint32_t));

			for (std::uint32_t j = 0; j < count; j++)
			{
				const std::uint32_t index = ReadValue<std::uint32_t>(scan);

				THROW_INTERNAL_ERROR_IF("A component has a type which doesn't exist", index >= types.size());

				scan.Skip();

				THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !scan.IsValid());

				const ComponentType* type = types[index].second;

				THROW_OBJECT_STATE_ERROR_IF("Scene has physics bodies, which need a physics world", type != nullptr && type->needsPhysics && load.physics == nullptr);
				THROW_OBJECT_STATE_ERROR_IF("Scene has sounds, audio geometry or reverb volumes, which need an audio system", type != nullptr && type->needsAudio && load.audio == nullptr);
			}
		}

		// before anything is created, since damaged tables throw
		tableSize = scan.GetValues().GetRemaining();
		tables = SceneTableContents::Read(scan.GetValues(), load, assets);
	}

	std::vector<std::string> materialIssues;

	// materials which show a render texture get it now, so that it is there when they are created
	for (const SceneTableEntry& entry : tables.GetEntries<MaterialTextureTable>())
	{
		THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", entry.object == nullptr);

		const SceneMaterialTexture& link = *std::static_pointer_cast<SceneMaterialTexture>(entry.object);
		const auto found = std::ranges::find(materials, link.material, &SavedMaterial::name);

		THROW_INTERNAL_ERROR_IF("A material which shows a render texture doesn't exist", found == materials.end());

		if (link.texture != nullptr)
			found->properties.renderTexture = link.texture;
		else
		{
			materialIssues.push_back(std::format("Material {} was left out: {}", link.material, link.problem));
			materials.erase(found);
		}
	}

	const bool isEmpty = scene.GetRegistry().GetEntityCount() == 0;

	// entities and hierarchy
	for (const SavedEntity& saved : entities)
	{
		const Entity entity = isEmpty ? scene.AddEntity(saved.name, saved.id, saved.nameIndex) : scene.CreateEntity(saved.name);

		result.entities.push_back(entity);
		created.emplace(saved.id, entity);
	}

	for (const SavedEntity& saved : entities)
		for (const std::uint64_t child : saved.children)
			scene.SetParent(created.at(child), created.at(saved.id));

	for (const Entity entity : result.entities)
		if (scene.GetRegistry().Get<HierarchyComponent>(entity).parent.IsNull())
			result.roots.push_back(entity);

	// components
	// issues of the settings, materials and shapes
	result.issues = reader.GetIssues();
	result.issues.insert(result.issues.end(), materialIssues.begin(), materialIssues.end());
	size_t issueCount = reader.GetIssues().size();

	ComponentLoadContext context(scene, reader, load, shapes, shapeIssues, models, tables, result.issues);

	for (const Entity entity : result.entities)
	{
		const std::uint32_t count = ReadCount(reader, 2 * sizeof(std::uint32_t));

		for (std::uint32_t j = 0; j < count; j++)
		{
			const auto& [name, type] = types[ReadValue<std::uint32_t>(reader)];

			if (type == nullptr)
			{
				reader.Skip();
				result.issues.push_back(std::format("Entity {}: component {} is not known", scene.GetDisplayName(entity), name));
			}
			else
				type->read(context, entity);

			THROW_INTERNAL_ERROR_IF("The data is damaged or cut off", !reader.IsValid());

			for (; issueCount < reader.GetIssues().size(); issueCount++)
				result.issues.push_back(std::format("Entity {}: {}", scene.GetDisplayName(entity), reader.GetIssues()[issueCount]));
		}
	}

	// what is left are the tables
	THROW_INTERNAL_ERROR_IF("There is data after the end of the scene", reader.GetValues().GetRemaining() != tableSize);

	for (const std::function<void()>& function : context.afterComponents)
		function();

	// settings and materials last, so that a failed load doesn't change them. Nothing from here on throws for bad content
	for (SavedMaterial& material : materials)
	{
		MaterialData materialData{ std::move(material.filePath), std::move(material.properties), material.isSkinned };
		assets.ResolveTextures(material.textures, materialData);

		scene.AddMaterialData(material.name, materialData);

		if (load.graphics != nullptr)
			CreateMaterial(*load.graphics, scene, material.name, materialData, result.issues);
	}

	// after the materials which the meshes refer to
	if (load.graphics != nullptr)
		models.CreateMeshes(*load.graphics, context, result.entities);

	if (!isEmpty)
		return;

	scene.m_environment = settings.environment;
	scene.m_postProcess = settings.postProcess;
	scene.SetTimeScale(settings.timeScale);

	if (const auto found = created.find(activeCameraId); found != created.end())
	{
		if (scene.GetRegistry().Has<CameraComponent>(found->second))
			scene.SetActiveCamera(found->second);
		else
			result.issues.push_back("The active camera of the file is no camera");
	}
}

SceneLoadResult SceneFile::LoadNamed(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context, const std::string& name)
{
	SceneLoadResult result;
	std::string reason;

	try
	{
		Read(scene, data, context, result);

		return result;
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

	// children go with their parents, the others are destroyed on their own
	for (const Entity entity : result.entities)
		scene.DestroyEntity(entity);

	THROW_INTERNAL_ERROR(std::format("{}: {}", name, reason).c_str());
}

SceneLoadResult SceneFile::Load(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context)
{
	return LoadNamed(scene, data, context, "Scene content");
}

SceneSaveResult SceneFile::SaveToFile(const Scene& scene, const std::filesystem::path& path, const AssetLibrary* library)
{
	SceneSaveResult result = Save(scene, library);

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
	const std::vector<std::byte> content = library.Load(id, AssetType::Scene, version);

	return LoadNamed(scene, content, context, library.GetInfo(id)->path);
}
