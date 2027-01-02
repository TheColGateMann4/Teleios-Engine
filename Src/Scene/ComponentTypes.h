#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Registry.h"
#include "Scene/ComponentDescriptions.h"
#include "Scene/Scene.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

class AssetLibrary;
class AudioBus;
class AudioSystem;
class Graphics;
class PhysicsShape;
class PhysicsWorld;
struct PreparationNeeds;
class SceneAssets;
class SceneModelLoad;
class SceneTableCollector;
class SceneTableContents;
class TypeSchema;

// what loading needs besides the scene
struct SceneLoadContext
{
	Graphics* graphics = nullptr; // for meshes, materials and render textures, without it a loaded scene has none
	PhysicsWorld* physics = nullptr; // for bodies
	AudioSystem* audio = nullptr; // for sources, geometry and reverb volumes, which are left out without it

	const AssetLibrary* assets = nullptr; // in which assets are looked up, nullptr: the shared one
	// the buses belong to the application, nullptr for an unknown name
	std::function<AudioBus*(std::string_view name)> findBus;

	// what is loaded is added to what is there, also into a scene without entities: new ids, and settings and the
	// active camera of the scene stay. Such as for the regions of WorldStreaming
	bool isAdditive = false;

	// components whose type isn't registered are kept as data (DataComponents) and saved again, still with an issue.
	// For tools which don't have the types of a game, and for games which read such data without a type
	bool keepsUnknownComponents = false;
};

struct ComponentSaveContext
{
	ComponentSaveContext(const Scene& scene_, ObjectWriter& writer_, const std::unordered_map<const PhysicsShape*, std::uint32_t>& shapeIndices_, SceneAssets& assets_,
		SceneTableCollector& tables_, std::vector<std::string>& issues_)
		:
		scene(scene_),
		writer(writer_),
		shapeIndices(shapeIndices_),
		assets(assets_),
		tables(tables_),
		issues(issues_)
	{}

	ComponentSaveContext(const ComponentSaveContext&) = delete;
	ComponentSaveContext& operator=(const ComponentSaveContext&) = delete;
	ComponentSaveContext& operator=(ComponentSaveContext&&) = delete;

	const Scene& scene;
	ObjectWriter& writer;
	const std::unordered_map<const PhysicsShape*, std::uint32_t>& shapeIndices; // into the table of the file
	SceneAssets& assets; // for paths of assets
	SceneTableCollector& tables; // for other objects which are shared, see SceneTables.h
	std::vector<std::string>& issues; // what is left out

	bool isPrefab = false; // what only holds at the place where it is now is left out then

	// whether a reference to this entity is written as one to it, set by SceneFile. Others become null
	std::function<bool(Entity)> isKept;
};

struct ComponentLoadContext
{
	ComponentLoadContext(Scene& scene_, ObjectReader& reader_, const SceneLoadContext& load_, const std::vector<std::shared_ptr<const PhysicsShape>>& shapes_,
		const std::vector<std::string>& shapeIssues_, SceneModelLoad& models_, const SceneTableContents& tables_, std::vector<std::string>& issues_)
		:
		scene(scene_),
		reader(reader_),
		load(load_),
		shapes(shapes_),
		shapeIssues(shapeIssues_),
		models(models_),
		tables(tables_),
		issues(issues_)
	{}

	ComponentLoadContext(const ComponentLoadContext&) = delete;
	ComponentLoadContext& operator=(const ComponentLoadContext&) = delete;
	ComponentLoadContext& operator=(ComponentLoadContext&&) = delete;

	Scene& scene;
	ObjectReader& reader;
	const SceneLoadContext& load;
	const std::vector<std::shared_ptr<const PhysicsShape>>& shapes; // the table of the file
	// why a shape of the table is null, empty for the others
	const std::vector<std::string>& shapeIssues;
	SceneModelLoad& models; // models and assets of this load
	const SceneTableContents& tables; // see SceneTables.h
	std::vector<std::string>& issues; // of the result: what is left out or changed

	// for what needs the other components of all entities
	std::vector<std::function<void()>> afterComponents;

	// for what needs the bodies of all entities, such as joints. Runs after afterComponents
	std::vector<std::function<void()>> afterBodies;

	// entities whose body slept when it was saved. It sleeps again once afterBodies ran, unless it was placed elsewhere
	std::vector<Entity> sleeping;

	// of a prefab which is placed elsewhere: the pose of its root as saved, and the one it has now. Set before
	// afterComponents run, what is saved in the world has to move by the same
	std::optional<std::pair<PhysicsPose, PhysicsPose>> placementMove;

	// adds an issue which says that this component of the entity was left out
	void Report(Entity entity, std::string_view component, std::string_view reason);

	// for values which can be refused: false if the function threw, which is reported. Damaged data of the file
	// is no such value, it has to throw out of the load
	bool Try(Entity entity, std::string_view component, const std::function<void()>& function);
};

// a type of component which can be saved in a scene file
struct ComponentType
{
	std::string name; // written into files, so it has to stay

	std::function<bool(const Registry&, Entity)> has;

	// optional, called before write: false leaves the component out, it adds the reason to the issues itself
	std::function<bool(ComponentSaveContext&, Entity)> canWrite;

	// writes exactly one object, so that a reader which doesn't know the type can skip it
	std::function<void(ComponentSaveContext&, Entity)> write;

	// reads that object and adds the component. Throws for damaged data, and reports values which it refuses
	std::function<void(ComponentLoadContext&, Entity)> read;

	// optional, for loading in the background: reads the same object and adds what read will need. May run on a worker.
	// Throws for damaged data
	std::function<void(ObjectReader&, PreparationNeeds&)> collect;

