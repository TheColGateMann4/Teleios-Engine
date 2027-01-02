#include "EditorMaterials.h"

#include "Scene/ComponentAccess.h"
#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MaterialComponent.h"

#include <algorithm>
#include <filesystem>
#include <format>

namespace
{
	// runs the function and turns what it throws into an issue
	bool Try(EditorContext& context, const std::function<void()>& function)
	{
		try
		{
			function();

			return true;
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			context.issues.push_back(exception.GetErrorString());
		}
		catch (const ErrorHandler::Exception& exception)
		{
			context.issues.push_back(exception.what());
		}
		catch (const std::exception& exception)
		{
			context.issues.push_back(exception.what());
		}

		return false;
	}

	bool IsOfScene(const Scene& scene, const std::string& name)
	{
		return scene.GetMaterialData().contains(name);
	}

	struct MaterialState
	{
		std::string name;
		// empty: the scene has none of the name
		std::optional<std::vector<std::byte>> before;
		std::optional<std::vector<std::byte>> after;
	};

	struct UserState
	{
		std::uint64_t id = 0;
		std::vector<std::string> before;
		std::vector<std::string> after;
	};

	// changes materials of the scene and which entities have which. What an operation touches is kept before and after,
	// so one command does for all operations, and an operation which fails half way leaves nothing behind
	class MaterialCommand : public EditorCommand
	{
	public:
		using Operation = std::function<bool(EditorContext& context, MaterialCommand& command)>;

		// commands with the same name can merge, which only those of one drag do
		MaterialCommand(Operation operation, std::string kind = {})
			:
			m_operation(std::move(operation)),
			m_kind(std::move(kind))
		{

		}

		// before the operation changes the material
		void Touch(const EditorContext& context, const std::string& name)
		{
			if (std::ranges::contains(m_materials, name, &MaterialState::name))
				return;

			MaterialState& state = m_materials.emplace_back();
			state.name = name;

			if (IsOfScene(context.scene, name))
				state.before = MaterialAccess::Save(context.scene, name);
		}

		// one which the operation made
		void Created(const std::string& name)
		{
			m_materials.push_back({ name, {}, {} });
		}

		// before the operation changes the materials of the entity
		void TouchUser(const EditorContext& context, Entity entity)
		{
			const std::uint64_t id = context.scene.GetRegistry().Get<IdComponent>(entity).id;

			if (!std::ranges::contains(m_users, id, &UserState::id))
				m_users.push_back({ id, context.scene.GetRegistry().Get<MaterialComponent>(entity).materials, {} });
		}

		virtual bool Do(EditorContext& context) override
		{
			if (!m_operation)
			{
				Restore(context, false);

				return true;
			}

			const Operation operation = std::exchange(m_operation, {});
			bool isDone = false;

			isDone = Try(context, [&]() { isDone = operation(context, *this); }) && isDone;

			bool isChanged = false;

			for (MaterialState& state : m_materials)
			{
				if (IsOfScene(context.scene, state.name))
					Try(context, [&]() { state.after = MaterialAccess::Save(context.scene, state.name); });

				isChanged = isChanged || state.after != state.before;
			}

			for (UserState& user : m_users)
			{
				const Entity entity = context.find(user.id);
				user.after = entity.IsNull() ? user.before : context.scene.GetRegistry().Get<MaterialComponent>(entity).materials;
				isChanged = isChanged || user.after != user.before;
			}

			if (isDone && isChanged)
				return true;

			if (isChanged)
				Restore(context, true);

			return false;
		}

		virtual void Undo(EditorContext& context) override
		{
			Restore(context, true);
		}

		virtual size_t GetSize() const override
		{
			size_t size = sizeof(*this);

			for (const MaterialState& state : m_materials)
				size += sizeof(state) + (state.before ? state.before->size() : 0) + (state.after ? state.after->size() : 0);

			for (const UserState& user : m_users)
				size += sizeof(user) + (user.before.size() + user.after.size()) * sizeof(std::string);

			return size;
		}

