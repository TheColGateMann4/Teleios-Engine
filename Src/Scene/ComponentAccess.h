#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/ComponentTypes.h"
#include "Serialization/DynamicObject.h"

// shows and changes components of entities without knowing their types, for the panels and the undo of an editor. It
// is the same for C++ components and for those which are kept as data (DataComponents). Every change goes through
// saving and loading the object of the component, so that limits hold and systems are told as after a load.
// Names are those of scene files. Functions throw for a component which the entity doesn't have or which can't be
// edited, and return what couldn't be used of a change, empty if all of it was
namespace ComponentAccess
{
	struct Component
	{
		std::string name;
		bool isKnown = true; // false: no type, its fields are only those of its data
		bool isEditable = false;
		bool isRemovable = false;
	};

	// a field or a part of one, in the order of a tree: the parts of a struct or an array follow it, one level deeper
	struct Field
	{
		std::string path; // for Get and Set
		std::string name; // "[1]" for an element of an array
		unsigned int depth = 0;
		DynamicValue value;
		std::optional<double> minimum;
		std::optional<double> maximum;
		std::vector<std::string> enumValues; // empty without a type
		size_t minCount = 0; // of an array, both 0 without a type
		size_t maxCount = 0;
	};

	// all components which can be saved, sorted by name
	std::vector<Component> GetComponents(const Scene& scene, Entity entity);

	// names of the types which can be added to the entity
	std::vector<std::string> GetAddable(const Scene& scene, Entity entity);

	struct Refused
	{
		std::string name;
		std::string problem; // why it can't be added to the entity
	};

	// the types which the entity doesn't have and can't get
	std::vector<Refused> GetRefused(const Scene& scene, Entity entity);

	// with its default values. The context is for those which need a system, such as reverb volumes
	void Add(Scene& scene, Entity entity, std::string_view name, const SceneLoadContext& context = {});

	// the camera which is active can't be removed
	void Remove(Scene& scene, Entity entity, std::string_view name, const SceneLoadContext& context = {});

	DynamicObject GetObject(const Scene& scene, Entity entity, std::string_view name);
	// changes of bodies, meshes, decals and audio sources need their systems in the context, see SceneLoadContext
	std::vector<std::string> SetObject(Scene& scene, Entity entity, std::string_view name, const DynamicObject& object,
		const SceneLoadContext& context = {});

	std::vector<Field> GetFields(const Scene& scene, Entity entity, std::string_view name);

	// the value at a path such as "settings.fovAngleY" or "levels[0].meshes", nothing if there is none
	std::optional<DynamicValue> Get(const Scene& scene, Entity entity, std::string_view name, std::string_view path);

	// numbers are converted to the type of the field, and a string names the value of an enum
	std::vector<std::string> Set(Scene& scene, Entity entity, std::string_view name, std::string_view path, DynamicValue value,
		const SceneLoadContext& context = {});

	// elements of an array, new ones have the default of the type. Without a type they copy the last one
	std::vector<std::string> SetCount(Scene& scene, Entity entity, std::string_view name, std::string_view path, size_t count,
		const SceneLoadContext& context = {});

	// the component as bytes, for undo. Entities are kept as their ids, so the bytes stay good after entities were
	// removed and made again with the same ids
	std::vector<std::byte> Save(const Scene& scene, Entity entity, std::string_view name);

	// adds the component if the entity doesn't have it
	std::vector<std::string> Load(Scene& scene, Entity entity, std::string_view name, std::span<const std::byte> data,
		const SceneLoadContext& context = {});

	// after ComponentTypes::RegisterSchema or registrations: converts data components to their types as they are now,
	// and makes those which have a C++ type by now into that
	std::vector<std::string> ApplySchema(Scene& scene, const SceneLoadContext& context = {});
}
