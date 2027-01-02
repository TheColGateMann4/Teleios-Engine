#include "SceneFragment.h"

#include "Macros/ErrorMacros.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/PhysicsBodyEditing.h"
#include "Scene/PhysicsJoints.h"
#include "Scene/PhysicsSleep.h"
#include "Scene/Scene.h"
#include "Scene/SceneContent.h"

#include "Components/AnimatorComponent.h"
#include "Components/CameraComponent.h"
#include "Components/DataComponents.h"
#include "Components/DestroyedComponent.h"
#include "Components/HierarchyComponent.h"
#include "Components/IdComponent.h"
#include "Components/JointAttachmentComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/PhysicsJointsComponent.h"
#include "Components/SkinComponent.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace
{
	// a handle which a component of an entity outside of the fragment has to one inside of it
	struct Reference
	{
		enum class Kind
		{
			Described, // of a component which is its description
			Data, // of one which is kept in DataComponents
			Skin,
			JointAttachment,
			PhysicsJoint // to the body of the target, which is its body B
		};

		std::uint64_t owner = 0;
		std::uint64_t target = 0;
		Kind kind = Kind::Described;
		std::string type; // name of the component, of a described or data one
		std::vector<std::uint32_t> path; // indices of fields and of elements of arrays, down to the handle, or of the joint
		PhysicsJointState joint = {}; // of a physics joint at the capture, its name is in 'type'
	};

	bool CanHoldEntities(const ValueDescription& value)
	{
		if (value.kind == ValueKind::Array)
			return CanHoldEntities(value.array->element);

		if (value.kind == ValueKind::Struct)
			return std::ranges::any_of(value.type->GetFields(), [](const FieldDescription& field) { return CanHoldEntities(field.value); });

		return value.kind == ValueKind::Entity;
	}

	// calls function(Entity, path) for every handle inside of the value
	template<class Function>
	void ForEachEntity(const ValueDescription& description, void* value, std::vector<std::uint32_t>& path, const Function& function)
	{
		if (description.kind == ValueKind::Entity)
			function(*static_cast<const Entity*>(value), path);
		else if (description.kind == ValueKind::Struct)
		{
			const std::vector<FieldDescription>& fields = description.type->GetFields();

			for (std::uint32_t i = 0; i < fields.size(); i++)
			{
				path.push_back(i);
				ForEachEntity(fields[i].value, static_cast<std::byte*>(value) + fields[i].offset, path, function);
				path.pop_back();
			}
		}
		else if (description.kind == ValueKind::Array && CanHoldEntities(description.array->element))
		{
			const size_t count = description.array->getCount(value);

			for (std::uint32_t i = 0; i < count; i++)
			{
				path.push_back(i);
				ForEachEntity(description.array->element, description.array->getElement(value, i), path, function);
				path.pop_back();
			}
		}
	}

	// the same for a component which is kept as data
	template<class Function>
	void ForEachEntity(const DynamicValue& value, std::vector<std::uint32_t>& path, const Function& function)
	{
		if (value.kind == ValueKind::Entity)
		{
			function(value.entity, path);
			return;
		}

		const size_t count = value.kind == ValueKind::Struct ? value.object.fields.size() : value.kind == ValueKind::Array ? value.elements.size() : 0;

		for (std::uint32_t i = 0; i < count; i++)
		{
			path.push_back(i);
			ForEachEntity(value.kind == ValueKind::Struct ? value.object.fields[i].value : value.elements[i], path, function);
			path.pop_back();
		}
	}

	// nullptr if the object has no handle there anymore
	Entity* FindEntity(DynamicObject& object, std::span<const std::uint32_t> path)
	{
		if (path.empty() || path.front() >= object.fields.size())
			return nullptr;

		DynamicValue* value = &object.fields[path.front()].value;

		for (const std::uint32_t index : path.subspan(1))
		{
			if (value->kind == ValueKind::Struct && index < value->object.fields.size())
				value = &value->object.fields[index].value;
			else if (value->kind == ValueKind::Array && index < value->elements.size())
				value = &value->elements[index];
			else
				return nullptr;
		}

		return value->kind == ValueKind::Entity ? &value->entity : nullptr;
	}

	// nullptr if the component has no handle there anymore
	Entity* FindEntity(ValueDescription description, void* value, std::span<const std::uint32_t> path)
	{
		for (const std::uint32_t index : path)
		{
			if (description.kind == ValueKind::Struct)
			{
				const FieldDescription& field = description.type->GetFields().at(index);
				value = static_cast<std::byte*>(value) + field.offset;
				description = field.value;
			}
			else
			{
				if (index >= description.array->getCount(value))
					return nullptr;

				value = description.array->getElement(value, index);
				description = description.array->element;
			}
		}

		return static_cast<Entity*>(value);
	}

	ValueDescription AsValue(const TypeDescription& type)
	{
		ValueDescription value;
		value.kind = ValueKind::Struct;
		value.type = &type;

		return value;
	}

	// of all components of the other entities which can be reached: described ones, those kept as data, skins, joint
	// attachments and physics joints
	std::vector<Reference> FindReferences(const Scene& scene, const std::unordered_map<Entity, std::uint64_t>& captured)
	{
		const Registry& registry = scene.GetRegistry();

		std::vector<const ComponentType*> types;

		for (const ComponentType& type : ComponentTypes::GetAll())
			if (type.get && CanHoldEntities(AsValue(*type.description)))
				types.push_back(&type);

		std::vector<Reference> references;
		std::vector<std::uint32_t> path;

		registry.ForEach<IdComponent>([&](Entity entity, const IdComponent& id)
			{
				if (captured.contains(entity) || !scene.IsAlive(entity))
					return;

				const auto add = [&](Entity target, Reference::Kind kind, const std::string& type, const std::vector<std::uint32_t>& where)
					{
						if (const auto found = captured.find(target); found != captured.end())
							references.push_back({ id.id, found->second, kind, type, where });
					};

				if (const SkinComponent* skin = registry.TryGet<SkinComponent>(entity))
					add(skin->animator, Reference::Kind::Skin, {}, {});

				if (const JointAttachmentComponent* attachment = registry.TryGet<JointAttachmentComponent>(entity))
					add(attachment->animator, Reference::Kind::JointAttachment, {}, {});

				if (const PhysicsJointsComponent* joints = registry.TryGet<PhysicsJointsComponent>(entity))
					for (std::uint32_t i = 0; i < joints->joints.size(); i++)
					{
						const PhysicsJointsComponent::Entry& entry = joints->joints[i];

						if (const auto found = captured.find(entry.bodyB); found != captured.end())
							references.push_back({ id.id, found->second, Reference::Kind::PhysicsJoint, entry.name, { i },
								entry.joint != nullptr ? entry.joint->GetState() : entry.state });
					}

				if (const DataComponents* data = registry.TryGet<DataComponents>(entity))
					for (const DataComponent& component : data->components)
						for (std::uint32_t i = 0; i < component.object.fields.size(); i++)
						{
							path.assign(1, i);
							ForEachEntity(component.object.fields[i].value, path, [&](Entity target, const std::vector<std::uint32_t>& where)
								{ add(target, Reference::Kind::Data, component.typeName, where); });
							path.clear();
						}

				for (const ComponentType* type : types)
					if (const void* component = type->get(registry, entity))
						// only read here
						ForEachEntity(AsValue(*type->description), const_cast<void*>(component), path,
							[&](Entity target, const std::vector<std::uint32_t>& where) { add(target, Reference::Kind::Described, type->name, where); });
			});

		return references;
	}

	// only where there is nothing: what was set since stays
	void RestoreReference(Scene& scene, Entity owner, const Reference& reference, Entity target)
	{
		Registry& registry = scene.GetRegistry();

		const auto set = [&](Entity* handle)
			{
				if (handle == nullptr || scene.IsAlive(*handle))
					return false;

				*handle = target;
				return true;
			};

		if (reference.kind == Reference::Kind::Skin)
		{
			if (SkinComponent* skin = registry.TryGet<SkinComponent>(owner); skin != nullptr && set(&skin->animator))
				skin->appliedPoseRevision = 0;
		}
		else if (reference.kind == Reference::Kind::JointAttachment)
		{
			if (JointAttachmentComponent* attachment = registry.TryGet<JointAttachmentComponent>(owner); attachment != nullptr && set(&attachment->animator))
				attachment->appliedPoseRevision = 0;
		}
		else if (reference.kind == Reference::Kind::Data)
		{
			if (DataComponents* data = registry.TryGet<DataComponents>(owner))
				if (DynamicObject* object = data->Find(reference.type))
					set(FindEntity(*object, reference.path));
		}
		else if (const ComponentType* type = ComponentTypes::Find(reference.type); type != nullptr)
		{
			// the scene isn't const here
			if (void* component = const_cast<void*>(type->get(registry, owner)))
				set(FindEntity(AsValue(*type->description), component, reference.path));
		}
	}

	// the joint was detached when the body of the target was destroyed. The entry keeps the state it had at the capture,
	// and Reconnect makes the joint once all targets are set
	void RestoreJoint(Scene& scene, Entity owner, const Reference& reference, Entity target)
	{
		PhysicsJointsComponent* component = scene.GetRegistry().TryGet<PhysicsJointsComponent>(owner);

		if (component == nullptr)
			return;

		// of a destroyed entity, not one which was set since
		const auto isWaiting = [&](const PhysicsJointsComponent::Entry& entry)
			{
				return entry.name == reference.type && !entry.bodyB.IsNull() && !scene.IsAlive(entry.bodyB);
			};

		// at its index, unless others were removed since
		const size_t index = reference.path.front();
		auto found = index < component->joints.size() && isWaiting(component->joints[index])
			? component->joints.begin() + index : std::ranges::find_if(component->joints, isWaiting);

		if (found == component->joints.end())
			return;

		found->bodyB = target;
		found->state = reference.joint;
		found->joint.reset();
		found->moveOrigin.reset();
	}

	// ids and poses of the sleeping dynamic bodies outside. Destroying captured bodies or making their joints again can wake them
	std::vector<std::pair<std::uint64_t, PhysicsPose>> FindSleepers(const Scene& scene, const std::unordered_map<Entity, std::uint64_t>& captured)
	{
		std::vector<std::pair<std::uint64_t, PhysicsPose>> sleepers;

		scene.GetRegistry().ForEach<IdComponent, PhysicsComponent>([&](Entity entity, const IdComponent& id, const PhysicsComponent& physics)
			{
				if (!captured.contains(entity) && scene.IsAlive(entity) && physics.body->GetMotionType() == PhysicsMotionType::Dynamic && physics.body->IsSleeping())
					sleepers.emplace_back(id.id, physics.body->GetPose());
			});

		return sleepers;
	}

	std::unordered_map<std::uint64_t, Entity> GetLivingIds(const Scene& scene)
	{
		std::unordered_map<std::uint64_t, Entity> ids;

		scene.GetRegistry().ForEach<IdComponent>([&](Entity entity, const IdComponent& id)
			{
				if (scene.IsAlive(entity))
					ids.emplace(id.id, entity);
			});

		return ids;
	}
}

