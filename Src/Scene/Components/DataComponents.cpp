#include "DataComponents.h"

#include "Scene/ComponentTypes.h"
#include "Serialization/TypeSchema.h"

#include <algorithm>
#include <format>

namespace
{
	void AddData(Registry& registry, Entity entity, const std::string& name, DynamicObject object)
	{
		DataComponents* data = registry.TryGet<DataComponents>(entity);

		if (data == nullptr)
			data = &registry.Add<DataComponents>(entity);

		THROW_INTERNAL_ERROR_IF(("Entity has a component twice: " + name).c_str(), data->Find(name) != nullptr);

		data->components.push_back({ name, std::move(object) });
	}

	const DynamicObject& GetData(const Registry& registry, Entity entity, const std::string& name)
	{
		const DynamicObject* object = registry.Get<DataComponents>(entity).Find(name);

		THROW_INTERNAL_ERROR_IF(("Entity has no component " + name).c_str(), object == nullptr);

		return *object;
	}

	DynamicObject& GetData(Registry& registry, Entity entity, const std::string& name)
	{
		return const_cast<DynamicObject&>(GetData(std::as_const(registry), entity, name));
	}

	// what both kinds of data types share, 'save' and 'write' differ
	ComponentType CreateBase(std::string name)
	{
		ComponentType type;
		type.name = std::move(name);

		type.has = [name = type.name](const Registry& registry, Entity entity)
			{
				const DataComponents* data = registry.TryGet<DataComponents>(entity);

				return data != nullptr && data->Find(name) != nullptr;
			};

		type.remove = [name = type.name](Scene& scene, Entity entity, const SceneLoadContext&)
			{
				Registry& registry = scene.GetRegistry();
				DataComponents& data = registry.Get<DataComponents>(entity);

				std::erase_if(data.components, [&](const DataComponent& component) { return component.typeName == name; });

				if (data.components.empty())
					registry.Remove<DataComponents>(entity);
			};

		return type;
	}
}

DynamicObject* DataComponents::Find(std::string_view typeName)
{
	const auto found = std::ranges::find(components, typeName, &DataComponent::typeName);

	return found == components.end() ? nullptr : &found->object;
}

const DynamicObject* DataComponents::Find(std::string_view typeName) const
{
	const auto found = std::ranges::find(components, typeName, &DataComponent::typeName);

	return found == components.end() ? nullptr : &found->object;
}

ComponentType DataComponentTypes::Create(std::shared_ptr<const TypeSchema> schema, std::uint32_t structIndex)
{
	const std::string& name = schema->structs[structIndex].name;
	ComponentType type = CreateBase(name);
	type.schema = schema;

	// the object is converted first, it can be from before the schema was replaced
	const auto write = [schema, structIndex, name](const Scene& scene, Entity entity, ObjectWriter& writer)
		{
			const SchemaStruct& description = schema->structs[structIndex];
			DynamicObject object = description.defaults;
			std::vector<std::string> issues = schema->Apply(description, GetData(scene.GetRegistry(), entity, name), object);

			writer.Write(object);

			return issues;
		};

	type.save = [write](const Scene& scene, Entity entity, ObjectWriter& writer) { write(scene, entity, writer); };

	type.write = [write](ComponentSaveContext& context, Entity entity)
		{
			for (const std::string& issue : write(context.scene, entity, context.writer))
				context.issues.push_back(std::format("Entity {}: {}", context.scene.GetDisplayName(entity), issue));
		};

	type.read = [schema, structIndex, name](ComponentLoadContext& context, Entity entity)
		{
			const SchemaStruct& description = schema->structs[structIndex];
			DynamicObject object = description.defaults;

			THROW_INTERNAL_ERROR_IF("A component is damaged", !context.reader.Read(*schema, description, object));

			AddData(context.scene.GetRegistry(), entity, name, std::move(object));
		};

	type.apply = [schema, structIndex, name](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext&)
		{
			const SchemaStruct& description = schema->structs[structIndex];
			DynamicObject object = description.defaults;

			THROW_INTERNAL_ERROR_IF("A component is damaged", !reader.Read(*schema, description, object));

			GetData(scene.GetRegistry(), entity, name) = std::move(object);
		};

	type.add = [schema, structIndex, name](Scene& scene, Entity entity, const SceneLoadContext&)
		{
			AddData(scene.GetRegistry(), entity, name, schema->structs[structIndex].defaults);
		};

	return type;
}

ComponentType DataComponentTypes::CreateUnknown(std::string name)
{
	ComponentType type = CreateBase(std::move(name));

	type.save = [name = type.name](const Scene& scene, Entity entity, ObjectWriter& writer) { writer.Write(GetData(scene.GetRegistry(), entity, name)); };

	type.write = [save = type.save](ComponentSaveContext& context, Entity entity) { save(context.scene, entity, context.writer); };

	type.read = [name = type.name](ComponentLoadContext& context, Entity entity)
		{
			DynamicObject object;

			THROW_INTERNAL_ERROR_IF("A component is damaged", !context.reader.Read(object));

			AddData(context.scene.GetRegistry(), entity, name, std::move(object));
		};

	type.apply = [name = type.name](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext&)
		{
			DynamicObject object;

			THROW_INTERNAL_ERROR_IF("A component is damaged", !reader.Read(object));

			GetData(scene.GetRegistry(), entity, name) = std::move(object);
		};

	type.add = [name = type.name](Scene& scene, Entity entity, const SceneLoadContext&) { AddData(scene.GetRegistry(), entity, name, {}); };

	return type;
}