		virtual bool Merge(EditorCommand& next) override
		{
			MaterialCommand* other = dynamic_cast<MaterialCommand*>(&next);

			if (other == nullptr || m_kind.empty() || other->m_kind != m_kind)
				return false;

			for (MaterialState& added : other->m_materials)
			{
				const auto found = std::ranges::find(m_materials, added.name, &MaterialState::name);

				if (found != m_materials.end())
					found->after = std::move(added.after);
				else
					m_materials.push_back(std::move(added));
			}

			return true;
		}

	private:
		// first what has to be there, then who uses it, then what has to go
		void Restore(EditorContext& context, bool isBefore)
		{
			Scene& scene = context.scene;

			for (const MaterialState& state : m_materials)
			{
				const std::optional<std::vector<std::byte>>& data = isBefore ? state.before : state.after;

				if (data && (!IsOfScene(scene, state.name) || MaterialAccess::Save(scene, state.name) != *data))
					Try(context, [&]()
						{
							for (std::string& issue : MaterialAccess::Load(scene, state.name, *data, context.load))
								context.issues.push_back(std::move(issue));
						});
			}

			for (const UserState& user : m_users)
				if (const Entity entity = context.find(user.id); !entity.IsNull())
					Try(context, [&]() { SetMaterials(context, entity, isBefore ? user.before : user.after); });

			for (const MaterialState& state : m_materials)
				if (!(isBefore ? state.before : state.after) && IsOfScene(scene, state.name))
					Try(context, [&]()
						{
							for (std::string& issue : MaterialAccess::Remove(scene, state.name, context.load))
								context.issues.push_back(std::move(issue));
						});
		}

	public:
		// false if the entity keeps what it had
		static bool SetMaterials(EditorContext& context, Entity entity, const std::vector<std::string>& materials)
		{
			MaterialComponent& component = context.scene.GetRegistry().Get<MaterialComponent>(entity);

			if (component.materials == materials)
				return true;

			// without Graphics there are no meshes which would have to be made again
			if (context.load.graphics == nullptr)
			{
				component.materials = materials;

				return true;
			}

			DynamicValue value;
			value.kind = ValueKind::Array;
			value.elementKind = ValueKind::String;

			for (const std::string& material : materials)
				value.elements.push_back(DynamicValue::Make(material));

			const std::vector<std::string> issues = ComponentAccess::Set(context.scene, entity, "MaterialList", "materials", std::move(value), context.load);
			context.issues.insert(context.issues.end(), issues.begin(), issues.end());

			return issues.empty();
		}

	private:
		Operation m_operation; // empty once it ran
		std::string m_kind;
		std::vector<MaterialState> m_materials;
		std::vector<UserState> m_users;
	};

	bool Execute(EditorDocument& document, MaterialCommand::Operation operation, std::string kind = {}, std::uint64_t mergeKey = 0)
	{
		return document.Execute(std::make_unique<MaterialCommand>(std::move(operation), std::move(kind)), mergeKey);
	}

	// materials of skinned meshes only fit such ones, and the others only fit the rest
	bool IsSkinned(const Scene& scene, const std::string& name)
	{
		const std::optional<MaterialData> data = scene.FindMaterialData(name);

		return data ? data->isSkinned : name.ends_with("#skinned");
	}

