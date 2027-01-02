#include "ComponentAccess.h"

#include "Components/CameraComponent.h"
#include "Components/DataComponents.h"
#include "Components/IdComponent.h"
#include "Serialization/TypeSchema.h"

#include <format>

namespace
{
	// types of C++ components as data, made once
	std::shared_ptr<const TypeSchema> GetSchema(const ComponentType& type)
	{
		if (type.schema || type.description == nullptr)
			return type.schema;

		static std::unordered_map<const TypeDescription*, std::shared_ptr<const TypeSchema>> schemas;

		std::shared_ptr<const TypeSchema>& schema = schemas[type.description];

		if (!schema)
		{
			TypeSchema created;
			created.AddType(*type.description);
			schema = std::make_shared<const TypeSchema>(std::move(created));
		}

		return schema;
	}

	const SchemaStruct* GetStruct(const TypeSchema* schema, const ComponentType& type)
	{
		if (schema == nullptr)
			return nullptr;

		return schema->FindType(type.description != nullptr ? type.description->GetName() : type.name);
	}

	// the registered type, or one for a component which is only kept as data
	ComponentType Require(const Scene& scene, Entity entity, std::string_view name)
	{
		if (const ComponentType* type = ComponentTypes::Find(name))
			return *type;

		const DataComponents* data = scene.GetRegistry().TryGet<DataComponents>(entity);

		THROW_INTERNAL_ERROR_IF(std::format("There is no component {}", name).c_str(), data == nullptr || data->Find(name) == nullptr);

		return DataComponentTypes::CreateUnknown(std::string(name));
	}

	ComponentType RequireEditable(const Scene& scene, Entity entity, std::string_view name)
	{
		ComponentType type = Require(scene, entity, name);

		THROW_OBJECT_STATE_ERROR_IF(std::format("The component {} can't be edited", name).c_str(), !type.save || !type.apply);
		THROW_INTERNAL_ERROR_IF(std::format("The entity has no component {}", name).c_str(), !type.has(scene.GetRegistry(), entity));

		return type;
	}

	ObjectWriter::EntityToId GetIds(const Scene& scene)
	{
		return [&scene](Entity entity)
			{
				const IdComponent* id = scene.GetRegistry().TryGet<IdComponent>(entity);

				return id != nullptr && scene.IsAlive(entity) ? id->id : ObjectWriter::nullEntityId;
			};
	}

	ObjectReader::IdToEntity GetEntities(const Scene& scene)
	{
		// the map is only made if there is a reference
		return [&scene, entities = std::unordered_map<std::uint64_t, Entity>()](std::uint64_t id) mutable
			{
				if (entities.empty())
					scene.GetRegistry().ForEach<IdComponent>([&](Entity entity, const IdComponent& component)
						{
							if (scene.IsAlive(entity))
								entities.emplace(component.id, entity);
						});

				const auto found = entities.find(id);

				return found == entities.end() ? Entity() : found->second;
			};
	}

	std::vector<std::byte> SaveComponent(const Scene& scene, Entity entity, const ComponentType& type)
	{
		ObjectWriter writer(GetIds(scene));
		type.save(scene, entity, writer);

		return writer.Finish();
	}

	// 'isRefused' is set if the checks of the type didn't take the object, the component is as before then
	std::vector<std::string> ApplyComponent(Scene& scene, Entity entity, const ComponentType& type, std::span<const std::byte> data,
		const SceneLoadContext& context, bool* isRefused = nullptr)
	{
		ObjectReader reader(data, GetEntities(scene));

		try
		{
			type.apply(scene, entity, reader, context);
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			// what the checks of a type refuse, damaged data stays an error
			if (!reader.IsValid())
				throw;

			if (isRefused != nullptr)
				*isRefused = true;

			return { exception.GetErrorString() };
		}

		return reader.GetIssues();
	}

	void AddFields(std::vector<ComponentAccess::Field>& result, const TypeSchema* schema, const SchemaStruct* type, const DynamicObject& object,
		const std::string& prefix, unsigned int depth);

	// the parts of arrays and structs included
	void RemoveHidden(std::vector<ComponentAccess::Field>& fields, const ComponentType& type)
	{
		std::erase_if(fields, [&type](const ComponentAccess::Field& field) { return std::ranges::contains(type.hiddenFields, field.name); });
	}

