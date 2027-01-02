#include "SceneEndpoints.h"

#include "Scene/Scene.h"
#include "Scene/Components/PhysicsComponent.h"

#include <algorithm>

namespace
{
	bool Has(const EndpointComponent& component, EndpointKind kind)
	{
		return std::ranges::any_of(component.endpoints, [kind](const EntityEndpoint& endpoint) { return endpoint.kind == kind; });
	}

	bool WantsContacts(const EndpointComponent& component)
	{
		return std::ranges::any_of(component.endpoints, [](const EntityEndpoint& endpoint)
			{
				return endpoint.isEnabled && !endpoint.name.empty()
					&& (endpoint.kind == EndpointKind::ContactBegin || endpoint.kind == EndpointKind::ContactEnd);
			});
	}
}

SceneEndpoints::SceneEndpoints(EventHub& events, Scene& scene)
	:
	m_events(events),
	m_scene(scene),
	m_source(events.AddSource([this](std::vector<EndpointDeclaration>& declarations) { Declare(declarations); }))
{

}

void SceneEndpoints::ConnectPhysics(PhysicsWorld& world)
{
	world.SetEventObserver(this);

	Registry& registry = m_scene.GetRegistry();

	registry.ForEach<EndpointComponent, PhysicsComponent>([](Entity, const EndpointComponent& component, PhysicsComponent& physics)
		{
			if (physics.description.reportsContacts || physics.description.isTrigger || !WantsContacts(component))
				return;

			physics.body->SetReportsContacts(true);
			physics.description.reportsContacts = true;
		});

	// physics tells nobody about a touch of which both bodies are gone
	std::erase_if(m_touches, [&registry](const auto& entry)
		{
			return !registry.IsValid(entry.second[0].entity) && !registry.IsValid(entry.second[1].entity);
		});
}

void SceneEndpoints::Emit(Entity entity, EndpointKind kind, Entity other)
{
	std::vector<EndpointEvent> events;
	Collect({ entity }, other, kind, events);
	Send(events);
}

void SceneEndpoints::OnTrigger(const PhysicsTriggerEvent& event)
{
	const Side trigger = MakeSide(event.trigger, event.triggerUserData);
	const Side other = MakeSide(event.other, event.otherUserData);
	const Touch touch = TakeTouch(trigger, other, EndpointKind::TriggerExit, event.hasEntered);

	std::vector<EndpointEvent> events;
	Collect(touch[0], other.entity, event.hasEntered ? EndpointKind::TriggerEnter : EndpointKind::TriggerExit, events);
	Send(events);
}

void SceneEndpoints::OnContact(const PhysicsContactEvent& event)
{
	const Side first = MakeSide(event.bodyA, event.userDataA);
	const Side second = MakeSide(event.bodyB, event.userDataB);
	const Touch touch = TakeTouch(first, second, EndpointKind::ContactEnd, event.hasBegun);
	const EndpointKind kind = event.hasBegun ? EndpointKind::ContactBegin : EndpointKind::ContactEnd;

	std::vector<EndpointEvent> events;
	Collect(touch[0], second.entity, kind, events);
	Collect(touch[1], first.entity, kind, events);
	Send(events);
}

SceneEndpoints::Side SceneEndpoints::MakeSide(const PhysicsBody* body, void* userData) const
{
	const Entity entity = Entity::FromUserData(userData);
	const Registry& registry = m_scene.GetRegistry();

	// a destroyed entity is only named, it has its memory if it had endpoints
	if (body == nullptr)
		return { entity };

	// a game may keep something else in the user data of its own bodies
	const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity);

	if (physics != nullptr && physics->body.get() != body)
		return {};

	return { registry.IsValid(entity) ? entity : Entity() };
}

SceneEndpoints::Touch SceneEndpoints::TakeTouch(const Side& first, const Side& second, EndpointKind endKind, bool isBeginning)
{
	Touch touch = { first, second };
	const std::pair key{ first.entity.GetHandle(), second.entity.GetHandle() };

	if (!isBeginning)
	{
		if (const auto found = m_touches.find(key); found != m_touches.end())
		{
			touch = std::move(found->second);
			m_touches.erase(found);
		}

		return touch;
	}

	bool needsMemory = false;

	for (Side& side : touch)
		if (const EndpointComponent* component = m_scene.GetRegistry().TryGet<EndpointComponent>(side.entity); component != nullptr && Has(*component, endKind))
		{
			side.memory = *component;
			needsMemory = true;
		}

	if (needsMemory)
		m_touches.insert_or_assign(key, touch);

	return touch;
}

void SceneEndpoints::Collect(const Side& side, Entity other, EndpointKind kind, std::vector<EndpointEvent>& result) const
{
	const Registry& registry = m_scene.GetRegistry();

	// what the entity has now counts, the memory only stands in for a removed entity
	const EndpointComponent* component = registry.IsValid(side.entity) ? registry.TryGet<EndpointComponent>(side.entity)
		: (side.memory ? &*side.memory : nullptr);

	if (component == nullptr)
		return;

	for (const EntityEndpoint& endpoint : component->endpoints)
	{
		if (endpoint.kind != kind || !endpoint.isEnabled || endpoint.name.empty())
			continue;

		EndpointEvent& event = result.emplace_back();
		event.name = endpoint.name;
		event.kind = kind;
		event.entity = side.entity;
		event.other = other;

		for (const EndpointParameter& parameter : component->values)
			event.Set(parameter.name, parameter.value);
	}
}

void SceneEndpoints::Send(const std::vector<EndpointEvent>& events)
{
	for (const EndpointEvent& event : events)
		m_events.Emit(event);
}

void SceneEndpoints::Declare(std::vector<EndpointDeclaration>& declarations) const
{
	const Scene& scene = m_scene;

	scene.GetRegistry().ForEach<EndpointComponent>([&](Entity entity, const EndpointComponent& component)
		{
			if (!scene.IsAlive(entity))
				return;

			// disabled ones are offered too, a game may enable them
			for (const EntityEndpoint& endpoint : component.endpoints)
				if (!endpoint.name.empty())
					declarations.push_back({ endpoint.name, endpoint.kind, scene.GetDisplayName(entity) });
		});
}