	// gives the material to those meshes of the entities which it fits. False if an entity refused it or none fits
	bool Give(EditorContext& context, MaterialCommand& command, const std::vector<std::uint64_t>& ids, std::optional<size_t> mesh,
		const std::string& material)
	{
		bool isDone = true;
		bool hasMisfit = false;
		bool hasFit = false;

		const bool isSkinned = IsSkinned(context.scene, material);

		for (const std::uint64_t id : ids)
		{
			const Entity entity = context.find(id);

			if (entity.IsNull() || !context.scene.GetRegistry().Has<MaterialComponent>(entity))
				continue;

			std::vector<std::string> materials = context.scene.GetRegistry().Get<MaterialComponent>(entity).materials;

			for (size_t i = 0; i < materials.size(); i++)
			{
				if (mesh && i != *mesh)
					continue;

				if (IsSkinned(context.scene, materials[i]) != isSkinned)
					hasMisfit = true;
				else
				{
					materials[i] = material;
					hasFit = true;
				}
			}

			command.TouchUser(context, entity);
			isDone = MaterialCommand::SetMaterials(context, entity, materials) && isDone;
		}

		if (hasMisfit && !hasFit)
		{
			context.issues.push_back(std::format("{} is {} skinned meshes, it doesn't fit there", material, isSkinned ? "only for" : "not for"));

			return false;
		}

		return isDone;
	}

	// makes a new material, its name goes to 'result'
	std::string Make(EditorDocument& document, const std::function<std::string(EditorContext& context, MaterialCommand& command)>& make)
	{
		std::string result;

		const bool isDone = Execute(document, [&](EditorContext& context, MaterialCommand& command)
			{
				result = make(context, command);
				command.Created(result);

				return true;
			});

		return isDone ? result : std::string();
	}
}

std::string EditorMaterials::Add(EditorDocument& document)
{
	return Make(document, [](EditorContext& context, MaterialCommand&) { return MaterialAccess::Add(context.scene, "Material", context.load); });
}

std::string EditorMaterials::Duplicate(EditorDocument& document, const std::string& name)
{
	return Make(document, [&](EditorContext& context, MaterialCommand&)
		{
			std::string base = name.substr(name.find_last_of('@') + 1);
			base = base.substr(0, base.find('#'));

			return MaterialAccess::Duplicate(context.scene, name, base.empty() || base.front() == '$' ? "Material" : base + " copy", context.load);
		});
}

std::string EditorMaterials::MakeOfScene(EditorDocument& document, const std::string& name)
{
	return Make(document, [&](EditorContext& context, MaterialCommand& command)
		{
			for (const Entity entity : MaterialAccess::GetUsers(context.scene, name))
				command.TouchUser(context, entity);

			return MaterialAccess::MakeSceneMaterial(context.scene, name, context.load);
		});
}

bool EditorMaterials::Rename(EditorDocument& document, const std::string& name, const std::string& newName)
{
	// renamed rather than made again, since meshes made by hand could not take a new one
	class RenameCommand : public EditorCommand
	{
	public:
		RenameCommand(std::string from, std::string to)
			:
			m_from(std::move(from)),
			m_to(std::move(to))
		{

		}

		virtual bool Do(EditorContext& context) override
		{
			return m_from != m_to && Try(context, [&]() { MaterialAccess::Rename(context.scene, m_from, m_to); });
		}

		virtual void Undo(EditorContext& context) override
		{
			Try(context, [&]() { MaterialAccess::Rename(context.scene, m_to, m_from); });
		}

		virtual size_t GetSize() const override
		{
			return sizeof(*this) + m_from.size() + m_to.size();
		}

	private:
		std::string m_from;
		std::string m_to;
	};

	return document.Execute(std::make_unique<RenameCommand>(name, newName));
}

bool EditorMaterials::Remove(EditorDocument& document, const std::string& name, const std::string& replacement)
{
	return Execute(document, [&](EditorContext& context, MaterialCommand& command)
		{
			command.Touch(context, name);

			for (const Entity entity : MaterialAccess::GetUsers(context.scene, name))
				command.TouchUser(context, entity);

			const std::vector<std::string> issues = MaterialAccess::Remove(context.scene, name, context.load, replacement);
			context.issues.insert(context.issues.end(), issues.begin(), issues.end());

			return issues.empty();
		});
}

bool EditorMaterials::Set(EditorDocument& document, const std::string& name, const std::string& path, const DynamicValue& value, std::uint64_t mergeKey)
{
	return Execute(document, [&](EditorContext& context, MaterialCommand& command)
		{
			command.Touch(context, name);

			const std::vector<std::string> issues = MaterialAccess::Set(context.scene, name, path, value, context.load);
			context.issues.insert(context.issues.end(), issues.begin(), issues.end());

			return issues.empty();
		}, name + '\n' + path, mergeKey);
}

