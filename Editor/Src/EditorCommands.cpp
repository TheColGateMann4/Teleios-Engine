#include "EditorCommands.h"

#include "Scene/ComponentAccess.h"
#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/NameComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <algorithm>
#include <unordered_set>
#include <format>

namespace
{
	constexpr const char* transformName = "Transform";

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

	void Append(std::vector<std::string>& issues, std::vector<std::string> added)
	{
		for (std::string& issue : added)
			issues.push_back(std::move(issue));
	}

	Entity GetParent(const Scene& scene, Entity entity)
	{
		return scene.GetRegistry().Get<HierarchyComponent>(entity).parent;
	}

	// from the values which the entities have now, also before the scene was updated
	DirectX::XMMATRIX GetWorld(const Scene& scene, Entity entity)
	{
		DirectX::XMMATRIX world = DirectX::XMMatrixIdentity();

		for (; !entity.IsNull(); entity = GetParent(scene, entity))
			world = DirectX::XMMatrixMultiply(world, scene.GetRegistry().Get<TransformComponent>(entity).CalculateLocalTransform());

		return world;
	}

	std::vector<Entity> Find(EditorContext& context, std::span<const std::uint64_t> ids)
	{
		std::vector<Entity> entities;

		for (const std::uint64_t id : ids)
			if (const Entity entity = context.find(id); !entity.IsNull())
				entities.push_back(entity);

		return entities;
	}

	void Destroy(EditorContext& context, std::span<const std::uint64_t> ids)
	{
		for (const Entity entity : Find(context, ids))
			context.scene.DestroyEntity(entity);
	}
}

EditorComponentCommand::EditorComponentCommand(std::vector<std::uint64_t> ids, std::string component, Change change)
	:
	m_ids(std::move(ids)),
	m_component(std::move(component)),
	m_change(std::move(change))
{

}

bool EditorComponentCommand::Do(EditorContext& context)
{
	// the transform of a body is saved as the pose of the body, which has to be where the entity is
	context.scene.MoveBodiesToEntities();

	const auto load = [&](Entity entity, const std::vector<std::byte>& data)
		{
			Try(context, [&]() { Append(context.issues, ComponentAccess::Load(context.scene, entity, m_component, data, context.load)); });
		};

	if (!m_change)
	{
		for (const Target& target : m_targets)
			if (const Entity entity = context.find(target.id); !entity.IsNull())
				load(entity, target.after);

		context.scene.MoveBodiesToEntities();

		return true;
	}

	std::vector<std::pair<Entity, Target>> changed;

	for (const std::uint64_t id : m_ids)
	{
		const Entity entity = context.find(id);

		if (entity.IsNull())
			continue;

		Try(context, [&]()
			{
				Target target;
				target.id = id;
				target.before = ComponentAccess::Save(context.scene, entity, m_component);
				changed.emplace_back(entity, std::move(target));

				m_change(context, entity);
			});
	}

	context.scene.MoveBodiesToEntities();

	for (auto& [entity, target] : changed)
		Try(context, [&]()
			{
				target.after = ComponentAccess::Save(context.scene, entity, m_component);

				if (target.after != target.before)
					m_targets.push_back(std::move(target));
			});

	m_change = nullptr;

	return !m_targets.empty();
}

void EditorComponentCommand::Undo(EditorContext& context)
{
	context.scene.MoveBodiesToEntities();

	for (const Target& target : m_targets)
		if (const Entity entity = context.find(target.id); !entity.IsNull())
			Try(context, [&]() { Append(context.issues, ComponentAccess::Load(context.scene, entity, m_component, target.before, context.load)); });

	context.scene.MoveBodiesToEntities();
}

size_t EditorComponentCommand::GetSize() const
{
	size_t size = sizeof(*this);

	for (const Target& target : m_targets)
		size += sizeof(target) + target.before.size() + target.after.size();

	return size;
}

bool EditorComponentCommand::Merge(EditorCommand& next)
{
	EditorComponentCommand* other = dynamic_cast<EditorComponentCommand*>(&next);

	if (other == nullptr || other->m_component != m_component)
		return false;

	// entities which the first part didn't change join it
	for (Target& added : other->m_targets)
	{
		const auto found = std::ranges::find(m_targets, added.id, &Target::id);

		if (found != m_targets.end())
			found->after = std::move(added.after);
		else
			m_targets.push_back(std::move(added));
	}

	return true;
}

EditorComponentCommand::Change EditorChanges::SetField(std::string component, std::string path, DynamicValue value)
{
	return [component = std::move(component), path = std::move(path), value = std::move(value)](EditorContext& context, Entity entity)
		{
			Append(context.issues, ComponentAccess::Set(context.scene, entity, component, path, value, context.load));
		};
}

