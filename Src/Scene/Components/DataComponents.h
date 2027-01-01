#pragma once
#include "Includes/CppIncludes.h"
#include "Serialization/DynamicObject.h"

struct ComponentType;
class TypeSchema;

// a component which is kept as data, since its C++ type isn't there
struct DataComponent
{
	std::string typeName; // of the ComponentType, as in files
	DynamicObject object;
};

// all components of an entity which are kept as data: those of types of a schema (ComponentTypes::RegisterSchema) and
// unknown ones of a load with SceneLoadContext::keepsUnknownComponents. A game which has no C++ type reads them so:
//
//	if (const DataComponents* data = registry.TryGet<DataComponents>(entity))
//		if (const DynamicObject* door = data->Find("Door"))
//			speed = door->Get("speed", 1.0f);
struct DataComponents
{
	std::vector<DataComponent> components;

	// nullptr if there is none. Adding and removing components moves them
	DynamicObject* Find(std::string_view typeName);
	const DynamicObject* Find(std::string_view typeName) const;
};

namespace DataComponentTypes
{
	// the type of one struct of a schema, which ComponentTypes registers
	ComponentType Create(std::shared_ptr<const TypeSchema> schema, std::uint32_t structIndex);

	// of a component which no type is registered for: it can be saved, shown and changed as it is
	ComponentType CreateUnknown(std::string name);
}