	bool needsPhysics = false; // can only be loaded with a physics world
	bool needsAudio = false; // left out of a load without an audio system

	// state of another component which is saved as a type of its own. Nothing which the user of an editor sees
	bool isHidden = false;

public: // for editing through ComponentAccess, all optional
	const TypeDescription* description = nullptr; // of the object which save and apply read and write
	std::shared_ptr<const TypeSchema> schema; // instead of a description for the types of a schema

	// only of components which are their description, see Create: the component of an entity, nullptr without one.
	// SceneFragment finds references between entities with it
	std::function<const void*(const Registry&, Entity)> get;

	// writes the object as it would be saved
	std::function<void(const Scene&, Entity, ObjectWriter&)> save;

	// reads the object into the component, which the entity has, and lets the systems know. Throws for refused values,
	// also if what is needed for the change is not in the context. Nothing is changed then
	std::function<void(Scene&, Entity, ObjectReader&, const SceneLoadContext&)> apply;

	// only for components which can be added and removed while the scene runs
	std::function<void(Scene&, Entity, const SceneLoadContext&)> add;
	std::function<void(Scene&, Entity, const SceneLoadContext&)> remove;

	// why this entity can't get the component, empty if it can
	std::function<std::string(const Scene&, Entity)> findAddProblem;

	// names of fields which save writes only for apply, such as references to objects. Not listed by GetFields
	std::vector<std::string> hiddenFields;
};

// the types which scene files can hold. Those of the engine are there from the start, a game registers its own at startup
namespace ComponentTypes
{
	// throws for a name which is registered already
	void Register(ComponentType type);

	// removes a type of the game or of a schema. Nothing happens if there is none
	void Unregister(std::string_view name);

	// sorted by name. The reference is only good until types are registered or removed
	const std::vector<ComponentType>& GetAll();

	// nullptr if there is none. The pointer stays good, also after the type was replaced or removed
	const ComponentType* Find(std::string_view name);

	// GetAll and types for the components of the registry which are kept as data and have no type, so that they are saved
	std::vector<ComponentType> GetAllWithUnknown(const Registry& registry, std::vector<std::string>& issues);

	// writes the descriptions of all types which the game registered, not those of the engine. Returns the names of
	// those which have none (written by hand), which an editor then only keeps
	std::vector<std::string> SaveSchema(const std::filesystem::path& path);

	// registers a type for each one of the schema, whose components are kept in DataComponents, and removes those of
	// the schema before. Throws, without changing anything, for a name of another registered type. Not while
	// something is prepared or loaded in the background
	void RegisterSchema(TypeSchema schema);

	// a component whose description covers its saved fields, the name is the one of the description.
	// 'check' throws for values which limits of single fields can't keep out, the component is left out then
	template<class T>
	ComponentType Create(void (*check)(const T&) = nullptr)
	{
		ComponentType type;
		type.name = GetType<T>().GetName();

		type.has = [](const Registry& registry, Entity entity) { return registry.Has<T>(entity); };

		type.description = &GetType<T>();

		// tags have no fields
		if constexpr (!std::is_empty_v<T>)
			type.get = [](const Registry& registry, Entity entity) -> const void* { return registry.TryGet<T>(entity); };

		type.save = [](const Scene& scene, Entity entity, ObjectWriter& writer)
			{
				// tags have no data to get
				if constexpr (std::is_empty_v<T>)
					writer.Write(T{});
				else
					writer.Write(scene.GetRegistry().Get<T>(entity));
			};

		type.write = [save = type.save](ComponentSaveContext& context, Entity entity) { save(context.scene, entity, context.writer); };

		type.apply = [check](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext&)
			{
				if constexpr (std::is_empty_v<T>)
				{
					T component{};

					THROW_INTERNAL_ERROR_IF("A component is damaged", !reader.Read(component));

					if (check != nullptr)
						check(component);
				}
				else
				{
					T& component = scene.GetRegistry().Get<T>(entity);
					std::vector<std::byte> before;

					// entities go through as their handles
					if (check != nullptr)
					{
						ObjectWriter writer([](Entity referenced) { return static_cast<std::uint64_t>(referenced.GetHandle()); });
						writer.Write(component);
						before = writer.Finish();
					}

					THROW_INTERNAL_ERROR_IF("A component is damaged", !reader.Read(component));

					if (check != nullptr)
					{
						try
						{
							check(component);
						}
						catch (...)
						{
							ObjectReader restore(before, [](std::uint64_t id) { return Entity(static_cast<std::uint32_t>(id)); });
							restore.Read(component);

							throw;
						}
					}

					if constexpr (requires { component.MarkChanged(); })
						component.MarkChanged();
				}
			};

		type.add = [](Scene& scene, Entity entity, const SceneLoadContext&) { scene.GetRegistry().Add<T>(entity); };
		type.remove = [](Scene& scene, Entity entity, const SceneLoadContext&) { scene.GetRegistry().Remove<T>(entity); };

		type.read = [check, name = type.name](ComponentLoadContext& context, Entity entity)
			{
				T component{};

				THROW_INTERNAL_ERROR_IF("A component is damaged", !context.reader.Read(component));

				if (check != nullptr && !context.Try(entity, name, [&]() { check(component); }))
					return;

				if constexpr (std::is_empty_v<T>)
					context.scene.GetRegistry().Add<T>(entity);
				else
					context.scene.GetRegistry().Add<T>(entity, std::move(component));
			};

		return type;
	}

	template<class T>
	void Register(void (*check)(const T&) = nullptr)
	{
		Register(Create<T>(check));
	}
}
