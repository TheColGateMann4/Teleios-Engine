#include "MaterialAccess.h"

#include "Assets/ModelContent.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "Scene/EditReferences.h"
#include "Scene/MaterialDescription.h"
#include "Scene/MaterialFit.h"
#include "Scene/ModelData.h"
#include "Scene/ModelImporter.h"
#include "Scene/Scene.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Serialization/ObjectWriter.h"

#include <algorithm>
#include <format>
#include <set>

namespace
{
	using Properties = MaterialProperties::MaterialProperties;
	using Workflow = MaterialProperties::MaterialWorkflow;

	constexpr std::string_view skinnedSuffix = "#skinned";
	constexpr double largestSpecular = 150.0; // as the sliders of the inspector

	struct EditedValue
	{
		std::string name;
		DirectX::XMFLOAT4 value = {};
	};

	struct EditedTexture
	{
		std::string name;
		std::string path;
	};

	// everything of a material, for the bytes of undo
	struct EditedMaterial
	{
		std::string filePath;
		bool isSkinned = false;
		Properties properties;
		std::string shader;
		std::vector<EditedValue> parameters;
		std::vector<EditedTexture> textures;
		std::uint64_t renderTexture = 0;
	};

	void Describe(TypeBuilder<EditedValue>& type)
	{
		type.SetName("EditedValue");
		type.Field("name", &EditedValue::name);
		type.Field("value", &EditedValue::value);
	}

	void Describe(TypeBuilder<EditedTexture>& type)
	{
		type.SetName("EditedTexture");
		type.Field("name", &EditedTexture::name);
		type.Field("path", &EditedTexture::path);
	}

	void Describe(TypeBuilder<EditedMaterial>& type)
	{
		type.SetName("EditedMaterial");
		type.Field("filePath", &EditedMaterial::filePath);
		type.Field("isSkinned", &EditedMaterial::isSkinned);
		type.Field("properties", &EditedMaterial::properties);
		type.Field("shader", &EditedMaterial::shader);
		type.Field("parameters", &EditedMaterial::parameters);
		type.Field("textures", &EditedMaterial::textures);
		type.Field("renderTexture", &EditedMaterial::renderTexture);
	}

	EditReferences<RenderTexture>& GetRenderTextures()
	{
		static EditReferences<RenderTexture> references;

		return references;
	}

	bool IsFree(const Scene& scene, const std::string& name)
	{
		return !scene.GetMaterialNames().contains(name) && FindMaterialUsers(scene, name).empty();
	}

	std::string MakeFreeName(const Scene& scene, const std::string& name)
	{
		std::string result = name;

		for (int number = 2; !IsFree(scene, result); number++)
			result = std::format("{} {}", name, number);

		return result;
	}

	void CheckNewName(std::string_view name)
	{
		THROW_INTERNAL_ERROR_IF("A material needs a name without '@' which doesn't start with '$'",
			name.empty() || name.front() == '$' || name.find('@') != std::string_view::npos);
	}

	// a material of a model of a scene without Graphics, which has no object of it: read from the model of a mesh which uses it
	std::optional<MaterialData> FindModelData(const Scene& scene, const std::string& name)
	{
		const Registry& registry = scene.GetRegistry();

		for (const Entity entity : FindMaterialUsers(scene, name))
		{
			const std::vector<std::string>& materials = registry.Get<MaterialComponent>(entity).materials;
			const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

			for (size_t i = 0; sources != nullptr && i < materials.size() && i < sources->meshes.size(); i++)
			{
				const MeshSource& source = sources->meshes[i];

				if (materials[i] != name || source.type != MeshSourceType::ModelMesh)
					continue;

				const std::shared_ptr<const ModelData> model = ModelContent::LoadShared(source.path);
				const std::string modelName = ModelImporter::GetModelName(source.path);
				const bool isSkinned = name.ends_with(skinnedSuffix);

				for (const ModelMaterialData& material : model->materials)
					if (modelName + '@' + material.name + (isSkinned ? std::string(skinnedSuffix) : std::string()) == name)
						return MaterialData{ source.path.substr(0, source.path.find_last_of("/\\") + 1), material.properties, isSkinned };
			}
		}

		return std::nullopt;
	}

