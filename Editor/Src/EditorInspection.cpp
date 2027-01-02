#include "EditorInspection.h"

#include "Scene/ComponentTypes.h"
#include "Serialization/TypeSchema.h"

#include <algorithm>
#include <map>
#include <unordered_map>

namespace
{
	std::string ToLower(std::string_view text)
	{
		std::string result(text);

		for (char& character : result)
			if (character >= 'A' && character <= 'Z')
				character += 'a' - 'A';

		return result;
	}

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

	// the type of the asset which a string field names
	std::optional<AssetType> GetPathType(std::string_view name)
	{
		const std::string lower = ToLower(name);

		if (!lower.ends_with("path"))
			return std::nullopt;

		if (lower.find("texture") != std::string::npos)
			return AssetType::Texture;

		if (lower.find("mesh") != std::string::npos || lower.find("model") != std::string::npos)
			return AssetType::Model;

		return std::nullopt;
	}

	EditorWidget GetWidget(const ComponentAccess::Field& field)
	{
		const std::string name = ToLower(field.name);

		switch (field.value.kind)
		{
			case ValueKind::Bool:
				return EditorWidget::Bool;

			case ValueKind::Float:
			case ValueKind::Double:
				return EditorWidget::Number;

			case ValueKind::Float2:
				return EditorWidget::Vector;

			case ValueKind::Float3:
				return IsColorName(field.name) ? EditorWidget::Color : EditorWidget::Vector;

			case ValueKind::Float4:
				if (name.find("rotation") != std::string::npos)
					return EditorWidget::Rotation;

				return IsColorName(field.name) ? EditorWidget::Color : EditorWidget::Vector;

			case ValueKind::Float4x4:
				return EditorWidget::Matrix;

			case ValueKind::String:
				return EditorWidget::Text;

			case ValueKind::Enum:
				return EditorWidget::Choice;

			case ValueKind::Entity:
				return EditorWidget::EntityPicker;

			case ValueKind::Struct:
				return EditorWidget::Group;

			case ValueKind::Array:
				return EditorWidget::List;

			default:
				return EditorWidget::Integer;
		}
	}

	bool IsEqual(const DynamicValue& first, const DynamicValue& second)
	{
		return first.kind == second.kind && first.integer == second.integer && first.number == second.number
			&& first.floats == second.floats && first.text == second.text && first.entity == second.entity;
	}

	// how many fields are directly inside of the one at 'index'
	size_t CountParts(const std::vector<ComponentAccess::Field>& fields, size_t index)
	{
		size_t count = 0;

		for (size_t i = index + 1; i < fields.size() && fields[i].depth > fields[index].depth; i++)
			if (fields[i].depth == fields[index].depth + 1)
				count++;

		return count;
	}

	// assets which are named by a field whose name doesn't say it
	std::optional<AssetType> GetNamedType(std::string_view component, std::string_view path)
	{
		if (component == "Decal" && (path == "albedo" || path == "normal"))
			return AssetType::Texture;

		if (component == "AudioSource" && path == "clip")
			return AssetType::Audio;

		return std::nullopt;
	}

	// a field of a body or shape which means nothing for its kind, or for a body which never moves
	bool IsUnused(std::string_view component, const std::vector<ComponentAccess::Field>& fields, const ComponentAccess::Field& field)
	{
		if (component != "PhysicsBody" && component != "Primitive")
			return false;

		const size_t dot = field.path.rfind('.');
		const std::string parent = dot == std::string::npos ? std::string() : field.path.substr(0, dot + 1);

		const auto getText = [&](const std::string& path) -> std::string_view
			{
				const auto found = std::ranges::find(fields, path, &ComponentAccess::Field::path);

				return found == fields.end() ? std::string_view() : std::string_view(found->value.text);
			};

		if (component == "PhysicsBody" && parent.empty())
			return getText("motionType") == "Static" && (field.name == "mass" || field.name == "linearDamping" || field.name == "angularDamping"
				|| field.name == "gravityEnabled" || field.name == "lockedAxes" || field.name == "centerOfMass" || field.name == "linearVelocity"
				|| field.name == "angularVelocity");

		const bool isPrimitive = component == "Primitive";

		if (!parent.starts_with(isPrimitive ? "description." : "shape."))
			return false;

		const std::string_view kind = getText(parent + (isPrimitive ? "type" : "kind"));

		if (kind.empty())
			return false;

		if (field.name == "halfExtents")
			return kind != "Box" && kind != "Pyramid" && kind != "Plane";

		if (field.name == "radius")
			return kind != "Sphere" && kind != "Capsule";

		if (field.name == "height")
			return kind != "Capsule";

		return field.name == "parts" && kind != "Compound";
	}