struct SceneFragment::Data
{
	std::vector<std::byte> bytes;
	std::unique_ptr<SceneContent> content; // reads bytes

	std::vector<std::uint64_t> ids; // sorted, which is the order of the content
	std::vector<FragmentPlacement::Root> roots; // sorted by parent and place
	std::vector<Reference> references;
	std::vector<std::pair<std::uint64_t, PhysicsPose>> sleepers; // see FindSleepers
	std::optional<std::uint64_t> activeCamera;
	// kept so that the model isn't read again
	std::vector<std::shared_ptr<const AnimationSet>> animations;
	std::vector<std::string> issues;
};

std::uint64_t GetEntityId(const Scene& scene, Entity entity)
{
	THROW_INTERNAL_ERROR_IF("Tried to get the id of a destroyed entity", !scene.IsAlive(entity));

	return scene.GetRegistry().Get<IdComponent>(entity).id;
}

Entity FindEntityById(const Scene& scene, std::uint64_t id)
{
	Entity result;

	scene.GetRegistry().ForEach<IdComponent>([&](Entity entity, const IdComponent& component)
		{
			if (component.id == id && scene.IsAlive(entity))
				result = entity;
		});

	return result;
}

SceneFragment::SceneFragment(std::unique_ptr<Data> data)
	:
	m_data(std::move(data))
{

}