	bool IsOfScene(const Scene& scene, const std::string& name)
	{
		return scene.GetMaterialData().contains(name);
	}

	std::optional<MaterialData> FindData(const Scene& scene, const std::string& name)
	{
		if (std::optional<MaterialData> data = scene.FindMaterialData(name))
			return data;

		return FindModelData(scene, name);
	}

	MaterialData Require(const Scene& scene, const std::string& name)
	{
		std::optional<MaterialData> data = FindData(scene, name);

		THROW_INTERNAL_ERROR_IF(std::format("There is no material \"{}\"", name).c_str(), !data);

		return std::move(*data);
	}

	void RequireOfScene(const Scene& scene, const std::string& name)
	{
		THROW_INTERNAL_ERROR_IF(std::format("There is no material \"{}\"", name).c_str(), !FindData(scene, name));
		THROW_OBJECT_STATE_ERROR_IF("A material of a model can't be changed, see MakeSceneMaterial", !IsOfScene(scene, name));
	}

// the tables of member pointers never leave this file, so another layout by another compiler does not matter
#pragma warning(push)
#pragma warning(disable : 4371)

	// a map as a field shows it: the whole path, empty for none
	struct Map
	{
		const char* path;
		std::string Properties::* member;
		bool Properties::* flag;
		Workflow workflow; // none for both
	};

	const Map maps[] =
	{
		{ "color.albedoMap", &Properties::albedoMapPath, &Properties::hasAlbedoMap, Workflow::none },
		{ "metalness.metalnessMap", &Properties::specularMetalnessMapPath, &Properties::hasMetalnessMap, Workflow::metalnessRoughness },
		{ "metalness.roughnessMap", &Properties::glosinessRoughnessMapPath, &Properties::hasRoughnessMap, Workflow::metalnessRoughness },
		{ "specular.specularMap", &Properties::specularMetalnessMapPath, &Properties::hasSpecularMap, Workflow::specularGlossiness },
		{ "specular.glossinessMap", &Properties::glosinessRoughnessMapPath, &Properties::hasGlosinessMap, Workflow::specularGlossiness },
		{ "normal.map", &Properties::normalMapPath, &Properties::hasNormalMap, Workflow::none },
		{ "ambient.map", &Properties::ambientMapPath, &Properties::hasAmbientMap, Workflow::none }
	};

	const Map& FindMap(std::string_view path)
	{
		return *std::ranges::find_if(maps, [path](const Map& map) { return path == map.path; });
	}

	bool IsShown(const Properties& properties, const Map& map)
	{
		// one texture with both has no flag of its own in all models
		const bool isCombined = map.member == &Properties::specularMetalnessMapPath && map.workflow == Workflow::metalnessRoughness
			&& properties.roughnessMetalnessInOneTexture;

		return properties.*map.flag || isCombined;
	}

	std::string GetMapPath(const MaterialData& data, const Map& map)
	{
		const std::string& path = data.properties.*map.member;

		// a render texture stands for the albedo map
		if (path.empty() || !IsShown(data.properties, map))
			return {};

		return data.filePath + path;
	}

	void UpdateHasAnyMap(Properties& properties)
	{
		properties.hasAnyMap = properties.renderTexture != nullptr || properties.roughnessMetalnessInOneTexture
			|| std::ranges::any_of(maps, [&properties](const Map& map) { return properties.*map.flag; });
	}