bool EditorMaterials::Assign(EditorDocument& document, const std::vector<std::uint64_t>& ids, std::optional<size_t> mesh, const std::string& material)
{
	return Execute(document, [&](EditorContext& context, MaterialCommand& command) { return Give(context, command, ids, mesh, material); });
}

bool EditorMaterials::ApplyTexture(EditorDocument& document, const std::vector<std::uint64_t>& ids, std::optional<size_t> mesh, const std::string& path)
{
	return Execute(document, [&](EditorContext& context, MaterialCommand& command)
		{
			Scene& scene = context.scene;

			// the materials which the meshes have now
			std::vector<std::string> current;
			std::vector<Entity> targets;

			for (const std::uint64_t id : ids)
				if (const Entity entity = context.find(id); !entity.IsNull() && scene.GetRegistry().Has<MaterialComponent>(entity))
				{
					const std::vector<std::string>& materials = scene.GetRegistry().Get<MaterialComponent>(entity).materials;

					if (mesh && *mesh >= materials.size())
						continue;

					targets.push_back(entity);

					if (mesh)
						current.push_back(materials[*mesh]);
					else
						current.insert(current.end(), materials.begin(), materials.end());
				}

			if (targets.empty())
				return false;

			const auto set = [&](const std::string& name, const char* field, DynamicValue value)
				{
					const std::vector<std::string> issues = MaterialAccess::Set(scene, name, field, std::move(value), context.load);
					context.issues.insert(context.issues.end(), issues.begin(), issues.end());

					return issues.empty();
				};

			// its own: one of the scene which all of these meshes have and no other entity
			const bool isOwn = targets.size() == 1 && std::ranges::all_of(current, [&](const std::string& name) { return name == current.front(); })
				&& IsOfScene(scene, current.front()) && MaterialAccess::GetUsers(scene, current.front()).size() == 1
				&& (!mesh || std::ranges::count(scene.GetRegistry().Get<MaterialComponent>(targets.front()).materials, current.front()) == 1);

			if (isOwn)
			{
				command.Touch(context, current.front());

				return set(current.front(), "color.albedoMap", DynamicValue::Make(path));
			}

			const std::u8string stemText = std::filesystem::path(std::u8string(path.begin(), path.end())).stem().u8string();
			const std::string stem(stemText.begin(), stemText.end());

			const auto makeAndGive = [&](const std::string& name)
				{
					command.Created(name);

					// white, so that the picture is seen as it is
					return set(name, "color.albedo", DynamicValue::Make(DirectX::XMFLOAT3{ 1.0f, 1.0f, 1.0f }))
						&& set(name, "color.albedoMap", DynamicValue::Make(path))
						&& Give(context, command, ids, mesh, name);
				};

			const auto isSkinned = [&](const std::string& name) { return IsSkinned(scene, name); };

			// a plain material can't be one of skinned meshes, so theirs is a copy of what one of them has
			const auto skinned = std::ranges::find_if(current, isSkinned);
			const std::optional<std::string> copied = skinned != current.end() ? std::optional(*skinned) : std::nullopt;

			if (!std::ranges::all_of(current, isSkinned) && !makeAndGive(MaterialAccess::Add(scene, stem, context.load)))
				return false;

			return !copied || makeAndGive(MaterialAccess::Duplicate(scene, *copied, stem, context.load));
		});
}

std::vector<std::uint64_t> EditorMaterials::GetDressed(const EditorDocument& document, Entity entity)
{
	const Registry& registry = document.GetScene().GetRegistry();

	std::vector<std::uint64_t> ids;
	std::vector<Entity> open = { entity };

	for (size_t i = 0; i < open.size(); i++)
	{
		if (!document.IsListed(open[i]))
			continue;

		const std::vector<Entity>& children = registry.Get<HierarchyComponent>(open[i]).children;
		open.insert(open.end(), children.begin(), children.end());

		if (registry.Has<MaterialComponent>(open[i]))
			ids.push_back(registry.Get<IdComponent>(open[i]).id);
	}

	return ids;
}

