#pragma once
#include "Animation/RagdollDescription.h"
#include "Ecs/Entity.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

class PhysicsWorld;
class Registry;
class Scene;

// characters which fall: bodies and joints made from a RagdollDescription drive the pose of an animator.
// Works the same without Graphics. A running ragdoll is not saved with the scene
namespace Ragdolls
{
	struct StartOptions
	{
		unsigned int layer = 0; // of the bodies

		// only this joint and those below it fall, the rest goes on with its animation. Empty for the whole character
		std::string joint;

		DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f }; // added to the one of the animation, in metres per second
		float maxSpeed = 15.0f; // of a body at the start
		float maxDepenetrationVelocity = 2.0f; // of bodies which start inside of something
	};

	struct GetUpOptions
	{
		std::string clip; // played from its start and looped
		float duration = 0.6f; // of the blend from the ragdoll to the clip, in seconds
		unsigned int groundLayers = 0xFFFFFFFF; // mask of the layers on which the entity can stand
	};

	struct Hit
	{
		Entity entity;
		std::uint32_t bone = 0; // of RagdollComponent::bones
		DirectX::XMFLOAT3 point = { 0.0f, 0.0f, 0.0f };
		float distance = 0.0f;
	};

	// the automatic description of the model of an animator entity, shared by all entities of the model and size
	std::shared_ptr<const RagdollDescription> CreateDescription(Scene& scene, Entity entity,
		const RagdollGenerationOptions& options = {});

	// makes an animator entity able to fall, which records its poses from now on, so that a fall goes on with their
	// velocity. Without a description the automatic one is used. Throws for one which does not fit the skeleton
	void Add(Scene& scene, Entity entity, std::shared_ptr<const RagdollDescription> description = {});

	// from the current pose and velocities. The entity keeps its transform while it falls. A kinematic or other body of the
	// character has to be removed or on a layer which does not collide with the ragdoll's
	void Start(Scene& scene, Entity entity, PhysicsWorld& physics, const StartOptions& options = {});

	// pushes the falling body which is nearest to the point, in world space
	void AddImpulse(Scene& scene, Entity entity, const DirectX::XMFLOAT3& point, const DirectX::XMFLOAT3& impulse);

	// removes the bodies, moves the entity to where the hips lie and blends to the clip. A part which fell is only
	// blended back
	void GetUp(Scene& scene, Entity entity, PhysicsWorld& physics, const GetUpOptions& options);

	// removes the bodies at once, the pose is the one of the animation again
	void Stop(Scene& scene, Entity entity);

	bool IsFalling(const Scene& scene, Entity entity);
	bool IsGettingUp(const Scene& scene, Entity entity);

	// all bodies are asleep
	bool IsAtRest(const Scene& scene, Entity entity);

	// nearest character which can fall, whether it does or not, hit by a ray. direction has length 1
	std::optional<Hit> Raycast(Scene& scene, const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance);

	// called by Scene, in this order over a frame
	void StorePreviousPoses(Registry& registry); // before each fixed step
	void ApplyPoses(Registry& registry, float alpha); // after the steps
	void Advance(Registry& registry, float deltaTime); // before the animators
	void Record(Registry& registry, float deltaTime); // after them
}