SceneFragment::~SceneFragment() = default;
SceneFragment::SceneFragment(SceneFragment&&) noexcept = default;
SceneFragment& SceneFragment::operator=(SceneFragment&&) noexcept = default;

SceneFragment SceneFragment::Capture(const Scene& scene, std::span<const Entity> entities, const AssetLibrary* library)
{
	const Registry& registry = scene.GetRegistry();
	std::unique_ptr<Data> data = std::make_unique<Data>();

	std::unordered_set<Entity> listed;

	for (const Entity entity : entities)
	{
		THROW_INTERNAL_ERROR_IF("A fragment can only be made from living entities", !scene.IsAlive(entity));
		listed.insert(entity);
	}

	// the listed ones which have none of the others above them, and everything below those
	std::vector<Entity> open;

	for (const Entity entity : listed)
	{
		const Entity parent = registry.Get<HierarchyComponent>(entity).parent;
		Entity ancestor = parent;

		while (!ancestor.IsNull() && !listed.contains(ancestor))
			ancestor = registry.Get<HierarchyComponent>(ancestor).parent;

		if (!ancestor.IsNull())
			continue;

		FragmentPlacement::Root root;
		root.id = registry.Get<IdComponent>(entity).id;

		if (!parent.IsNull())
		{
			root.parent = registry.Get<IdComponent>(parent).id;

			for (const Entity sibling : registry.Get<HierarchyComponent>(parent).children)
			{
				if (sibling == entity)
					break;

				if (scene.IsAlive(sibling))
					root.place++;
			}
		}

		data->roots.push_back(root);
		open.push_back(entity);
	}

	std::ranges::sort(data->roots, [](const FragmentPlacement::Root& first, const FragmentPlacement::Root& second)
		{
			return std::tie(first.parent, first.place, first.id) < std::tie(second.parent, second.place, second.id);
		});

	std::vector<Entity> captured;
	std::unordered_map<Entity, std::uint64_t> ids;

	while (!open.empty())
	{
		const Entity entity = open.back();
		open.pop_back();

		if (!scene.IsAlive(entity))
			continue;

		const std::uint64_t id = registry.Get<IdComponent>(entity).id;

		captured.push_back(entity);
		ids.emplace(entity, id);
		data->ids.push_back(id);

		if (entity == scene.GetActiveCamera())
			data->activeCamera = id;

		if (const AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(entity))
			data->animations.push_back(animator->GetAnimations());

		const std::vector<Entity>& children = registry.Get<HierarchyComponent>(entity).children;
		open.insert(open.end(), children.begin(), children.end());
	}

	std::ranges::sort(data->ids);

	FragmentContent objects;
	objects.entities = captured;

	SceneSaveResult saved = SceneFile::Write(scene, Entity(), library, &objects);

	data->bytes = std::move(saved.data);
	data->issues = std::move(saved.issues);
	data->content = std::make_unique<SceneContent>(data->bytes);
	data->content->SetObjects(std::move(objects.tables), std::move(objects.shapes));
	data->references = FindReferences(scene, ids);
	data->sleepers = FindSleepers(scene, ids);

	return SceneFragment(std::move(data));
}

