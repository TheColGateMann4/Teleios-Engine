#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Components/EndpointComponent.h"
#include "System/EventHub.h"

#include <map>

class Scene;

// connects the endpoints of a scene (EndpointComponent) with a hub: declares them and emits the events of physics.
// The applications have one. Events and component values reach listeners, no code of the game is in a file
class SceneEndpoints : private PhysicsEventObserver
{
public:
	// both have to outlive it
	SceneEndpoints(EventHub& events, Scene& scene);
	SceneEndpoints(const SceneEndpoints&) = delete;
	SceneEndpoints& operator=(const SceneEndpoints&) = delete;

public:
	// before each physics step, so that a replaced world is connected too. Bodies of entities with contact endpoints are
	// made to report contacts. The handlers of the game stay. It has to outlive the updates of the world
	void ConnectPhysics(PhysicsWorld& world);

	// emits the enabled endpoints of one kind of an entity, such as its Custom ones
	void Emit(Entity entity, EndpointKind kind, Entity other = {});

private:
	virtual void OnTrigger(const PhysicsTriggerEvent& event) override;
	virtual void OnContact(const PhysicsContactEvent& event) override;

	// one side of a touch. 'memory' keeps the component from when it began, since a destroyed entity has none at the end
	struct Side
	{
		Entity entity;
		std::optional<EndpointComponent> memory;
	};

	using Touch = std::array<Side, 2>;

private:
	Side MakeSide(const PhysicsBody* body, void* userData) const;
	Touch TakeTouch(const Side& first, const Side& second, EndpointKind endKind, bool isBeginning);
	// appends the events of the side, which are emitted after all were collected since listeners change the scene
	void Collect(const Side& side, Entity other, EndpointKind kind, std::vector<EndpointEvent>& result) const;
	void Send(const std::vector<EndpointEvent>& events);
	void Declare(std::vector<EndpointDeclaration>& declarations) const;

private:
	EventHub& m_events;
	Scene& m_scene;
	std::map<std::pair<std::uint32_t, std::uint32_t>, Touch> m_touches; // which need their components at the end
	EventSubscription m_source;
};
