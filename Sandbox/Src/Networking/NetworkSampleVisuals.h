#pragma once
#include "NetworkSampleProtocol.h"
#include "Ecs/Entity.h"

class Scene;

// component of every entity which the session creates. The session keeps its data here
struct NetworkSampleObject
{
	NetworkSampleObjectKind kind = NetworkSampleObjectKind::Prop;

	// mesh to build. Lamps and speakers have a small shape for their mesh, but no physics body
	PrimitiveDescription shape;

	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
	NetworkSampleSound sound = NetworkSampleSound::Beep; // of speakers
	MachineId creator; // for players the machine which controls it, none for the static world and the lift
	std::string name; // of players

	bool isStatic = false; // part of the world which every machine builds for itself, lives as long as the session object
	bool isReplica = false; // owned by another machine

	// runtime data of the session
	float age = 0.0f;
	float cooldown = 0.0f;
	DirectX::XMFLOAT3 lastPosition = {};
};

// implemented by an application which shows and plays the session. All calls come from the thread of the session,
// inside of its constructor, Start, Update or FixedUpdate. Start and Stop of the session called from here run after the update
//
// visuals only add to entities (MeshComponent, MaterialComponent, PointLightComponent, audio), the session destroys
// entities together with all of that and never reports it: check Scene::IsAlive before using a kept Entity
class NetworkSampleVisuals
{
public:
	virtual ~NetworkSampleVisuals() = default;

public:
	// after transform, body and NetworkSampleObject are there, also for replicas. Don't add a body or change the transform
	// lamps: add a light only while scene.GetPointLightCount() is below SceneLimits, peers can bring more than one machine allows
	virtual void OnEntityCreated(Scene& scene, Entity entity, const NetworkSampleObject& object) {}

	// shots, hits, markers, emotes and one shot sounds, the own ones too
	virtual void OnEffect(NetworkSampleEffectKind kind, const DirectX::XMFLOAT3& position, NetworkSampleSound sound, MachineId sender) {}

	// the own ones too
	virtual void OnChat(MachineId sender, const std::string& name, const std::string& text) {}

	// someone marked the replicated entity
	virtual void OnHighlight(Entity entity) {}
};