std::vector<std::uint64_t> EditorMaterials::GetUserIds(const EditorDocument& document, const std::string& name)
{
	std::vector<std::uint64_t> ids;

	for (const Entity entity : MaterialAccess::GetUsers(document.GetScene(), name))
		if (document.IsListed(entity))
			ids.push_back(document.GetScene().GetRegistry().Get<IdComponent>(entity).id);

	std::ranges::sort(ids);

	return ids;
}

std::vector<std::string> EditorMaterials::GetChoices(const Scene& scene, const std::string& current)
{
	const std::vector<MaterialAccess::Info> materials = MaterialAccess::GetMaterials(scene);
	const auto found = std::ranges::find(materials, current, &MaterialAccess::Info::name);
	const bool isSkinned = found != materials.end() && found->isSkinned;

	std::vector<std::string> names;

	for (const MaterialAccess::Info& info : materials)
		if (info.isSkinned == isSkinned)
			names.push_back(info.name);

	return names;
}

std::string EditorMaterials::GetLabel(const std::string& name)
{
	const size_t at = name.find('@');

	if (at == std::string::npos)
		return name;

	std::string material = name.substr(at + 1);
	material = material.substr(0, material.find('#'));

	if (material.empty())
		material = "(unnamed)";

	const std::u8string model = std::filesystem::path(std::u8string(name.begin(), name.begin() + static_cast<std::ptrdiff_t>(at))).stem().u8string();

	return std::format("{} / {}", std::string(model.begin(), model.end()), material);
}

std::string EditorMaterials::GetFieldLabel(std::string_view path, std::string_view fieldName)
{
	static constexpr std::pair<std::string_view, std::string_view> labels[] =
	{
		{ "general", "General" }, { "general.workflow", "Kind" }, { "general.isTransparent", "Transparent" }, { "general.opacity", "Opacity" },
		{ "general.twoSided", "Both sides" }, { "general.isUnlit", "Unlit" },
		{ "color", "Color" }, { "color.albedo", "Color" }, { "color.albedoMap", "Color map" }, { "color.ignoreMapAlpha", "Ignore alpha of map" },
		{ "color.isMapMirrored", "Mirrored map" },
		{ "metalness", "Metalness" }, { "metalness.metalness", "Metalness" }, { "metalness.roughness", "Roughness" },
		{ "metalness.reflectivity", "Reflectivity" }, { "metalness.metalnessMap", "Metalness map" },
		{ "metalness.isOneTexture", "One map for both" }, { "metalness.roughnessMap", "Roughness map" },
		{ "specular", "Specular" }, { "specular.specularColor", "Specular color" }, { "specular.specular", "Strength" },
		{ "specular.glossiness", "Glossiness" }, { "specular.specularMap", "Specular map" }, { "specular.glossinessMap", "Glossiness map" },
		{ "normal", "Normals" }, { "normal.map", "Normal map" },
		{ "ambient", "Ambient" }, { "ambient.color", "Ambient color" }, { "ambient.map", "Occlusion map" },
		{ "shader", "Surface shader" }, { "shader.name", "Shader" }, { "shader.parameters", "Values" }, { "shader.textures", "Textures" }
	};

	for (const auto& [known, label] : labels)
		if (known == path)
			return std::string(label);

	// values and textures of a surface shader are named by the game
	return std::string(fieldName);
}

bool EditorMaterials::IsTextureField(std::string_view path)
{
	return path.ends_with("Map") || path == "normal.map" || path == "ambient.map" || path.starts_with("shader.textures.");
}

AssetSettings EditorMaterials::GetMapSettings(std::string_view path)
{
	if (path == "color.albedoMap")
		return {};

	return { { "usage", "data" } };
}
