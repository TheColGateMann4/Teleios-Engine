#pragma once
#include "ParticleCurve.h"

#include <DirectXMath.h>

#include <cstdint>
#include <string>
#include <vector>

// plain data describing particle effects. Distances are in metres, times in seconds, angles in radians

struct ParticleRange
{
	float min = 0.0f;
	float max = 0.0f;
};

// each particle gets one color between the two
struct ParticleColorRange
{
	DirectX::XMFLOAT4 min = { 1.0f, 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 max = { 1.0f, 1.0f, 1.0f, 1.0f };
};

struct ParticleBurst
{
	float time = 0.0f;				// from the start of the emitter, or of each loop
	std::uint32_t count = 0;
	float repeatInterval = 0.0f;	// repeats until the end of the duration, 0 fires once
};

enum class ParticleShapeType
{
	Point,		// random direction
	Sphere,		// directions away from the center
	Hemisphere,	// the half with positive y
	Cone,		// base disc of 'radius' in the xz plane, opens towards +y by 'angle'
	Box,		// volume moves towards +y, surface along the face normal
	Circle,		// in the xz plane, moves away from the center
	Edge		// along x, moves towards +y
};

enum class ParticleShapeSource
{
	Volume,
	Surface		// no difference for points and edges
};

struct ParticleShape
{
	ParticleShapeType type = ParticleShapeType::Point;
	ParticleShapeSource source = ParticleShapeSource::Volume;
	float radius = 1.0f;									// sphere, hemisphere, cone, circle
	float angle = 0.4f;										// cone, between axis and side
	float length = 0.0f;									// cone height, 0 is only the base. Length of the edge
	DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };	// box
};

enum class ParticleSimulationSpace
{
	World,	// particles stay where they are when the emitter moves
	Local	// particles move with the emitter
};

struct ParticleForces
{
	float gravityFactor = 0.0f;
	float drag = 0.0f;									// speed lost each second, towards the wind
	DirectX::XMFLOAT3 acceleration = { 0.0f, 0.0f, 0.0f };	// in simulation space
	DirectX::XMFLOAT3 wind = { 0.0f, 0.0f, 0.0f };		// speed of the air in world space, acts only through drag
	float noiseStrength = 0.0f;							// acceleration
	float noiseFrequency = 1.0f;						// per metre
	float noiseSpeed = 1.0f;
};

enum class ParticleFlipbookMode
{
	FramesPerSecond,
	OverLife			// all frames once during the life
};

struct ParticleFlipbook
{
	std::uint32_t columns = 1;
	std::uint32_t rows = 1;
	ParticleFlipbookMode mode = ParticleFlipbookMode::OverLife;
	float framesPerSecond = 30.0f;
	bool randomStartFrame = false;
};

// texture path of the smoke flipbook of 4x4 frames made by the engine. An empty path is a soft round spot
inline constexpr const char* particleSmokeTexture = "builtin:smoke";

enum class ParticleRenderMode
{
	Billboard,
	StretchedBillboard,
	Trail,
	Mesh
};

enum class ParticleBlendMode
{
	Alpha,
	Additive
};

struct ParticleRenderSettings
{
	ParticleRenderMode mode = ParticleRenderMode::Billboard;
	ParticleBlendMode blend = ParticleBlendMode::Alpha;
	bool lit = false;
	float intensity = 1.0f;						// times the color, over 1 for glow
	float softnessDistance = 0.0f;
	std::string texturePath;
	std::string meshPath;						// Mesh

	float stretchPerSpeed = 0.1f;				// StretchedBillboard, length added for each metre per second

	std::uint32_t trailSegments = 16;			// Trail, points kept behind each particle, at most 64
	float trailDuration = 0.5f;					// age of the oldest point
	ParticleCurve trailWidth;					// from head to tail, times the size
};

// particles stay on the side where dot(normal, position) >= offset
struct ParticlePlane
{
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	float offset = 0.0f;
};

struct ParticleCollision
{
	std::vector<ParticlePlane> planes;	// in world space, none turns collision off
	float bounce = 0.5f;				// part of the speed towards the plane which comes back
	float friction = 0.0f;				// part of the speed along the plane lost at each contact
	float lifetimeLoss = 0.0f;			// part of the lifetime lost at each hit
	float radiusScale = 1.0f;			// of half of the size
	bool kill = false;
};

struct ParticleEmitterDescription
{
	std::uint32_t maxParticles = 1000;

	// emission
	float rate = 10.0f;					// per second
	std::vector<ParticleBurst> bursts;
	float duration = 5.0f;				// of one loop
	bool looping = true;
	float startDelay = 0.0f;
	ParticleShape shape;

	// start values
	ParticleRange lifetime = { 1.0f, 1.0f };
	ParticleRange speed = { 1.0f, 1.0f };
	ParticleRange size = { 0.1f, 0.1f };
	ParticleRange rotation;
	ParticleRange angularSpeed;
	ParticleColorRange color;
	float inheritVelocity = 0.0f;		// part of the emitter velocity, only in world space
	ParticleSimulationSpace space = ParticleSimulationSpace::World;

	ParticleForces forces;

	// curves over life, without keys they are 1
	ParticleCurve sizeOverLife;
	ParticleCurve speedOverLife;		// scales the movement, not the velocity
	ParticleCurve alphaOverLife;
	ParticleGradient colorOverLife;

	ParticleFlipbook flipbook;
	ParticleRenderSettings render;
	ParticleCollision collision;

	// distance to the camera where the count starts to shrink and where it reaches 0. An end of 0 turns it off
	float lodStartDistance = 0.0f;
	float lodEndDistance = 0.0f;

	std::uint32_t seed = 1;
};

struct ParticleEffectDescription
{
	struct Emitter
	{
		ParticleEmitterDescription description;
		DirectX::XMFLOAT3 offset = { 0.0f, 0.0f, 0.0f };
	};

	std::vector<Emitter> emitters;
};

// part of the particles emitted at this distance, 0 to 1
float GetParticleLodFactor(const ParticleEmitterDescription& description, float distance);