SceneLoadResult SceneFragment::Restore(Scene& scene, const SceneLoadContext& context) const
{
	return Add(scene, context, true);
}

SceneLoadResult SceneFragment::Duplicate(Scene& scene, const SceneLoadContext& context) const
{
	return Add(scene, context, false);
}

const std::vector<std::string>& SceneFragment::GetIssues() const
{
	return m_data->issues;
}

size_t SceneFragment::GetSize() const
{
	return m_data->bytes.size();
}

SceneLoadResult SceneFragment::Add(Scene& scene, const SceneLoadContext& context, bool keepsIds) const
{
	const Data& data = *m_data;
	Registry& registry = scene.GetRegistry();
	const std::unordered_map<std::uint64_t, Entity> living = GetLivingIds(scene);

	if (keepsIds)
	{
		for (const std::uint64_t id : data.ids)
		{
			THROW_OBJECT_STATE_ERROR_IF("An entity of the fragment can't be restored, its id is in use", living.contains(id));
		}

		// bodies of destroyed entities which are not removed yet would push the restored ones in a physics step
		std::vector<Entity> destroyed;

		registry.ForEach<DestroyedComponent, IdComponent>([&](Entity entity, const IdComponent& id)
			{
				if (std::ranges::binary_search(data.ids, id.id))
					destroyed.push_back(entity);
			});

		for (const Entity entity : destroyed)
			registry.Remove<PhysicsComponent>(entity);
	}

	// nothing of a fragment may get lost, also not what no type is registered for
	SceneLoadContext load = context;
	load.keepsUnknownComponents = true;

	const FragmentPlacement placement{ keepsIds, data.roots, &living };
	SceneLoadResult result;

	try
	{
		data.content->Create(scene, load, nullptr, result, &placement);
	}
	catch (...)
	{
		for (const Entity entity : result.entities)
			scene.DestroyEntity(entity);

		throw;
	}

	if (!keepsIds)
		return result;

	// the entities of the result are in the order of the ids
	const auto getRestored = [&](std::uint64_t id)
		{
			return result.entities[static_cast<size_t>(std::ranges::lower_bound(data.ids, id) - data.ids.begin())];
		};

	// joints which are made again wake their bodies, those which slept go back to sleep after all of them
	std::vector<Entity> sleeping;

	for (const Reference& reference : data.references)
		if (reference.kind == Reference::Kind::PhysicsJoint)
		{
			const Entity target = getRestored(reference.target);

			if (const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(target); physics != nullptr && physics->body->IsSleeping())
				sleeping.push_back(target);
		}

	for (const Reference& reference : data.references)
		if (const auto owner = living.find(reference.owner); owner != living.end())
		{
			const Entity target = getRestored(reference.target);

			if (reference.kind != Reference::Kind::PhysicsJoint)
				RestoreReference(scene, owner->second, reference, target);
			else
			{
				RestoreJoint(scene, owner->second, reference, target);

				if (context.physics != nullptr)
					PhysicsJoints::Reconnect(scene, *context.physics, target);
			}
		}

	for (const Entity entity : sleeping)
		PhysicsSleep::Restore(scene, entity);

	// what stayed and was woken meanwhile, but not moved
	for (const auto& [id, pose] : data.sleepers)
		if (const auto found = living.find(id); found != living.end())
			if (const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(found->second);
				physics != nullptr && !physics->body->IsSleeping() && PhysicsBodyEditing::IsSamePose(physics->body->GetPose(), pose))
				PhysicsSleep::Restore(scene, found->second);

	if (data.activeCamera)
		if (const Entity camera = getRestored(*data.activeCamera); scene.IsAlive(camera) && registry.Has<CameraComponent>(camera))
			scene.SetActiveCamera(camera);

	return result;
}