	// one folder stands before all maps, it stays as long as all of them are in it
	void SetMapPath(MaterialData& data, const Map& map, const std::string& value)
	{
		std::string Properties::* const members[] = { &Properties::albedoMapPath, &Properties::normalMapPath,
			&Properties::specularMetalnessMapPath, &Properties::glosinessRoughnessMapPath, &Properties::ambientMapPath };

		for (const auto member : members)
			if (std::string& path = data.properties.*member; !path.empty())
				path = data.filePath + path;

		data.properties.*map.member = value;
		data.properties.*map.flag = !value.empty();

		if (value.empty() && map.member == &Properties::specularMetalnessMapPath)
			data.properties.roughnessMetalnessInOneTexture = false;

		if (map.member == &Properties::albedoMapPath)
			data.properties.renderTexture = nullptr;

		const bool isInFolder = std::ranges::all_of(members, [&data](const auto member)
			{
				return (data.properties.*member).empty() || (data.properties.*member).starts_with(data.filePath);
			});

		if (isInFolder)
		{
			for (const auto member : members)
				if (std::string& path = data.properties.*member; !path.empty())
					path = path.substr(data.filePath.size());
		}
		else
			data.filePath.clear();

		UpdateHasAnyMap(data.properties);
	}

	struct Number
	{
		const char* path;
		float Properties::* member;
		double maximum;
	};

	const Number numbers[] =
	{
		{ "general.opacity", &Properties::opacity, 1.0 },
		{ "metalness.metalness", &Properties::metalness, 1.0 },
		{ "metalness.roughness", &Properties::roughness, 1.0 },
		{ "specular.specular", &Properties::specular, largestSpecular },
		{ "specular.glossiness", &Properties::glosiness, largestSpecular }
	};

	struct Color
	{
		const char* path;
		DirectX::XMFLOAT3 Properties::* member;
	};

	const Color colors[] =
	{
		{ "color.albedo", &Properties::albedo },
		{ "metalness.reflectivity", &Properties::reflective },
		{ "specular.specularColor", &Properties::specularColor },
		{ "ambient.color", &Properties::ambient }
	};

	struct Switch
	{
		const char* path;
		bool Properties::* member;
	};

	const Switch switches[] =
	{
		{ "general.isTransparent", &Properties::isTransparent },
		{ "general.twoSided", &Properties::twoSided },
		{ "general.isUnlit", &Properties::isUnlit },
		{ "color.ignoreMapAlpha", &Properties::ignoreDiffseAlpha },
		{ "color.isMapMirrored", &Properties::isTextureMirrored },
		{ "metalness.isOneTexture", &Properties::roughnessMetalnessInOneTexture }
	};

#pragma warning(pop)

	const char* GetWorkflowName(Workflow workflow)
	{
		switch (workflow)
		{
			case Workflow::metalnessRoughness: return "metalnessRoughness";
			case Workflow::specularGlossiness: return "specularGlossiness";
			case Workflow::none:
			default: return "none";
		}
	}

	constexpr std::string_view parameterPrefix = "shader.parameters.";
	constexpr std::string_view texturePrefix = "shader.textures.";