	std::vector<EditorField> MakeFields(const std::string& component, std::vector<ComponentAccess::Field> fields)
	{
		std::vector<EditorField> result;

		// deeper fields of a struct which is shown as one control are left out
		std::optional<unsigned int> hiddenBelow;

		for (size_t i = 0; i < fields.size(); i++)
		{
			const ComponentAccess::Field& field = fields[i];

			if (hiddenBelow && field.depth > *hiddenBelow)
				continue;

			hiddenBelow.reset();

			if (IsUnused(component, fields, field))
			{
				hiddenBelow = field.depth;
				continue;
			}

			EditorField shown;
			shown.field = field;
			shown.widget = GetWidget(field);

			if (shown.widget == EditorWidget::List)
				shown.count = CountParts(fields, i);

			if (shown.widget == EditorWidget::Group)
			{
				const std::string type = GetStructName(component, field.path);
				std::optional<AssetType> asset;

				if (type == "AssetPath")
					asset = FindAssetType(ToLower(field.name));
				else if (const size_t suffix = type.find(" reference"); suffix != std::string::npos)
					asset = FindAssetType(type.substr(0, suffix));

				if (asset)
				{
					shown.widget = EditorWidget::Asset;
					shown.assetType = asset;
					shown.assetId = field.path + ".id";

					if (type == "AssetPath")
						shown.assetPath = field.path + ".path";

					hiddenBelow = field.depth;
				}
			}
			else if (shown.widget == EditorWidget::Text)
			{
				std::optional<AssetType> asset = GetPathType(field.name);

				if (!asset)
					asset = GetNamedType(component, field.path);

				if (asset)
				{
					shown.widget = EditorWidget::Asset;
					shown.assetType = asset;
					shown.assetPath = field.path;
				}
			}

			if (shown.widget == EditorWidget::Group)
				for (size_t part = i + 1; part < fields.size() && fields[part].depth > field.depth; part++)
					if (fields[part].depth == field.depth + 1 && fields[part].value.kind == ValueKind::String)
						if (shown.summary.empty() || fields[part].name == "name")
							shown.summary = fields[part].value.text;

			result.push_back(std::move(shown));
		}

		return result;
	}

	// marks the fields of 'view' which differ in 'other'
	void Compare(std::vector<EditorField>& view, const std::vector<ComponentAccess::Field>& other)
	{
		std::map<std::string_view, size_t> indices;

		for (size_t i = 0; i < other.size(); i++)
			indices.emplace(other[i].path, i);

		for (EditorField& field : view)
		{
			if (field.isMixed)
				continue;

			const auto find = [&](const std::string& path) -> const ComponentAccess::Field*
				{
					const auto found = indices.find(path);

					return found == indices.end() ? nullptr : &other[found->second];
				};

			const ComponentAccess::Field* same = find(field.field.path);

			if (same == nullptr)
				field.isMixed = true;
			else if (field.widget == EditorWidget::List)
				field.isMixed = CountParts(other, indices.at(field.field.path)) != field.count;
			else if (field.widget == EditorWidget::Asset && !field.assetId.empty())
			{
				const ComponentAccess::Field* id = find(field.assetId);

				// the values of the parts are compared through the id, which the view doesn't keep
				field.isMixed = id == nullptr || !field.field.value.object.Find("id")
					|| !IsEqual(id->value, *field.field.value.object.Find("id"));
			}
			else if (field.widget != EditorWidget::Group)
				field.isMixed = !IsEqual(field.field.value, same->value);
		}
	}
}

