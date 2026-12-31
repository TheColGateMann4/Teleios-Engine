#include "PlayerCharacter.h"
#include "PlaygroundLayers.h"

#include "Physics/PhysicsShape.h"

namespace
{
	using DirectX::XMFLOAT2;
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	constexpr float skin = 0.02f; // gap which is kept to everything
	constexpr float gravity = 9.81f;
	constexpr float groundAcceleration = 40.0f;
	constexpr float airAcceleration = 8.0f;
	constexpr float turnRate = 12.0f;
	constexpr unsigned int slideCount = 5;
	constexpr XMFLOAT4 noRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	constexpr XMFLOAT3 down = { 0.0f, -1.0f, 0.0f };

	// a little more than the largest slope, so that exactly that one can be walked
	const float minWalkableNormal = std::cos(DirectX::XMConvertToRadians(PlayerCharacter::maxSlope + 0.5f));

	XMFLOAT3 Add(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	XMFLOAT3 Subtract(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	XMFLOAT3 Scale(const XMFLOAT3& value, float scale)
	{
		return { value.x * scale, value.y * scale, value.z * scale };
	}

	float Dot(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	float Length(const XMFLOAT3& value)
	{
		return std::sqrt(Dot(value, value));
	}

	// horizontal direction of length 1, or zero
	XMFLOAT3 Flatten(const XMFLOAT3& value)
	{
		const float length = std::sqrt(value.x * value.x + value.z * value.z);

		if (length < 0.0001f)
			return { 0.0f, 0.0f, 0.0f };

		return { value.x / length, 0.0f, value.z / length };
	}

	// the displacement along a walkable plane: same heading and length
	XMFLOAT3 AlongGround(const XMFLOAT3& displacement, const XMFLOAT3& normal)
	{
		const float horizontal = std::sqrt(displacement.x * displacement.x + displacement.z * displacement.z);

		if (horizontal < 0.000001f)
			return { 0.0f, 0.0f, 0.0f };

		const XMFLOAT3 tangent = { displacement.x, -(normal.x * displacement.x + normal.z * displacement.z) / normal.y, displacement.z };

		return Scale(tangent, Length(displacement) / Length(tangent));
	}
}

PlayerCharacter::PlayerCharacter(PhysicsWorld& world, const DirectX::XMFLOAT3& position)
	:
	m_world(world),
	m_castShape(std::make_shared<PhysicsCapsuleShape>(radius - skin, height - 2.0f * skin)),
	m_shape(std::make_shared<PhysicsCapsuleShape>(radius, height)),
	m_position(position),
	m_previousPosition(position)
{
	PhysicsBodyDescription description;
	description.shape = m_shape;
	description.motionType = PhysicsMotionType::Kinematic;
	description.position = position;
	description.mass = mass;
	description.layer = PlaygroundLayers::character;

	m_body = m_world.CreateBody(description);
}

void PlayerCharacter::Update(float deltaTime, const CharacterInput& input)
{
	if (!m_isActive)
		return;

	m_previousPosition = m_position;

	FollowPlatform(deltaTime);
	ResolveOverlaps();

	// horizontal velocity
	{
		XMFLOAT2 move = input.move;
		const float length = std::sqrt(move.x * move.x + move.y * move.y);

		if (length > 1.0f)
			move = { move.x / length, move.y / length };

		const float speed = input.run ? runSpeed : walkSpeed;
		const float step = (m_isOnGround ? groundAcceleration : airAcceleration) * deltaTime;

		// without input a jump keeps its speed
		if (m_isOnGround || length > 0.0f)
		{
			const XMFLOAT2 target = { move.x * speed, move.y * speed };
			const XMFLOAT2 difference = { target.x - m_velocity.x, target.y - m_velocity.y };
			const float distance = std::sqrt(difference.x * difference.x + difference.y * difference.y);
			const float part = distance > step ? step / distance : 1.0f;

			m_velocity = { m_velocity.x + difference.x * part, m_velocity.y + difference.y * part };
		}

		if (length > 0.01f)
		{
			const float difference = std::remainder(std::atan2(move.x, move.y) - m_facingYaw, DirectX::XM_2PI);

			m_facingYaw = std::remainder(m_facingYaw + difference * std::min(turnRate * deltaTime, 1.0f), DirectX::XM_2PI);
		}
	}

	if (m_isOnGround && input.jump)
	{
		m_isOnGround = false;
		m_verticalVelocity = std::sqrt(2.0f * gravity * jumpHeight) + std::max(m_platformVelocity.y, 0.0f);
		m_carriedVelocity = { m_platformVelocity.x, m_platformVelocity.z };
		m_pPlatform = nullptr;
	}

	if (m_isOnGround)
		MoveOnGround(deltaTime);
	else
		MoveInAir(deltaTime);

	m_speed = Length(Subtract(m_position, m_previousPosition)) / deltaTime;
	m_body->SetKinematicTarget(m_position, noRotation);
}

void PlayerCharacter::Teleport(const DirectX::XMFLOAT3& position)
{
	m_position = position;
	m_previousPosition = position;
	m_velocity = { 0.0f, 0.0f };
	m_carriedVelocity = { 0.0f, 0.0f };
	m_verticalVelocity = 0.0f;
	m_speed = 0.0f;
	m_isOnGround = false;
	m_pPlatform = nullptr;
	m_platformVelocity = { 0.0f, 0.0f, 0.0f };

	m_body->SetPose(position, noRotation);
	m_body->SetKinematicTarget(position, noRotation);
}

void PlayerCharacter::SetActive(bool active, const DirectX::XMFLOAT3& position)
{
	m_isActive = active;

	// far below everything, so that triggers see it leave
	Teleport(active ? position : XMFLOAT3{ 0.0f, -200.0f, 0.0f });
}

bool PlayerCharacter::IsActive() const
{
	return m_isActive;
}

bool PlayerCharacter::CanStandAt(const DirectX::XMFLOAT3& position) const
{
	return m_world.OverlapShape(*m_shape, position, noRotation, GetFilter()).empty();
}

DirectX::XMFLOAT3 PlayerCharacter::GetPosition() const
{
	return m_position;
}

DirectX::XMFLOAT3 PlayerCharacter::GetInterpolatedPosition(float alpha) const
{
	return Add(m_previousPosition, Scale(Subtract(m_position, m_previousPosition), alpha));
}

float PlayerCharacter::GetFeetHeight() const
{
	return m_position.y - height * 0.5f;
}

float PlayerCharacter::GetFacingYaw() const
{
	return m_facingYaw;
}

float PlayerCharacter::GetSpeed() const
{
	return m_speed;
}

bool PlayerCharacter::IsOnGround() const
{
	return m_isOnGround;
}

float PlayerCharacter::GetSlopeAngle() const
{
	return m_isOnGround ? DirectX::XMConvertToDegrees(std::acos(std::clamp(m_groundNormal.y, -1.0f, 1.0f))) : 0.0f;
}

const PhysicsBody& PlayerCharacter::GetBody() const
{
	return *m_body;
}

PhysicsQueryFilter PlayerCharacter::GetFilter() const
{
	PhysicsQueryFilter filter;
	filter.layerMask = ~(1u << PlaygroundLayers::character);
	filter.ignoredBody = m_body.get();

	return filter;
}

std::optional<PhysicsRaycastHit> PlayerCharacter::Cast(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& direction, float distance) const
{
	return m_world.ShapeCast(*m_castShape, position, noRotation, direction, distance, GetFilter());
}

std::optional<PlayerCharacter::Ground> PlayerCharacter::FindGround(const DirectX::XMFLOAT3& position, float distance) const
{
	const std::optional<PhysicsRaycastHit> hit = Cast(position, down, distance);

	if (!hit)
		return std::nullopt;

	return EvaluateGround(position, *hit);
}

// what a downward cast from position found
PlayerCharacter::Ground PlayerCharacter::EvaluateGround(const DirectX::XMFLOAT3& position, const PhysicsRaycastHit& hit) const
{
	Ground ground;
	ground.body = hit.body;

	// started inside, the overlap is resolved in the next step
	if (hit.distance <= 0.0f)
	{
		ground.isWalkable = true;
		ground.positionY = position.y;

		return ground;
	}

	ground.normal = hit.normal;

	// on an edge the normal of the contact is tilted, what counts is the surface behind the edge
	{
		const XMFLOAT3 outward = Flatten(Subtract(hit.point, position));
		XMFLOAT3 origin = Add(hit.point, Scale(outward, 0.02f));
		origin.y += 0.1f;

		const std::optional<PhysicsRaycastHit> surface = m_world.Raycast(origin, down, 0.2f, GetFilter());

		if (surface && surface->distance > 0.0f && surface->normal.y >= minWalkableNormal)
			ground.normal = surface->normal;
	}

	ground.isWalkable = ground.normal.y >= minWalkableNormal;
	ground.positionY = position.y - hit.distance + skin / std::max(hit.normal.y, 0.6f);

	return ground;
}

void PlayerCharacter::FollowPlatform(float deltaTime)
{
	m_platformVelocity = { 0.0f, 0.0f, 0.0f };

	if (!m_isOnGround || m_pPlatform == nullptr)
		return;

	// found again from a bit above, since it may have moved into the gap
	const std::optional<PhysicsRaycastHit> hit = Cast(Add(m_position, { 0.0f, 0.1f, 0.0f }), down, 0.35f);

	if (!hit || hit->body != m_pPlatform)
		return;

	const PhysicsPose pose = hit->body->GetPose();

	const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&m_position), DirectX::XMLoadFloat3(&m_platformPose.position));
	const DirectX::XMVECTOR local = DirectX::XMVector3InverseRotate(offset, DirectX::XMLoadFloat4(&m_platformPose.rotation));

	XMFLOAT3 moved;
	DirectX::XMStoreFloat3(&moved, DirectX::XMVectorAdd(DirectX::XMVector3Rotate(local, DirectX::XMLoadFloat4(&pose.rotation)), DirectX::XMLoadFloat3(&pose.position)));

	m_platformVelocity = Scale(Subtract(moved, m_position), 1.0f / deltaTime);
	m_platformPose = pose;
	m_position = moved;
}

void PlayerCharacter::ResolveOverlaps()
{
	for (unsigned int i = 0; i < 6; i++)
	{
		const std::vector<PhysicsPenetration> penetrations = m_world.GetPenetrations(*m_shape, m_position, noRotation, GetFilter());

		if (penetrations.empty())
			return;

		// deepest first, the others are measured again after moving
		m_position = Add(m_position, Scale(penetrations.front().direction, penetrations.front().depth + 0.001f));
	}
}

PlayerCharacter::SlideResult PlayerCharacter::Slide(DirectX::XMFLOAT3 displacement, SlideMode mode, float deltaTime)
{
	SlideResult result;

	const XMFLOAT3 velocity = Scale(displacement, 1.0f / deltaTime);
	std::array<XMFLOAT3, slideCount> normals = {};
	unsigned int normalCount = 0;
	bool wasResolved = false;

	for (unsigned int i = 0; i < slideCount; i++)
	{
		const float length = Length(displacement);

		if (length < 0.00001f)
			break;

		const XMFLOAT3 direction = Scale(displacement, 1.0f / length);
		const std::optional<PhysicsRaycastHit> hit = Cast(m_position, direction, length);

		if (!hit)
		{
			m_position = Add(m_position, displacement);
			break;
		}

		if (hit->distance <= 0.0f)
		{
			if (std::exchange(wasResolved, true))
				break;

			ResolveOverlaps();
			continue;
		}

		// stops where the gap to the surface is still kept, without ever moving back
		const float approach = std::max(-Dot(direction, hit->normal), 0.001f);
		const float travel = std::max(hit->distance - skin / approach, 0.0f);

		m_position = Add(m_position, Scale(direction, travel));

		XMFLOAT3 remaining = Scale(direction, length - travel);
		XMFLOAT3 normal = hit->normal;
		const bool isWalkable = normal.y >= minWalkableNormal;

		if (mode == SlideMode::Ground && isWalkable)
		{
			displacement = AlongGround(remaining, normal);
			continue;
		}

		if (mode == SlideMode::Fall && isWalkable)
			break;

		// what is too steep or hangs over is a wall, so that walking never leads up
		if (!isWalkable && mode != SlideMode::Fall)
		{
			result.obstacle = hit->body;

			if (hit->body->GetMotionType() == PhysicsMotionType::Dynamic)
				Push(*hit->body, Flatten(Scale(normal, -1.0f)), velocity, deltaTime);

			normal = Flatten(normal);

			if (Length(normal) == 0.0f)
				break;
		}

		const float into = Dot(remaining, normal);

		if (into < 0.0f)
			remaining = Subtract(remaining, Scale(normal, into));

		// in a corner the way along one side leads into the other one
		for (unsigned int j = 0; j < normalCount; j++)
			if (Dot(remaining, normals[j]) < -0.00001f)
			{
				XMFLOAT3 crease;
				DirectX::XMStoreFloat3(&crease, DirectX::XMVector3Cross(DirectX::XMLoadFloat3(&normal), DirectX::XMLoadFloat3(&normals[j])));

				const float squared = Dot(crease, crease);
				remaining = squared < 0.0001f ? XMFLOAT3{ 0.0f, 0.0f, 0.0f } : Scale(crease, Dot(remaining, crease) / squared);
			}

		normals[normalCount++] = normal;
		displacement = remaining;
	}

	return result;
}

// up, forward and down again. Changes the position only when that leads onto a step
bool PlayerCharacter::TryStep(const DirectX::XMFLOAT3& start, const DirectX::XMFLOAT3& displacement)
{
	const XMFLOAT3 direction = Flatten(displacement);

	if (Length(direction) == 0.0f)
		return false;

	const std::optional<PhysicsRaycastHit> ceiling = Cast(start, { 0.0f, 1.0f, 0.0f }, stepHeight + skin);
	const float rise = ceiling ? std::max(ceiling->distance - skin, 0.0f) : stepHeight + skin;

	XMFLOAT3 position = Add(start, { 0.0f, rise, 0.0f });

	const float length = std::max(std::sqrt(displacement.x * displacement.x + displacement.z * displacement.z), 0.02f);
	const std::optional<PhysicsRaycastHit> wall = Cast(position, direction, length);
	const float forward = wall ? wall->distance : length;

	if (forward < 0.005f)
		return false;

	position = Add(position, Scale(direction, forward));

	const std::optional<PhysicsRaycastHit> floor = Cast(position, down, rise + skin + 0.05f);

	if (!floor || floor->distance <= 0.0f)
		return false;

	XMFLOAT3 origin = Add(floor->point, Scale(direction, 0.02f));
	origin.y += 0.1f;

	const std::optional<PhysicsRaycastHit> surface = m_world.Raycast(origin, down, 0.2f, GetFilter());

	if (!surface || surface->distance <= 0.0f || surface->normal.y < minWalkableNormal)
		return false;

	const float climbed = surface->point.y - (start.y - height * 0.5f);

	if (climbed < 0.02f || climbed > stepHeight + 0.03f)
		return false;

	position.y += skin / std::max(floor->normal.y, 0.6f) - floor->distance;
	m_position = position;

	return true;
}

void PlayerCharacter::Push(PhysicsBody& body, const DirectX::XMFLOAT3& direction, const DirectX::XMFLOAT3& velocity, float deltaTime) const
{
	// only up to the speed of the character, and never harder than it is able to
	const float missing = Dot(velocity, direction) - Dot(body.GetLinearVelocity(), direction);

	if (missing <= 0.0f)
		return;

	body.AddForce(Scale(direction, std::min(pushForce, body.GetMass() * missing / deltaTime)));
}

void PlayerCharacter::MoveOnGround(float deltaTime)
{
	const XMFLOAT3 horizontal = { m_velocity.x * deltaTime, 0.0f, m_velocity.y * deltaTime };

	// same speed along slopes as on flat ground
	const XMFLOAT3 displacement = AlongGround(horizontal, m_groundNormal);
	const XMFLOAT3 start = m_position;

	const SlideResult result = Slide(displacement, SlideMode::Ground, deltaTime);

	if (result.obstacle != nullptr)
	{
		const XMFLOAT3 slid = m_position;

		if (TryStep(start, horizontal))
		{
			const XMFLOAT3 direction = Flatten(horizontal);

			// sliding along the obstacle can lead further
			if (Dot(Subtract(m_position, start), direction) <= Dot(Subtract(slid, start), direction) + 0.001f)
				m_position = slid;
		}
	}

	// stays on the ground down slopes and stairs
	const std::optional<Ground> ground = FindGround(m_position, stepHeight + 2.0f * skin);

	if (ground && ground->isWalkable)
		Land(*ground);
	else
	{
		m_isOnGround = false;
		m_verticalVelocity = std::min(m_platformVelocity.y, 0.0f);
		m_carriedVelocity = { m_platformVelocity.x, m_platformVelocity.z };
		m_pPlatform = nullptr;
	}
}

void PlayerCharacter::MoveInAir(float deltaTime)
{
	const float previousVelocity = m_verticalVelocity;
	m_verticalVelocity -= gravity * deltaTime;

	Slide({ (m_velocity.x + m_carriedVelocity.x) * deltaTime, 0.0f, (m_velocity.y + m_carriedVelocity.y) * deltaTime }, SlideMode::Air, deltaTime);

	const float rise = 0.5f * (previousVelocity + m_verticalVelocity) * deltaTime;

	if (rise > 0.0f)
	{
		const std::optional<PhysicsRaycastHit> hit = Cast(m_position, { 0.0f, 1.0f, 0.0f }, rise);

		if (hit)
		{
			m_position.y += std::max(hit->distance - skin, 0.0f);
			m_verticalVelocity = 0.0f;
		}
		else
			m_position.y += rise;

		return;
	}

	const std::optional<Ground> ground = FindGround(m_position, -rise);

	if (!ground)
	{
		m_position.y += rise;
		return;
	}

	if (ground->isWalkable)
	{
		Land(*ground);
		return;
	}

	// on what is too steep only the part of the gravity along the surface speeds up
	const XMFLOAT3 normal = ground->normal;
	const float sineSquared = std::max(1.0f - normal.y * normal.y, 0.1f);

	m_verticalVelocity = previousVelocity - gravity * sineSquared * deltaTime;

	// along the surface downhill, with this vertical speed
	const float drop = m_verticalVelocity * deltaTime;
	const float across = -drop * normal.y / sineSquared;
	const float previousHeight = m_position.y;

	Slide({ normal.x * across, drop, normal.z * across }, SlideMode::Fall, deltaTime);

	// held by something, such as another slope
	m_verticalVelocity = std::max(m_verticalVelocity, (m_position.y - previousHeight) / deltaTime);
}

void PlayerCharacter::Land(const Ground& ground)
{
	m_position.y = ground.positionY;
	m_groundNormal = ground.normal;
	m_isOnGround = true;
	m_verticalVelocity = 0.0f;
	m_carriedVelocity = { 0.0f, 0.0f };

	PhysicsBody* pBody = ground.body;

	if (pBody != nullptr && pBody->GetMotionType() == PhysicsMotionType::Kinematic)
	{
		if (m_pPlatform != pBody)
			m_platformPose = pBody->GetPose();

		m_pPlatform = pBody;
	}
	else
		m_pPlatform = nullptr;

	// weight on what moves by itself, such as a seesaw
	if (pBody != nullptr && pBody->GetMotionType() == PhysicsMotionType::Dynamic)
		pBody->AddForceAtPosition({ 0.0f, -mass * gravity, 0.0f }, { m_position.x, GetFeetHeight(), m_position.z });
}