	std::vector<MaterialAccess::Field> Describe(const MaterialData& data)
	{
		const Properties& properties = data.properties;
		std::vector<MaterialAccess::Field> fields;

		const auto add = [&fields](std::string path, DynamicValue value) -> MaterialAccess::Field&
			{
				MaterialAccess::Field& field = fields.emplace_back();
				field.name = path.substr(path.find_last_of('.') + 1);
				field.depth = static_cast<unsigned int>(std::ranges::count(path, '.'));
				field.path = std::move(path);
				field.value = std::move(value);

				return field;
			};

		const auto addGroup = [&add](const char* path)
			{
				DynamicValue value;
				value.kind = ValueKind::Struct;
				add(path, std::move(value));
			};

		const auto addSwitch = [&](std::string_view path)
			{
				const Switch& found = *std::ranges::find_if(switches, [path](const Switch& entry) { return path == entry.path; });
				add(found.path, DynamicValue::Make(properties.*found.member));
			};

		const auto addNumber = [&](std::string_view path)
			{
				const Number& found = *std::ranges::find_if(numbers, [path](const Number& entry) { return path == entry.path; });
				MaterialAccess::Field& field = add(found.path, DynamicValue::Make(properties.*found.member));
				field.minimum = 0.0;
				field.maximum = found.maximum;
			};

		const auto addColor = [&](std::string_view path)
			{
				const Color& found = *std::ranges::find_if(colors, [path](const Color& entry) { return path == entry.path; });
				add(found.path, DynamicValue::Make(properties.*found.member)).minimum = 0.0;
			};

		const auto addMap = [&](const char* path) { add(path, DynamicValue::Make(GetMapPath(data, FindMap(path)))); };

		addGroup("general");
		add("general.workflow", DynamicValue::MakeEnum(GetWorkflowName(properties.materialWorkflow))).enumValues =
			{ "metalnessRoughness", "specularGlossiness" };
		addSwitch("general.isTransparent");
		addNumber("general.opacity");
		addSwitch("general.twoSided");
		addSwitch("general.isUnlit");

		addGroup("color");
		addColor("color.albedo");
		addMap("color.albedoMap");
		addSwitch("color.ignoreMapAlpha");
		addSwitch("color.isMapMirrored");

		if (properties.materialWorkflow == Workflow::metalnessRoughness)
		{
			addGroup("metalness");
			addNumber("metalness.metalness");
			addNumber("metalness.roughness");
			addColor("metalness.reflectivity");
			addMap("metalness.metalnessMap");
			addSwitch("metalness.isOneTexture");
			addMap("metalness.roughnessMap");
		}
		else if (properties.materialWorkflow == Workflow::specularGlossiness)
		{
			addGroup("specular");
			addColor("specular.specularColor");
			addNumber("specular.specular");
			addNumber("specular.glossiness");
			addMap("specular.specularMap");
			addMap("specular.glossinessMap");
		}

		addGroup("normal");
		addMap("normal.map");

		addGroup("ambient");
		addColor("ambient.color");
		addMap("ambient.map");

		// of a surface shader only what the material has is known, an editor has no code of a game
		addGroup("shader");
		add("shader.name", DynamicValue::Make(properties.surface.shader));

		if (!properties.surface.parameters.empty())
		{
			addGroup("shader.parameters");

			for (const MaterialProperties::SurfaceValue& parameter : properties.surface.parameters)
				add(std::string(parameterPrefix) + parameter.name, DynamicValue::Make(parameter.value));
		}

		if (!properties.surface.textures.empty())
		{
			addGroup("shader.textures");

			for (const MaterialProperties::SurfaceTexturePath& texture : properties.surface.textures)
				add(std::string(texturePrefix) + texture.name, DynamicValue::Make(texture.path));
		}

		return fields;
	}

	// the value has the kind of the field and is within its limits
	void Apply(MaterialData& data, std::string_view path, const DynamicValue& value)
	{
		Properties& properties = data.properties;

		if (path == "general.workflow")
		{
			const Workflow workflow = value.text == GetWorkflowName(Workflow::specularGlossiness) ? Workflow::specularGlossiness : Workflow::metalnessRoughness;

			if (workflow == properties.materialWorkflow)
				return;

			// the maps of one workflow mean nothing in the other
			for (const Map& map : maps)
				if (map.workflow != Workflow::none)
				{
					properties.*map.flag = false;
					properties.*map.member = {};
				}

			properties.roughnessMetalnessInOneTexture = false;
			properties.materialWorkflow = workflow;
			UpdateHasAnyMap(properties);
		}
		else if (path == "shader.name")
			properties.surface.shader = value.text;
		else if (path.starts_with(parameterPrefix))
			std::ranges::find(properties.surface.parameters, path.substr(parameterPrefix.size()), &MaterialProperties::SurfaceValue::name)->value =
				*value.Get<DirectX::XMFLOAT4>();
		else if (path.starts_with(texturePrefix))
			std::ranges::find(properties.surface.textures, path.substr(texturePrefix.size()), &MaterialProperties::SurfaceTexturePath::name)->path = value.text;
		else if (const auto map = std::ranges::find_if(maps, [path](const Map& entry) { return path == entry.path; }); map != std::end(maps))
			SetMapPath(data, *map, value.text);
		else if (const auto number = std::ranges::find_if(numbers, [path](const Number& entry) { return path == entry.path; }); number != std::end(numbers))
			properties.*number->member = *value.Get<float>();
		else if (const auto color = std::ranges::find_if(colors, [path](const Color& entry) { return path == entry.path; }); color != std::end(colors))
			properties.*color->member = *value.Get<DirectX::XMFLOAT3>();
		else
		{
			const Switch& found = *std::ranges::find_if(switches, [path](const Switch& entry) { return path == entry.path; });
			properties.*found.member = *value.Get<bool>();
			UpdateHasAnyMap(properties);
		}
	}