	void AddField(std::vector<ComponentAccess::Field>& result, const TypeSchema* schema, const SchemaField* description, size_t level,
		const DynamicValue& value, std::string path, std::string name, unsigned int depth)
	{
		ComponentAccess::Field& field = result.emplace_back();
		field.path = path;
		field.name = std::move(name);
		field.depth = depth;
		field.value = value;

		// the parts are fields of their own
		field.value.elements.clear();
		field.value.object = {};

		if (description != nullptr)
		{
			field.minimum = description->minimum;
			field.maximum = description->maximum;

			if (level < description->value.arrays.size())
			{
				field.minCount = static_cast<size_t>(description->value.arrays[level].minCount);
				field.maxCount = static_cast<size_t>(description->value.arrays[level].maxCount);
			}
			else if (value.kind == ValueKind::Enum)
				field.enumValues = schema->enums[description->value.index].values;
		}

		if (value.kind == ValueKind::Array)
			for (size_t i = 0; i < value.elements.size(); i++)
				AddField(result, schema, description, level + 1, value.elements[i], std::format("{}[{}]", path, i), std::format("[{}]", i), depth + 1);
		else if (value.kind == ValueKind::Struct)
			AddFields(result, schema, description != nullptr ? &schema->structs[description->value.index] : nullptr, value.object, path + '.', depth + 1);
	}

	void AddFields(std::vector<ComponentAccess::Field>& result, const TypeSchema* schema, const SchemaStruct* type, const DynamicObject& object,
		const std::string& prefix, unsigned int depth)
	{
		for (const DynamicField& field : object.fields)
			AddField(result, schema, type != nullptr ? type->FindField(field.name) : nullptr, 0, field.value, prefix + field.name, field.name, depth);
	}

	// the field at the path in the schema, and how many of its arrays the path is inside of
	std::pair<const SchemaField*, size_t> FindDescription(const TypeSchema& schema, const SchemaStruct& type, std::string_view path)
	{
		const SchemaStruct* current = &type;
		const SchemaField* field = nullptr;
		size_t level = 0;

		while (!path.empty())
		{
			if (path.front() == '[')
			{
				level++;
				path.remove_prefix((std::min)(path.find(']'), path.size() - 1) + 1);
				continue;
			}

			if (path.front() == '.')
			{
				path.remove_prefix(1);

				if (field != nullptr)
					current = &schema.structs[field->value.index];
			}

			const size_t end = (std::min)(path.find_first_of(".["), path.size());
			field = current->FindField(path.substr(0, end));
			level = 0;

			if (field == nullptr)
				break;

			path.remove_prefix(end);
		}

		return { field, level };
	}

	bool IsNumber(ValueKind kind)
	{
		return kind <= ValueKind::Double;
	}
}

std::vector<ComponentAccess::Component> ComponentAccess::GetComponents(const Scene& scene, Entity entity)
{
	std::vector<std::string> issues;
	std::vector<Component> result;

	const Registry& registry = scene.GetRegistry();

	for (const ComponentType& type : ComponentTypes::GetAllWithUnknown(registry, issues))
		if (!type.isHidden && type.has(registry, entity))
			result.push_back({ type.name, ComponentTypes::Find(type.name) != nullptr, type.save && type.apply, type.remove != nullptr });

	return result;
}

std::vector<std::string> ComponentAccess::GetAddable(const Scene& scene, Entity entity)
{
	std::vector<std::string> result;

	for (const ComponentType& type : ComponentTypes::GetAll())
		if (type.add && !type.has(scene.GetRegistry(), entity) && (!type.findAddProblem || type.findAddProblem(scene, entity).empty()))
			result.push_back(type.name);

	return result;
}

std::vector<ComponentAccess::Refused> ComponentAccess::GetRefused(const Scene& scene, Entity entity)
{
	std::vector<Refused> result;

	for (const ComponentType& type : ComponentTypes::GetAll())
		if (type.add && type.findAddProblem && !type.has(scene.GetRegistry(), entity))
			if (std::string problem = type.findAddProblem(scene, entity); !problem.empty())
				result.push_back({ type.name, std::move(problem) });

	return result;
}

void ComponentAccess::Add(Scene& scene, Entity entity, std::string_view name, const SceneLoadContext& context)
{
	const ComponentType* type = ComponentTypes::Find(name);

	THROW_INTERNAL_ERROR_IF(std::format("The component {} can't be added", name).c_str(), type == nullptr || !type->add);
	THROW_INTERNAL_ERROR_IF(std::format("The entity has a component {} already", name).c_str(), type->has(scene.GetRegistry(), entity));

	if (type->findAddProblem)
	{
		const std::string problem = type->findAddProblem(scene, entity);
		THROW_INTERNAL_ERROR_IF(problem.c_str(), !problem.empty());
	}

	type->add(scene, entity, context);
}