EditorComponentCommand::Change EditorChanges::SetChannels(std::string component, std::string path, std::vector<float> values, unsigned int mask)
{
	return [component = std::move(component), path = std::move(path), values = std::move(values), mask](EditorContext& context, Entity entity)
		{
			std::optional<DynamicValue> value = ComponentAccess::Get(context.scene, entity, component, path);

			if (!value || value->floats.size() != values.size())
				return;

			for (size_t i = 0; i < values.size(); i++)
				if ((mask & (1u << i)) != 0)
					value->floats[i] = values[i];

			Append(context.issues, ComponentAccess::Set(context.scene, entity, component, path, std::move(*value), context.load));
		};
}

EditorComponentCommand::Change EditorChanges::SetAsset(std::string component, std::string idPath, std::string pathPath, std::uint64_t id,
	std::string assetPath)
{
	return [component = std::move(component), idPath = std::move(idPath), pathPath = std::move(pathPath), id, assetPath = std::move(assetPath)]
		(EditorContext& context, Entity entity)
		{
			if (!idPath.empty())
				Append(context.issues, ComponentAccess::Set(context.scene, entity, component, idPath, DynamicValue::Make(id), context.load));

			if (!pathPath.empty())
				Append(context.issues, ComponentAccess::Set(context.scene, entity, component, pathPath, DynamicValue::Make(assetPath), context.load));
		};
}

EditorComponentCommand::Change EditorChanges::SetCount(std::string component, std::string path, size_t count)
{
	return [component = std::move(component), path = std::move(path), count](EditorContext& context, Entity entity)
		{
			Append(context.issues, ComponentAccess::SetCount(context.scene, entity, component, path, count, context.load));
		};
}

EditorComponentCommand::Change EditorChanges::RemoveElement(std::string component, std::string path, size_t index)
{
	return [component = std::move(component), path = std::move(path), index](EditorContext& context, Entity entity)
		{
			DynamicObject object = ComponentAccess::GetObject(context.scene, entity, component);
			DynamicValue* array = object.FindPath(path);

			if (array == nullptr || array->kind != ValueKind::Array || index >= array->elements.size())
				return;

			array->elements.erase(array->elements.begin() + static_cast<std::ptrdiff_t>(index));

			Append(context.issues, ComponentAccess::SetObject(context.scene, entity, component, object, context.load));
		};
}

EditorRenameCommand::EditorRenameCommand(std::uint64_t id, std::string name)
	:
	m_id(id),
	m_name(std::move(name))
{

}

bool EditorRenameCommand::Do(EditorContext& context)
{
	const Entity entity = context.find(m_id);

	if (entity.IsNull() || m_name.empty())
		return false;

	const NameComponent& current = context.scene.GetRegistry().Get<NameComponent>(entity);

	if (!m_index && (current.name == m_name || context.scene.GetDisplayName(entity) == m_name))
		return false;

	m_oldName = current.name;
	m_oldIndex = current.index;

	context.scene.SetName(entity, m_name, m_index);
	m_index = context.scene.GetRegistry().Get<NameComponent>(entity).index;

	return true;
}

void EditorRenameCommand::Undo(EditorContext& context)
{
	if (const Entity entity = context.find(m_id); !entity.IsNull())
		context.scene.SetName(entity, m_oldName, m_oldIndex);
}

size_t EditorRenameCommand::GetSize() const
{
	return sizeof(*this) + m_name.size() + m_oldName.size();
}

bool EditorRenameCommand::ChangesTree() const
{
	return true;
}

std::string GetReparentProblem(const Scene& scene, std::span<const Entity> entities, Entity parent)
{
	for (const Entity entity : entities)
	{
		if (!parent.IsNull() && scene.GetRegistry().Has<PhysicsComponent>(entity))
			return std::format("{} has a physics body, which only entities without a parent can have", scene.GetDisplayName(entity));

		for (Entity ancestor = parent; !ancestor.IsNull(); ancestor = GetParent(scene, ancestor))
			if (ancestor == entity)
				return std::format("{} can't be moved into itself", scene.GetDisplayName(entity));
	}

	return {};
}

EditorReparentCommand::EditorReparentCommand(std::vector<std::uint64_t> ids, std::optional<std::uint64_t> parent)
	:
	m_ids(std::move(ids)),
	m_parent(parent)
{

}