	std::vector<std::string> Replace(Scene& scene, const std::string& name, MaterialData data, const SceneLoadContext& context)
	{
		std::string problem = scene.ReplaceMaterial(context, name, std::move(data));

		if (problem.empty())
			return {};

		return { std::move(problem) };
	}

	// changes the names in the MaterialComponents, and makes the meshes again. Returns why nothing was changed
	std::vector<std::string> MoveUsers(Scene& scene, const std::string& from, const std::string& to, const MaterialData& data,
		const SceneLoadContext& context)
	{
		const std::vector<Entity> users = FindMaterialUsers(scene, from);

		if (context.graphics != nullptr)
			for (const Entity entity : users)
				if (std::string problem = FindMaterialProblem(scene, entity, from, data); !problem.empty())
					return { std::move(problem) };

		const auto move = [&](Entity entity, const std::vector<std::string>& materials) -> std::vector<std::string>
			{
				// without Graphics there are no meshes, and a material of a model has no name which could be checked
				if (context.graphics == nullptr)
				{
					scene.GetRegistry().Get<MaterialComponent>(entity).materials = materials;

					return {};
				}

				DynamicValue value;
				value.kind = ValueKind::Array;
				value.elementKind = ValueKind::String;

				for (const std::string& material : materials)
					value.elements.push_back(DynamicValue::Make(material));

				return ComponentAccess::Set(scene, entity, "MaterialList", "materials", std::move(value), context);
			};

		std::vector<std::pair<Entity, std::vector<std::string>>> moved;

		for (const Entity entity : users)
		{
			const std::vector<std::string> before = scene.GetRegistry().Get<MaterialComponent>(entity).materials;
			std::vector<std::string> after = before;
			std::ranges::replace(after, from, to);

			std::vector<std::string> issues = move(entity, after);

			if (!issues.empty())
			{
				for (const auto& [done, materials] : moved)
					move(done, materials);

				return issues;
			}

			moved.emplace_back(entity, before);
		}

		return {};
	}
}

std::vector<MaterialAccess::Info> MaterialAccess::GetMaterials(const Scene& scene)
{
	std::set<std::string> names;

	for (const std::string& name : scene.GetMaterialNames())
		names.insert(name);

	std::unordered_map<std::string, size_t> userCounts;

	scene.GetRegistry().ForEach<MaterialComponent>([&](Entity entity, const MaterialComponent& component)
		{
			if (!scene.IsAlive(entity))
				return;

			// once for an entity which has it on several meshes
			for (const std::string& name : std::set<std::string>(component.materials.begin(), component.materials.end()))
			{
				userCounts[name]++;

				// those of models of a scene without Graphics are only known by the entities
				if (name.find('@') != std::string::npos)
					names.insert(name);
			}
		});

	std::vector<Info> result;

	for (const std::string& name : names)
	{
		if (name.starts_with('$'))
			continue;

		const std::optional<MaterialData> data = scene.FindMaterialData(name);

		result.push_back({ name, IsOfScene(scene, name) ? Origin::Scene : Origin::Model,
			data ? data->isSkinned : name.ends_with(skinnedSuffix), userCounts[name] });
	}

	return result;
}