void ComponentAccess::Remove(Scene& scene, Entity entity, std::string_view name, const SceneLoadContext& context)
{
	const ComponentType type = Require(scene, entity, name);

	THROW_OBJECT_STATE_ERROR_IF(std::format("The component {} can't be removed", name).c_str(), !type.remove);
	THROW_INTERNAL_ERROR_IF(std::format("The entity has no component {}", name).c_str(), !type.has(scene.GetRegistry(), entity));
	THROW_OBJECT_STATE_ERROR_IF("The active camera can't be removed",
		type.description == &GetType<CameraComponent>() && scene.GetActiveCamera() == entity);

	type.remove(scene, entity, context);
}

DynamicObject ComponentAccess::GetObject(const Scene& scene, Entity entity, std::string_view name)
{
	const std::vector<std::byte> data = Save(scene, entity, name);

	ObjectReader reader(data, GetEntities(scene));
	DynamicObject object;

	THROW_INTERNAL_ERROR_IF("A component can't be read back", !reader.Read(object));

	return object;
}

std::vector<std::string> ComponentAccess::SetObject(Scene& scene, Entity entity, std::string_view name, const DynamicObject& object,
	const SceneLoadContext& context)
{
	const ComponentType type = RequireEditable(scene, entity, name);

	ObjectWriter writer(GetIds(scene));
	writer.Write(object);

	return ApplyComponent(scene, entity, type, writer.Finish(), context);
}

std::vector<ComponentAccess::Field> ComponentAccess::GetFields(const Scene& scene, Entity entity, std::string_view name)
{
	const ComponentType type = RequireEditable(scene, entity, name);
	const std::shared_ptr<const TypeSchema> schema = GetSchema(type);

	std::vector<Field> result;
	AddFields(result, schema.get(), GetStruct(schema.get(), type), GetObject(scene, entity, name), {}, 0);
	RemoveHidden(result, type);

	return result;
}

std::optional<DynamicValue> ComponentAccess::Get(const Scene& scene, Entity entity, std::string_view name, std::string_view path)
{
	const DynamicObject object = GetObject(scene, entity, name);
	const DynamicValue* value = object.FindPath(path);

	return value == nullptr ? std::nullopt : std::optional<DynamicValue>(*value);
}

std::vector<std::string> ComponentAccess::Set(Scene& scene, Entity entity, std::string_view name, std::string_view path, DynamicValue value,
	const SceneLoadContext& context)
{
	DynamicObject object = GetObject(scene, entity, name);
	DynamicValue* target = object.FindPath(path);

	THROW_INTERNAL_ERROR_IF(std::format("The component {} has no field {}", name, path).c_str(), target == nullptr);

	if (target->kind == ValueKind::Enum && value.kind == ValueKind::String)
		value.kind = ValueKind::Enum;

	if (value.kind != target->kind)
	{
		// elements of an array all have its kind, fields are converted as when a file is read
		const bool isElement = path.ends_with(']');

		if (!IsNumber(value.kind) || !IsNumber(target->kind) || isElement)
			return { std::format("{}.{} was given a value of another type", name, path) };
	}

	if (value.kind == ValueKind::Enum)
	{
		const ComponentType type = RequireEditable(scene, entity, name);

		if (const std::shared_ptr<const TypeSchema> schema = GetSchema(type))
		{
			const SchemaField* field = FindDescription(*schema, *GetStruct(schema.get(), type), path).first;

			// C++ types write only values which they have
			if (field != nullptr && schema->enums[field->value.index].Find(value.text) == nullptr)
				return { std::format("{}.{} has the unknown value {}", name, path, value.text) };
		}
	}

	*target = std::move(value);

	return SetObject(scene, entity, name, object, context);
}

