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
class SceneTableCollector;
class SceneTableContents;

// what loading needs besides the scene
struct SceneLoadContext
{
	Graphics* graphics = nullptr; // for render textures
	PhysicsWorld* physics = nullptr; // for bodies
	AudioSystem* audio = nullptr; // for sources, geometry and reverb volumes

	const AssetLibrary* assets = nullptr; // in which assets are looked up, nullptr: the shared one
	// the buses belong to the application, nullptr for an unknown name
	std::function<AudioBus*(std::string_view name)> findBus;
};

struct ComponentSaveContext
{
	ComponentSaveContext(const Scene& scene_, ObjectWriter& writer_, const std::unordered_map<const PhysicsShape*, std::uint32_t>& shapeIndices_)
		:
		scene(scene_),
		writer(writer_),
		shapeIndices(shapeIndices_)
	{}

	ComponentSaveContext(const ComponentSaveContext&) = delete;
	ComponentSaveContext& operator=(const ComponentSaveContext&) = delete;
	ComponentSaveContext& operator=(ComponentSaveContext&&) = delete;

	const Scene& scene;
	ObjectWriter& writer;
	const std::unordered_map<const PhysicsShape*, std::uint32_t>& shapeIndices; // into the table of the file

	SceneTableCollector* tables = nullptr; // for other objects which are shared, see SceneTables.h
	std::vector<std::string>* issues = nullptr; // what is left out
};

struct ComponentLoadContext
{
	ComponentLoadContext(Scene& scene_, ObjectReader& reader_, const SceneLoadContext& load_, const std::vector<std::shared_ptr<const PhysicsShape>>& shapes_)
		:
		scene(scene_),
		reader(reader_),
		load(load_),
		shapes(shapes_)
	{}

	ComponentLoadContext(const ComponentLoadContext&) = delete;
	ComponentLoadContext& operator=(const ComponentLoadContext&) = delete;
	ComponentLoadContext& operator=(ComponentLoadContext&&) = delete;

	Scene& scene;
	ObjectReader& reader;
	const SceneLoadContext& load;
	const std::vector<std::shared_ptr<const PhysicsShape>>& shapes; // the table of the file

	// for what needs the other components of all entities
	std::vector<std::function<void()>> afterComponents;

	const SceneTableContents* tables = nullptr; // see SceneTables.h
	std::vector<std::string>* issues = nullptr; // what is left out or changed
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

	// reads that object and adds the component. Throws for damaged data
	std::function<void(ComponentLoadContext&, Entity)> read;

	bool needsPhysics = false; // can only be loaded with a physics world
	bool needsAudio = false; // can only be loaded with an audio system
};

// the types which scene files can hold. Those of the engine are there from the start, a game registers its own at startup
namespace ComponentTypes
{
	// throws for a name which is registered already
	void Register(ComponentType type);

	// sorted by name
	const std::vector<ComponentType>& GetAll();

	// nullptr if there is none
	const ComponentType* Find(std::string_view name);

	// a component whose description covers its saved fields, the name is the one of the description.
	// 'check' throws for values which limits of single fields can't keep out
	template<class T>
	ComponentType Create(void (*check)(const T&) = nullptr)
	{
		ComponentType type;
		type.name = GetType<T>().GetName();

		type.has = [](const Registry& registry, Entity entity) { return registry.Has<T>(entity); };

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				// tags have no data to get
				if constexpr (std::is_empty_v<T>)
					context.writer.Write(T{});
				else
					context.writer.Write(context.scene.GetRegistry().Get<T>(entity));
			};

		type.read = [check](ComponentLoadContext& context, Entity entity)
			{
				T component{};

				THROW_INTERNAL_ERROR_IF("A component is damaged", !context.reader.Read(component));

				if (check != nullptr)
					check(component);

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