std::vector<Entity> MaterialAccess::GetUsers(const Scene& scene, std::string_view name)
{
	return FindMaterialUsers(scene, std::string(name));
}

std::string MaterialAccess::Add(Scene& scene, std::string_view name, const SceneLoadContext& context)
{
	CheckNewName(name);

	const std::string result = MakeFreeName(scene, std::string(name));
	const std::vector<std::string> issues = Replace(scene, result, Material::DescribeColored({ 0.5f, 0.5f, 0.5f }, 0.5f, 0.0f), context);

	THROW_INTERNAL_ERROR_IF(issues.front().c_str(), !issues.empty());

	return result;
}

std::string MaterialAccess::Duplicate(Scene& scene, std::string_view name, std::string_view newName, const SceneLoadContext& context)
{
	CheckNewName(newName);

	const std::string result = MakeFreeName(scene, std::string(newName));
	const std::vector<std::string> issues = Replace(scene, result, Require(scene, std::string(name)), context);

	if (!issues.empty())
	{
		THROW_INTERNAL_ERROR(issues.front().c_str());
	}

	return result;
}

std::string MaterialAccess::MakeSceneMaterial(Scene& scene, std::string_view name, const SceneLoadContext& context)
{
	const std::string from(name);
	const MaterialData data = Require(scene, from);

	THROW_OBJECT_STATE_ERROR_IF("The material is one of the scene already", IsOfScene(scene, from));

	// without the model and the mark of skinned ones
	std::string base = from.substr(from.find_last_of('@') + 1);

	if (base.ends_with(skinnedSuffix))
		base.resize(base.size() - skinnedSuffix.size());

	if (base.empty() || base.front() == '$')
		base = "Material";

	const std::string result = MakeFreeName(scene, base);

	std::vector<std::string> issues = Replace(scene, result, data, context);

	if (issues.empty())
	{
		issues = MoveUsers(scene, from, result, data, context);

		if (!issues.empty())
			scene.RemoveMaterial(context.graphics, result);
	}

	if (!issues.empty())
	{
		THROW_INTERNAL_ERROR(issues.front().c_str());
	}

	return result;
}

void MaterialAccess::Rename(Scene& scene, std::string_view name, std::string_view newName)
{
	const std::string from(name);
	const std::string to(newName);

	RequireOfScene(scene, from);
	CheckNewName(to);

	THROW_INTERNAL_ERROR_IF("There is a material of the new name already", from != to && !IsFree(scene, to));

	scene.RenameMaterial(from, to);
}

std::vector<std::string> MaterialAccess::Remove(Scene& scene, std::string_view name, const SceneLoadContext& context, std::string_view replacement)
{
	const std::string from(name);
	const std::string to(replacement);

	RequireOfScene(scene, from);

	if (!FindMaterialUsers(scene, from).empty())
	{
		if (to.empty() || to == from)
			return { std::format("{} is used, it only goes with a replacement", from) };

		// one of a model may have no users and, without Graphics, nothing else either
		const std::optional<MaterialData> data = FindData(scene, to);

		THROW_INTERNAL_ERROR_IF("There is no material of the replacement",
			!data && (context.graphics != nullptr || to.find('@') == std::string::npos));

		const bool isSkinned = data ? data->isSkinned : to.ends_with(skinnedSuffix);

		if (isSkinned != Require(scene, from).isSkinned)
			return { std::format("{} and {} are not both for skinned meshes", from, to) };

		if (std::vector<std::string> issues = MoveUsers(scene, from, to, data.value_or(MaterialData()), context); !issues.empty())
			return issues;
	}

	scene.RemoveMaterial(context.graphics, from);

	return {};
}