std::vector<std::string> ComponentAccess::SetCount(Scene& scene, Entity entity, std::string_view name, std::string_view path, size_t count,
	const SceneLoadContext& context)
{
	DynamicObject object = GetObject(scene, entity, name);
	DynamicValue* array = object.FindPath(path);

	THROW_INTERNAL_ERROR_IF(std::format("The component {} has no array {}", name, path).c_str(), array == nullptr || array->kind != ValueKind::Array);

	const ComponentType type = RequireEditable(scene, entity, name);
	const std::shared_ptr<const TypeSchema> schema = GetSchema(type);

	DynamicValue element;
	element.kind = array->elementKind;

	if (schema)
	{
		const auto [field, level] = FindDescription(*schema, *GetStruct(schema.get(), type), path);

		THROW_INTERNAL_ERROR_IF("An array is not in the type of its component", field == nullptr || level >= field->value.arrays.size());

		const SchemaArray& limits = field->value.arrays[level];

		if (count < limits.minCount || count > limits.maxCount)
			return { std::format("{}.{} can't have {} elements", name, path, count) };

		element = schema->MakeDefault(field->value, level + 1);
	}
	else if (!array->elements.empty())
		element = array->elements.back();
	else
	{
		element.floats.resize(DynamicDetail::GetFloatCount(element.kind));

		THROW_OBJECT_STATE_ERROR_IF("An empty array without a type can only get elements of a simple kind",
			count != 0 && (element.kind == ValueKind::Array || element.kind == ValueKind::Enum));
	}

	array->elements.resize(count, element);

	return SetObject(scene, entity, name, object, context);
}

std::vector<std::byte> ComponentAccess::Save(const Scene& scene, Entity entity, std::string_view name)
{
	return SaveComponent(scene, entity, RequireEditable(scene, entity, name));
}

std::vector<std::string> ComponentAccess::Load(Scene& scene, Entity entity, std::string_view name, std::span<const std::byte> data,
	const SceneLoadContext& context)
{
	// a removed unknown component has no type left to find
	const ComponentType* registered = ComponentTypes::Find(name);
	const ComponentType type = registered != nullptr ? *registered : DataComponentTypes::CreateUnknown(std::string(name));

	THROW_OBJECT_STATE_ERROR_IF(std::format("The component {} can't be edited", name).c_str(), !type.apply);

	const bool isNew = !type.has(scene.GetRegistry(), entity);

	if (isNew)
	{
		THROW_OBJECT_STATE_ERROR_IF(std::format("The component {} can't be added", name).c_str(), !type.add);

		if (type.findAddProblem)
			if (std::string problem = type.findAddProblem(scene, entity); !problem.empty())
				return { std::move(problem) };

		// such as a body without a physics world
		try
		{
			type.add(scene, entity, context);
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			return { exception.GetErrorString() };
		}
	}

	bool isRefused = false;
	std::vector<std::string> issues = ApplyComponent(scene, entity, type, data, context, &isRefused);

	// a refused load leaves nothing behind
	if (isNew && isRefused && type.remove)
		type.remove(scene, entity, context);

	return issues;
}

std::vector<std::string> ComponentAccess::ApplySchema(Scene& scene, const SceneLoadContext& context)
{
	std::vector<std::string> issues;
	std::vector<Entity> entities;

	scene.GetRegistry().ForEach<DataComponents>([&](Entity entity, const DataComponents&) { entities.push_back(entity); });

	for (const Entity entity : entities)
	{
		std::vector<std::string> names;

		for (const DataComponent& component : scene.GetRegistry().Get<DataComponents>(entity).components)
			names.push_back(component.typeName);

		for (const std::string& name : names)
		{
			const ComponentType* type = ComponentTypes::Find(name);

			if (type == nullptr || !type->apply)
				continue;

			const ComponentType data = DataComponentTypes::CreateUnknown(name);
			const std::vector<std::byte> saved = SaveComponent(scene, entity, data);

			// it has a C++ type by now
			const bool isReplaced = !type->schema;

			if (isReplaced)
			{
				if (type->has(scene.GetRegistry(), entity) || !type->add)
				{
					issues.push_back(std::format("Entity {}: {} stays as data, its type can't be added", scene.GetDisplayName(entity), name));
					continue;
				}

				type->add(scene, entity, context);
			}

			bool isRefused = false;

			for (const std::string& issue : ApplyComponent(scene, entity, *type, saved, context, &isRefused))
				issues.push_back(std::format("Entity {}: {}", scene.GetDisplayName(entity), issue));

			// the data is only given up once the component has it
			if (isReplaced)
			{
				if (!isRefused)
					data.remove(scene, entity, context);
				else if (type->remove)
					type->remove(scene, entity, context);
			}
		}
	}

	return issues;
}
