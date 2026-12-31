#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"

// what the player wants, held over any number of fixed steps
struct CharacterInput
{
	DirectX::XMFLOAT2 move = { 0.0f, 0.0f }; // direction in the world (x, z), length up to 1
	bool jump = false;
	bool run = false;
};

// walking character: a kinematic capsule which is moved by shape casts, so the physics world never pushes it.
// Update it before every physics step
class PlayerCharacter
{
public:
	static constexpr float height = 1.8f;
	static constexpr float radius = 0.35f;
	static constexpr float walkSpeed = 4.0f;
	static constexpr float runSpeed = 7.0f;
	static constexpr float stepHeight = 0.35f;
	static constexpr float maxSlope = 50.0f; // degrees
	static constexpr float jumpHeight = 1.0f;
	static constexpr float mass = 80.0f; // weight on what it stands on
	static constexpr float pushForce = 250.0f;

public:
	// position is the middle of the capsule
	PlayerCharacter(PhysicsWorld& world, const DirectX::XMFLOAT3& position);

public:
	void Update(float deltaTime, const CharacterInput& input);

	// moves at once and forgets all movement
	void Teleport(const DirectX::XMFLOAT3& position);

	// an inactive character, such as one in a vehicle, is away from the world and isn't updated
	void SetActive(bool active, const DirectX::XMFLOAT3& position);
	bool IsActive() const;

	// whether the capsule would overlap nothing there
	bool CanStandAt(const DirectX::XMFLOAT3& position) const;

public:
	DirectX::XMFLOAT3 GetPosition() const;

	// between the last two steps, for drawing
	DirectX::XMFLOAT3 GetInterpolatedPosition(float alpha) const;

	float GetFeetHeight() const;
	float GetFacingYaw() const;
	float GetSpeed() const; // of the last step, in all directions
	bool IsOnGround() const;
	float GetSlopeAngle() const; // degrees, of the ground
	const PhysicsBody& GetBody() const;

private:
	struct Ground
	{
		bool isWalkable = false; // false: too steep
		float positionY = 0.0f; // of the capsule when it rests there
		DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
		PhysicsBody* body = nullptr;
	};

	struct SlideResult
	{
		PhysicsBody* obstacle = nullptr; // what blocked the way, null when nothing did
	};

	enum class SlideMode
	{
		Ground, // follows walkable slopes, everything else is a wall
		Air, // horizontal part of a jump or fall, steep slopes are walls
		Fall // vertical part, slides down what is too steep
	};

private:
	PhysicsQueryFilter GetFilter() const;
	std::optional<PhysicsRaycastHit> Cast(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& direction, float distance) const;
	std::optional<Ground> FindGround(const DirectX::XMFLOAT3& position, float distance) const;
	Ground EvaluateGround(const DirectX::XMFLOAT3& position, const PhysicsRaycastHit& hit) const;

	void FollowPlatform(float deltaTime);
	void ResolveOverlaps();
	SlideResult Slide(DirectX::XMFLOAT3 displacement, SlideMode mode, float deltaTime);
	bool TryStep(const DirectX::XMFLOAT3& start, const DirectX::XMFLOAT3& displacement);
	void Push(PhysicsBody& body, const DirectX::XMFLOAT3& direction, const DirectX::XMFLOAT3& velocity, float deltaTime) const;
	void MoveOnGround(float deltaTime);
	void MoveInAir(float deltaTime);
	void Land(const Ground& ground);

private:
	PhysicsWorld& m_world;
	std::unique_ptr<PhysicsBody> m_body;

	// shape which is cast, smaller than the capsule so that it keeps a gap to everything
	std::shared_ptr<const PhysicsShape> m_castShape;
	std::shared_ptr<const PhysicsShape> m_shape;

	DirectX::XMFLOAT3 m_position;
	DirectX::XMFLOAT3 m_previousPosition;
	DirectX::XMFLOAT2 m_velocity = { 0.0f, 0.0f }; // horizontal
	float m_verticalVelocity = 0.0f;
	DirectX::XMFLOAT2 m_carriedVelocity = { 0.0f, 0.0f }; // of the platform which was left
	float m_speed = 0.0f;
	float m_facingYaw = 0.0f;

	bool m_isActive = true;
	bool m_isOnGround = false;
	DirectX::XMFLOAT3 m_groundNormal = { 0.0f, 1.0f, 0.0f };

	// kinematic ground which is ridden. The pointer is only compared, the body may be gone
	const PhysicsBody* m_pPlatform = nullptr;
	PhysicsPose m_platformPose;
	DirectX::XMFLOAT3 m_platformVelocity = { 0.0f, 0.0f, 0.0f };
};