std::vector<MaterialAccess::Field> MaterialAccess::GetFields(const Scene& scene, std::string_view name)
{
	return Describe(Require(scene, std::string(name)));
}

std::optional<DynamicValue> MaterialAccess::Get(const Scene& scene, std::string_view name, std::string_view path)
{
	for (Field& field : GetFields(scene, name))
		if (field.path == path)
			return std::move(field.value);

	return std::nullopt;
}

std::vector<std::string> MaterialAccess::Set(Scene& scene, std::string_view name, std::string_view path, DynamicValue value,
	const SceneLoadContext& context)
{
	const std::string material(name);

	RequireOfScene(scene, material);

	MaterialData data = Require(scene, material);
	const std::vector<Field> fields = Describe(data);
	const auto field = std::ranges::find(fields, path, &Field::path);

	THROW_INTERNAL_ERROR_IF(std::format("The material {} has no field {}", material, path).c_str(),
		field == fields.end() || field->value.kind == ValueKind::Struct);

	const ValueKind kind = field->value.kind;

	if (kind == ValueKind::Enum && value.kind == ValueKind::String)
		value.kind = ValueKind::Enum;

	// numbers of any kind do for a number
	if (kind == ValueKind::Float && value.kind <= ValueKind::Double)
		value = DynamicValue::Make(value.Get<float>().value_or(std::numeric_limits<float>::quiet_NaN()));

	if (value.kind != kind)
		return { std::format("{}.{} was given a value of another type", material, path) };

	if (kind == ValueKind::Enum && !std::ranges::contains(field->enumValues, value.text))
		return { std::format("{}.{} has the unknown value {}", material, path, value.text) };

	for (const float number : value.floats)
		if (!std::isfinite(number) || (field->minimum && number < *field->minimum) || (field->maximum && number > *field->maximum))
			return { std::format("{}.{} is out of range", material, path) };

	// no change must not change how a map is kept
	if (value.text == field->value.text && value.floats == field->value.floats && value.integer == field->value.integer)
		return {};

	Apply(data, path, value);

	return Replace(scene, material, std::move(data), context);
}

std::vector<std::byte> MaterialAccess::Save(const Scene& scene, std::string_view name)
{
	const MaterialData data = Require(scene, std::string(name));

	EditedMaterial edited;
	edited.filePath = data.filePath;
	edited.isSkinned = data.isSkinned;
	edited.properties = data.properties;
	edited.shader = data.properties.surface.shader;

	for (const MaterialProperties::SurfaceValue& parameter : data.properties.surface.parameters)
		edited.parameters.push_back({ parameter.name, parameter.value });

	for (const MaterialProperties::SurfaceTexturePath& texture : data.properties.surface.textures)
		edited.textures.push_back({ texture.name, texture.path });

	edited.renderTexture = GetRenderTextures().Keep(data.properties.renderTexture);

	ObjectWriter writer;
	writer.Write(edited);

	return writer.Finish();
}

std::vector<std::string> MaterialAccess::Load(Scene& scene, std::string_view name, std::span<const std::byte> data, const SceneLoadContext& context)
{
	const std::string material(name);

	THROW_OBJECT_STATE_ERROR_IF("A material of a model can't be changed, see MakeSceneMaterial",
		FindData(scene, material) && !IsOfScene(scene, material));

	ObjectReader reader(data);
	EditedMaterial edited;
	EditDetail::Read(reader, edited);

	MaterialData result{ edited.filePath, edited.properties, edited.isSkinned };
	result.properties.surface.shader = edited.shader;

	for (const EditedValue& parameter : edited.parameters)
		result.properties.surface.parameters.push_back({ parameter.name, parameter.value });

	for (const EditedTexture& texture : edited.textures)
		result.properties.surface.textures.push_back({ texture.name, texture.path });

	result.properties.renderTexture = std::const_pointer_cast<RenderTexture>(GetRenderTextures().Find(edited.renderTexture));

	return Replace(scene, material, std::move(result), context);
}