std::vector<EditorComponentView> InspectSelection(const EditorDocument& document, size_t maxCompared)
{
	const Scene& scene = document.GetScene();
	const std::vector<Entity> entities = document.GetSelectedEntities();

	std::vector<EditorComponentView> views;

	if (entities.empty())
		return views;

	for (ComponentAccess::Component& component : ComponentAccess::GetComponents(scene, entities.front()))
	{
		EditorComponentView view;
		view.component = std::move(component);
		views.push_back(std::move(view));
	}

	// the transform comes first, it is what is changed most
	std::ranges::stable_partition(views, [](const EditorComponentView& view) { return view.component.name == "Transform"; });

	const size_t compared = (std::min)(entities.size(), maxCompared);

	for (size_t i = 1; i < entities.size(); i++)
	{
		const std::vector<ComponentAccess::Component> components = ComponentAccess::GetComponents(scene, entities[i]);

		std::erase_if(views, [&](const EditorComponentView& view)
			{
				return std::ranges::find(components, view.component.name, &ComponentAccess::Component::name) == components.end();
			});
	}

	for (EditorComponentView& view : views)
	{
		const std::string& name = view.component.name;

		if (name == "PhysicsBody")
			view.note = "The scale of the entity is not part of a body: its shape has sizes of its own";

		if (!view.component.isEditable)
			continue;

		std::vector<ComponentAccess::Field> fields = ComponentAccess::GetFields(scene, entities.front(), name);

		// the ids of assets are inside of their structs, which GetFields lists as fields of their own
		view.fields = MakeFields(name, fields);

		for (EditorField& field : view.fields)
			if (!field.assetId.empty())
				if (const auto id = std::ranges::find(fields, field.assetId, &ComponentAccess::Field::path); id != fields.end())
					field.field.value.object.Set("id", id->value);

		for (size_t i = 1; i < compared; i++)
			Compare(view.fields, ComponentAccess::GetFields(scene, entities[i], name));
	}

	return views;
}

std::vector<ComponentAccess::Refused> GetRefusedComponents(const EditorDocument& document)
{
	const std::vector<std::string> addable = GetAddableComponents(document);
	const std::vector<Entity> entities = document.GetSelectedEntities();

	std::vector<ComponentAccess::Refused> result;

	for (size_t i = 0; i < (std::min)(entities.size(), size_t(64)); i++)
		for (ComponentAccess::Refused& refused : ComponentAccess::GetRefused(document.GetScene(), entities[i]))
			if (std::ranges::find(addable, refused.name) == addable.end()
				&& std::ranges::find(result, refused.name, &ComponentAccess::Refused::name) == result.end())
				result.push_back(std::move(refused));

	std::ranges::sort(result, {}, &ComponentAccess::Refused::name);

	return result;
}

std::vector<std::string> GetAddableComponents(const EditorDocument& document)
{
	std::vector<std::string> result;

	const std::vector<Entity> entities = document.GetSelectedEntities();

	for (size_t i = 0; i < (std::min)(entities.size(), size_t(64)); i++)
		for (std::string& name : ComponentAccess::GetAddable(document.GetScene(), entities[i]))
			if (std::ranges::find(result, name) == result.end())
				result.push_back(std::move(name));

	std::ranges::sort(result);

	return result;
}

bool IsColorName(std::string_view name)
{
	const std::string lower = ToLower(name);

	return lower.find("color") != std::string::npos || lower.find("colour") != std::string::npos || lower.find("tint") != std::string::npos;
}

std::string GetStructName(std::string_view component, std::string_view path)
{
	const ComponentType* type = ComponentTypes::Find(component);

	if (type == nullptr)
		return {};

	const std::shared_ptr<const TypeSchema> schema = GetSchema(*type);

	if (!schema)
		return {};

	const SchemaStruct* current = schema->FindType(type->description != nullptr ? type->description->GetName() : type->name);
	const SchemaField* field = nullptr;
	size_t level = 0;

	while (current != nullptr && !path.empty())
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
			current = field != nullptr && field->value.kind == ValueKind::Struct ? &schema->structs[field->value.index] : nullptr;
			continue;
		}

		const size_t end = (std::min)(path.find_first_of(".["), path.size());
		field = current->FindField(path.substr(0, end));
		level = 0;

		if (field == nullptr)
			return {};

		path.remove_prefix(end);
	}

	if (field == nullptr || field->value.kind != ValueKind::Struct || level != field->value.arrays.size())
		return {};

	return schema->structs[field->value.index].name;
}

bool ContainsText(std::string_view text, std::string_view part)
{
	return ToLower(text).find(ToLower(part)) != std::string::npos;
}