bool EditorReparentCommand::Do(EditorContext& context)
{
	Scene& scene = context.scene;
	const Entity parent = m_parent ? context.find(*m_parent) : Entity();

	if (m_parent && parent.IsNull())
		return false;

	const std::vector<Entity> entities = Find(context, m_ids);

	if (const std::string problem = GetReparentProblem(scene, entities, parent); !problem.empty())
	{
		context.issues.push_back(problem);
		return false;
	}

	m_moves.clear();

	const std::unordered_set<Entity> listed(entities.begin(), entities.end());

	for (const Entity entity : entities)
	{
		// one below another one of the list goes with that one
		Entity ancestor = GetParent(scene, entity);

		while (!ancestor.IsNull() && !listed.contains(ancestor))
			ancestor = GetParent(scene, ancestor);

		const Entity oldParent = GetParent(scene, entity);

		if (!ancestor.IsNull() || oldParent == parent)
			continue;

		Move move;
		move.id = GetEntityId(scene, entity);
		move.transform = ComponentAccess::Save(scene, entity, transformName);

		if (!oldParent.IsNull())
		{
			move.oldParent = GetEntityId(scene, oldParent);

			const std::vector<Entity>& siblings = scene.GetRegistry().Get<HierarchyComponent>(oldParent).children;

			for (auto sibling = std::next(std::ranges::find(siblings, entity)); sibling != siblings.end(); ++sibling)
				if (scene.IsAlive(*sibling))
					move.following.push_back(GetEntityId(scene, *sibling));
		}

		const DirectX::XMMATRIX world = GetWorld(scene, entity);

		scene.SetParent(entity, parent);

		const DirectX::XMMATRIX local = DirectX::XMMatrixMultiply(world, DirectX::XMMatrixInverse(nullptr, GetWorld(scene, parent)));

		DirectX::XMVECTOR scale, rotation, position;

		// a parent without volume can't be inverted, the local values stay then
		if (DirectX::XMMatrixDecompose(&scale, &rotation, &position, local))
		{
			TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);

			DirectX::XMFLOAT3 value;
			DirectX::XMStoreFloat3(&value, position);
			transform.SetPosition(value);
			transform.SetQuaternionRotation(rotation);
			DirectX::XMStoreFloat3(&value, scale);
			transform.SetScale(value);
		}

		m_moves.push_back(std::move(move));
	}

	return !m_moves.empty();
}

void EditorReparentCommand::Undo(EditorContext& context)
{
	// in reverse, so that the places among the siblings come out as they were
	for (auto move = m_moves.rbegin(); move != m_moves.rend(); ++move)
	{
		const Entity entity = context.find(move->id);

		if (entity.IsNull())
			continue;

		const Entity parent = move->oldParent ? context.find(*move->oldParent) : Entity();

		context.scene.SetParent(entity, parent);

		// the same parent again moves to the end
		for (const std::uint64_t id : move->following)
			if (const Entity sibling = context.find(id); !sibling.IsNull() && GetParent(context.scene, sibling) == parent)
				context.scene.SetParent(sibling, parent);

		Try(context, [&]() { Append(context.issues, ComponentAccess::Load(context.scene, entity, transformName, move->transform, context.load)); });
	}
}

size_t EditorReparentCommand::GetSize() const
{
	size_t size = sizeof(*this) + m_ids.size() * sizeof(std::uint64_t);

	for (const Move& move : m_moves)
		size += sizeof(move) + move.following.size() * sizeof(std::uint64_t) + move.transform.size();

	return size;
}

bool EditorReparentCommand::ChangesTree() const
{
	return true;
}

EditorAddComponentCommand::EditorAddComponentCommand(std::vector<std::uint64_t> ids, std::string component)
	:
	m_ids(std::move(ids)),
	m_component(std::move(component))
{

}

bool EditorAddComponentCommand::Do(EditorContext& context)
{
	m_added.clear();

	for (const std::uint64_t id : m_ids)
	{
		const Entity entity = context.find(id);

		if (entity.IsNull())
			continue;

		const std::vector<std::string> addable = ComponentAccess::GetAddable(context.scene, entity);

		if (std::ranges::find(addable, m_component) == addable.end())
			continue;

		if (Try(context, [&]() { ComponentAccess::Add(context.scene, entity, m_component, context.load); }))
			m_added.push_back(id);
	}

	return !m_added.empty();
}

void EditorAddComponentCommand::Undo(EditorContext& context)
{
	for (const std::uint64_t id : m_added)
		if (const Entity entity = context.find(id); !entity.IsNull())
			Try(context, [&]() { ComponentAccess::Remove(context.scene, entity, m_component, context.load); });
}

size_t EditorAddComponentCommand::GetSize() const
{
	return sizeof(*this) + (m_ids.size() + m_added.size()) * sizeof(std::uint64_t) + m_component.size();
}

EditorRemoveComponentCommand::EditorRemoveComponentCommand(std::vector<std::uint64_t> ids, std::string component)
	:
	m_ids(std::move(ids)),
	m_component(std::move(component))
{

}

