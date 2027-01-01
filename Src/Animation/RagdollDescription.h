#pragma once
#include "AnimationSet.h"

#include <DirectXMath.h>

#include <memory>
#include <span>
#include <string>
#include <vector>

template<class T>
class TypeBuilder;

template<class T>
class EnumBuilder;

// which joints of a skeleton get a body when it falls, and how neighbouring bodies are held together. Made from the skin
// with CreateRagdollDescription or by hand, and can be saved as a definition, see Assets/DataFile.h

enum class RagdollShape
{
	Capsule, // along the Y axis of the body
	Box,
	Sphere
};

// radians
struct RagdollLimits
{
	float lower = 0.0f;
	float upper = 0.0f;
};

// lengths are in the units of the animation set, before the scale of the entity. Positions and directions are in the
// frame of the joint, which is its position and orientation without its scale
struct RagdollBody
{
	std::string joint; // its parent body is the one of the nearest joint above it which has one

	RagdollShape shape = RagdollShape::Capsule;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f }; // of the shape
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	float radius = 0.05f; // of capsules and spheres
	float height = 0.2f; // of capsules, with both caps
	DirectX::XMFLOAT3 halfExtents = { 0.05f, 0.1f, 0.05f }; // of boxes
	float mass = 1.0f;

	// the joint to the parent body, not used by a body without one. All limits are 0 in the bind pose
	DirectX::XMFLOAT3 twistAxis = { 0.0f, 1.0f, 0.0f }; // along the bone
	DirectX::XMFLOAT3 swingAxis = { 0.0f, 0.0f, 1.0f }; // at a right angle to it
	RagdollLimits swingY = { -0.6f, 0.6f }; // around swingAxis
	RagdollLimits swingZ = { -0.6f, 0.6f }; // around the cross product of twistAxis and swingAxis
	RagdollLimits twist = { -0.3f, 0.3f };
};

struct RagdollDescription
{
	// the body of that joint, nullptr if it has none
	RagdollBody* Find(const std::string& joint);
	const RagdollBody* Find(const std::string& joint) const;

	std::vector<RagdollBody> bodies;
	float scale = 1.0f; // of the animation set the lengths are for
	float friction = 0.8f;
	float linearDamping = 0.05f;
	float angularDamping = 1.0f;
};

void Describe(EnumBuilder<RagdollShape>& type);
void Describe(TypeBuilder<RagdollLimits>& type);
void Describe(TypeBuilder<RagdollBody>& type);
void Describe(TypeBuilder<RagdollDescription>& type);

struct RagdollGenerationOptions
{
	float minPartSize = 0.08f; // parts smaller than this share of the whole belong to the body above them
	std::size_t maxBodies = 20;
	float density = 950.0f; // in kilograms per cubic metre, of the shapes
	float worldScale = 1.0f; // of the entity, for the masses
};

// bodies and limits for any skeleton. jointPoints are the vertices which each joint moves most, in its frame (see
// RagdollBody) and in the units of the set. Made for humanoids and for animals: knees and elbows bend one way.
// Throws if there are no points
RagdollDescription CreateRagdollDescription(const AnimationSet& animations,
	std::span<const std::vector<DirectX::XMFLOAT3>> jointPoints, const RagdollGenerationOptions& options = {});

// position and orientation of a joint matrix without its scale (row vectors)
DirectX::XMMATRIX GetJointFrame(DirectX::FXMMATRIX matrix);