bool EditorRemoveComponentCommand::Do(EditorContext& context)
{
	m_removed.clear();

	// of all which can be brought back, as they are now
	const auto save = [&](Entity entity)
		{
			std::vector<std::pair<std::string, std::vector<std::byte>>> saved;

			for (const ComponentAccess::Component& component : ComponentAccess::GetComponents(context.scene, entity))
				if (component.isEditable)
					saved.emplace_back(component.name, ComponentAccess::Save(context.scene, entity, component.name));

			return saved;
		};

	for (const std::uint64_t id : m_ids)
	{
		const Entity entity = context.find(id);

		if (entity.IsNull())
			continue;

		const std::vector<ComponentAccess::Component> components = ComponentAccess::GetComponents(context.scene, entity);
		const auto found = std::ranges::find(components, m_component, &ComponentAccess::Component::name);

		// without being editable there would be nothing to bring it back from
		if (found == components.end() || !found->isRemovable || !found->isEditable)
			continue;

		Removed removed;
		removed.id = id;

		if (Try(context, [&]()
			{
				const auto before = save(entity);

				ComponentAccess::Remove(context.scene, entity, m_component, context.load);

				const auto after = save(entity);

				// removing one can take others along or change them: the removed one is loaded first
				for (const auto& [name, data] : before)
					if (name == m_component)
						removed.components.emplace_back(name, data);

				for (const auto& [name, data] : before)
					if (name != m_component && std::ranges::find(after, std::pair(name, data)) == after.end())
						removed.components.emplace_back(name, data);
			}))
			m_removed.push_back(std::move(removed));
	}

	return !m_removed.empty();
}

void EditorRemoveComponentCommand::Undo(EditorContext& context)
{
	for (const Removed& removed : m_removed)
		if (const Entity entity = context.find(removed.id); !entity.IsNull())
			for (const auto& [name, data] : removed.components)
				Try(context, [&]() { Append(context.issues, ComponentAccess::Load(context.scene, entity, name, data, context.load)); });
}

size_t EditorRemoveComponentCommand::GetSize() const
{
	size_t size = sizeof(*this) + m_ids.size() * sizeof(std::uint64_t) + m_component.size();

	for (const Removed& removed : m_removed)
		for (const auto& [name, data] : removed.components)
			size += name.size() + data.size();

	return size;
}

EditorDeleteCommand::EditorDeleteCommand(std::vector<std::uint64_t> ids)
	:
	m_ids(std::move(ids))
{

}

bool EditorDeleteCommand::Do(EditorContext& context)
{
	// redo finds the entities as undo left them, and keeps the fragment
	if (!m_fragment)
	{
		const std::vector<Entity> entities = Find(context, m_ids);
		context.scene.MoveBodiesToEntities();

		if (entities.empty() || !Try(context, [&]() { m_fragment = SceneFragment::Capture(context.scene, entities, context.load.assets); }))
			return false;
	}

	Destroy(context, m_ids);

	return true;
}

void EditorDeleteCommand::Undo(EditorContext& context)
{
	Try(context, [&]() { Append(context.issues, m_fragment->Restore(context.scene, context.load).issues); });
}

size_t EditorDeleteCommand::GetSize() const
{
	return sizeof(*this) + m_ids.size() * sizeof(std::uint64_t) + (m_fragment ? m_fragment->GetSize() : 0);
}

bool EditorDeleteCommand::ChangesTree() const
{
	return true;
}

EditorCreateCommand::EditorCreateCommand(Create create)
	:
	m_create(std::move(create))
{

}

bool EditorCreateCommand::Do(EditorContext& context)
{
	if (m_create)
	{
		std::vector<Entity> roots;

		if (!Try(context, [&]() { roots = m_create(context); }))
			return false;

		for (const Entity entity : roots)
			m_ids.push_back(GetEntityId(context.scene, entity));

		m_create = nullptr;

		return !m_ids.empty();
	}

	Try(context, [&]() { Append(context.issues, m_fragment->Restore(context.scene, context.load).issues); });

	return true;
}

void EditorCreateCommand::Undo(EditorContext& context)
{
	const std::vector<Entity> entities = Find(context, m_ids);

	// as they are now, which is how redo has to bring them back
	Try(context, [&]() { m_fragment = SceneFragment::Capture(context.scene, entities, context.load.assets); });

	if (m_fragment)
		Append(context.issues, m_fragment->GetIssues());

	Destroy(context, m_ids);
}

size_t EditorCreateCommand::GetSize() const
{
	return sizeof(*this) + m_ids.size() * sizeof(std::uint64_t) + (m_fragment ? m_fragment->GetSize() : 0);
}

bool EditorCreateCommand::ChangesTree() const
{
	return true;
}

const std::vector<std::uint64_t>& EditorCreateCommand::GetIds() const
{
	return m_ids;
}
