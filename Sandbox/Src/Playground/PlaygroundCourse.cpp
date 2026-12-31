#include "PlaygroundCourse.h"
#include "PlaygroundLayers.h"

#include "Physics/PhysicsShape.h"
#include "Scene/PrimitiveMesh.h"

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	constexpr float liftSpeed = 1.0f;
	constexpr float liftWait = 4.0f;
	constexpr float doorOpenAngle = 1.65f;
	constexpr float chainStartAngle = 0.5f;

	// userData of the door, which its own trigger doesn't count
	char doorTag = 0;

	XMFLOAT4 Rotation(float pitch, float yaw, float roll)
	{
		XMFLOAT4 result;
		DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionRotationRollPitchYaw(pitch, yaw, roll));

		return result;
	}

	PrimitiveDescription Box(XMFLOAT3 halfExtents)
	{
		return { .type = PrimitiveType::Box, .halfExtents = halfExtents };
	}

	CourseVisual Visual(const PrimitiveDescription& description, CourseColor color, XMFLOAT3 position = { 0.0f, 0.0f, 0.0f })
	{
		return { .description = description, .position = position, .color = color };
	}

	// height of the lift platform above the bottom, over one cycle of waiting and moving
	float GetLiftOffset(float time)
	{
		const float travelTime = PlaygroundCourse::liftTravel / liftSpeed;

		if (time < liftWait)
			return 0.0f;

		if (time < liftWait + travelTime)
			return (time - liftWait) * liftSpeed;

		if (time < 2.0f * liftWait + travelTime)
			return PlaygroundCourse::liftTravel;

		return PlaygroundCourse::liftTravel - (time - 2.0f * liftWait - travelTime) * liftSpeed;
	}
}

PlaygroundCourse::PlaygroundCourse(PhysicsWorld& world)
	:
	m_world(world)
{
	// the character moves by casts, as a kinematic body it would push everything without a limit
	for (unsigned int layer = 0; layer < 32; layer++)
		if (layer != PlaygroundLayers::trigger)
			m_world.SetLayerCollision(PlaygroundLayers::character, layer, false);

	AddBox("Ground", { 45.0f, 0.5f, 35.0f }, { 10.0f, -0.5f, 0.0f }, CourseColor::Ground);

	CreateRamps();
	CreateStairs();
	CreatePassage();
	CreateRoom();
	CreateLooseBoxes();
	CreateChain();
	CreateSeesaw();
	CreateLift();
	CreateHill();
	CreateVehicleArea();

	m_world.SetTriggerHandler([this](const PhysicsTriggerEvent& event) { OnTrigger(event); });
}

PlaygroundCourse::~PlaygroundCourse()
{
	m_world.SetTriggerHandler({});
}

void PlaygroundCourse::StorePoses()
{
	for (CoursePiece& piece : m_pieces)
		if (piece.body->GetMotionType() != PhysicsMotionType::Static)
			piece.previousPose = piece.body->GetPose();
}

void PlaygroundCourse::FixedUpdate(float deltaTime)
{
	const float cycle = 2.0f * (liftWait + liftTravel / liftSpeed);

	m_liftTime = std::fmod(m_liftTime + deltaTime, cycle);

	PhysicsBody& lift = *m_pieces[m_lift].body;
	lift.SetKinematicTarget({ liftCenter.x, liftCenter.y + GetLiftOffset(m_liftTime), liftCenter.z }, { 0.0f, 0.0f, 0.0f, 1.0f });
}

void PlaygroundCourse::Reset()
{
	m_liftTime = 0.0f;

	for (CoursePiece& piece : m_pieces)
	{
		const PhysicsMotionType motionType = piece.body->GetMotionType();

		if (motionType == PhysicsMotionType::Static)
			continue;

		piece.body->SetPose(piece.startPose.position, piece.startPose.rotation);
		piece.previousPose = piece.startPose;

		if (motionType == PhysicsMotionType::Dynamic)
		{
			piece.body->SetLinearVelocity({ 0.0f, 0.0f, 0.0f });
			piece.body->SetAngularVelocity({ 0.0f, 0.0f, 0.0f });
		}
		else
			piece.body->SetKinematicTarget(piece.startPose.position, piece.startPose.rotation);
	}
}

const std::vector<CoursePiece>& PlaygroundCourse::GetPieces() const
{
	return m_pieces;
}

PhysicsPose PlaygroundCourse::GetInterpolatedPose(const CoursePiece& piece, float alpha) const
{
	const PhysicsPose current = piece.body->GetPose();
	PhysicsPose result;

	DirectX::XMStoreFloat3(&result.position, DirectX::XMVectorLerp(DirectX::XMLoadFloat3(&piece.previousPose.position), DirectX::XMLoadFloat3(&current.position), alpha));
	DirectX::XMStoreFloat4(&result.rotation, DirectX::XMQuaternionSlerp(DirectX::XMLoadFloat4(&piece.previousPose.rotation), DirectX::XMLoadFloat4(&current.rotation), alpha));

	return result;
}

float PlaygroundCourse::GetDoorAngle() const
{
	return m_doorHinge->GetAngle();
}

unsigned int PlaygroundCourse::GetBodiesAtDoor() const
{
	return m_bodiesAtDoor;
}

float PlaygroundCourse::GetLiftHeight() const
{
	return m_pieces[m_lift].body->GetPose().position.y - liftCenter.y;
}

float PlaygroundCourse::GetLiftWaitAtBottom() const
{
	return m_liftTime < liftWait ? liftWait - m_liftTime : 0.0f;
}

float PlaygroundCourse::GetChainLength() const
{
	return float(linkCount) * linkLength + ballRadius;
}

float PlaygroundCourse::GetBallDistance() const
{
	const XMFLOAT3 position = GetBall().GetPose().position;
	const float x = position.x - chainAnchor.x;
	const float y = position.y - chainAnchor.y;
	const float z = position.z - chainAnchor.z;

	return std::sqrt(x * x + y * y + z * z);
}

PhysicsBody& PlaygroundCourse::GetCrate() const
{
	return *m_pieces[m_crate].body;
}

PhysicsBody& PlaygroundCourse::GetHeavyBlock() const
{
	return *m_pieces[m_heavyBlock].body;
}

PhysicsBody& PlaygroundCourse::GetBall() const
{
	return *m_pieces[m_ball].body;
}

size_t PlaygroundCourse::AddPiece(std::string name, PhysicsBodyDescription description, std::vector<CourseVisual> visuals)
{
	const bool isDynamic = description.motionType == PhysicsMotionType::Dynamic;

	description.layer = isDynamic ? PlaygroundLayers::loose : PlaygroundLayers::scenery;

	CoursePiece piece;
	piece.name = std::move(name);
	piece.body = m_world.CreateBody(description);
	piece.visuals = std::move(visuals);
	piece.startPose = { description.position, description.rotation };
	piece.previousPose = piece.startPose;

	m_pieces.push_back(std::move(piece));

	return m_pieces.size() - 1;
}

size_t PlaygroundCourse::AddBox(std::string name, DirectX::XMFLOAT3 halfExtents, DirectX::XMFLOAT3 position, CourseColor color, PhysicsMotionType motionType, float mass, DirectX::XMFLOAT4 rotation)
{
	PhysicsBodyDescription description;
	description.shape = std::make_shared<PhysicsBoxShape>(halfExtents);
	description.motionType = motionType;
	description.mass = mass;
	description.position = position;
	description.rotation = rotation;

	return AddPiece(std::move(name), description, { Visual(Box(halfExtents), color) });
}

void PlaygroundCourse::CreateRamps()
{
	constexpr float halfThickness = 0.15f;
	constexpr float halfWidth = 1.5f;

	for (size_t i = 0; i < rampAngles.size(); i++)
	{
		const float angle = DirectX::XMConvertToRadians(rampAngles[i]);
		const float sine = std::sin(angle);
		const float cosine = std::cos(angle);

		// middle of the top face, moved half of the thickness against its normal
		const XMFLOAT3 center = {
			rampX[i],
			0.5f * rampLength * sine - halfThickness * cosine,
			rampStart + 0.5f * rampLength * cosine + halfThickness * sine };

		AddBox("Ramp", { halfWidth, halfThickness, 0.5f * rampLength }, center, i < 3 ? CourseColor::Ramp : CourseColor::SteepRamp,
			PhysicsMotionType::Static, 1.0f, Rotation(-angle, 0.0f, 0.0f));

		// landing at the top
		const float height = rampLength * sine;

		AddBox("Landing", { halfWidth, 0.5f * height, 1.0f }, { rampX[i], 0.5f * height, rampStart + rampLength * cosine + 1.0f }, CourseColor::Wall);
	}
}

void PlaygroundCourse::CreateStairs()
{
	for (size_t i = 0; i < stairHeights.size(); i++)
	{
		const unsigned int count = i + 1 < stairHeights.size() ? stairCount : 3;

		for (unsigned int step = 0; step < count; step++)
		{
			const float height = float(step + 1) * stairHeights[i];
			const float depth = step + 1 < count ? stairTread : 2.0f; // the last one is a landing
			const float z = stairStart + float(step) * stairTread + 0.5f * depth;

			AddBox("Stair", { 1.1f, 0.5f * height, 0.5f * depth }, { stairX[i], 0.5f * height, z }, CourseColor::Stairs);
		}
	}
}

void PlaygroundCourse::CreatePassage()
{
	// 1.95 m high
	AddBox("Passage side", { 0.15f, 0.975f, 2.0f }, { -1.15f, 0.975f, 10.0f }, CourseColor::Wall);
	AddBox("Passage side", { 0.15f, 0.975f, 2.0f }, { 1.15f, 0.975f, 10.0f }, CourseColor::Wall);
	AddBox("Passage ceiling", { 1.3f, 0.15f, 2.0f }, { 0.0f, 2.1f, 10.0f }, CourseColor::Wall);
}

void PlaygroundCourse::CreateRoom()
{
	const float x = doorCenter.x;
	const float z = doorCenter.z;

	// walls around an opening of 1.34 m, the room is behind the door
	AddBox("Wall", { 0.915f, 1.3f, 0.1f }, { x - 1.585f, 1.3f, z }, CourseColor::Wall);
	AddBox("Wall", { 0.915f, 1.3f, 0.1f }, { x + 1.585f, 1.3f, z }, CourseColor::Wall);
	AddBox("Wall", { 0.67f, 0.18f, 0.1f }, { x, 2.42f, z }, CourseColor::Wall);
	AddBox("Wall", { 0.1f, 1.3f, 2.4f }, { x - 2.4f, 1.3f, z - 2.5f }, CourseColor::Wall);
	AddBox("Wall", { 0.1f, 1.3f, 2.4f }, { x + 2.4f, 1.3f, z - 2.5f }, CourseColor::Wall);
	AddBox("Wall", { 2.5f, 1.3f, 0.1f }, { x, 1.3f, z - 5.0f }, CourseColor::Wall);

	{
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 0.6f, 1.075f, 0.05f });
		description.position = doorCenter;
		description.mass = 20.0f;
		description.userData = &doorTag;

		m_door = AddPiece("Door", description, {
			Visual(Box({ 0.6f, 1.075f, 0.05f }), CourseColor::Door),
			Visual(Box({ 0.05f, 0.05f, 0.1f }), CourseColor::Chain, { 0.45f, -0.05f, 0.0f }) });
	}

	{
		PhysicsHingeJointDescription description;
		description.bodyA = m_pieces[m_door].body.get();
		description.anchor = { x - 0.6f, doorCenter.y, z };
		description.axis = { 0.0f, 1.0f, 0.0f };
		description.limits = PhysicsJointLimits{ -1.75f, 1.75f };

		m_doorHinge = m_world.CreateHingeJoint(description);
		m_doorHinge->SetSpring(0.0f, 150.0f, 50.0f, 400.0f);
	}

	{
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 1.2f, 0.95f, 1.8f });
		description.motionType = PhysicsMotionType::Static;
		description.position = { x, 1.0f, z };
		description.layer = PlaygroundLayers::trigger;
		description.isTrigger = true;

		m_doorTrigger = m_world.CreateBody(description);
	}
}

void PlaygroundCourse::CreateLooseBoxes()
{
	const XMFLOAT3 half = { 0.35f, 0.35f, 0.35f };

	m_crate = AddBox("Crate", half, { -3.0f, 0.35f, -3.0f }, CourseColor::Crate, PhysicsMotionType::Dynamic, 20.0f);
	AddBox("Crate", half, { -3.9f, 0.35f, -2.5f }, CourseColor::Crate, PhysicsMotionType::Dynamic, 20.0f);
	AddBox("Crate", half, { -3.9f, 1.06f, -2.5f }, CourseColor::Crate, PhysicsMotionType::Dynamic, 20.0f);

	m_heavyBlock = AddBox("Heavy block", { 0.6f, 0.6f, 0.6f }, { -5.5f, 0.6f, 0.0f }, CourseColor::Heavy, PhysicsMotionType::Dynamic, 300.0f);
}

void PlaygroundCourse::CreateChain()
{
	const XMFLOAT3 anchor = chainAnchor;

	AddBox("Chain post", { 0.15f, 2.35f, 0.15f }, { anchor.x - 2.6f, 2.35f, anchor.z }, CourseColor::Wall);
	AddBox("Chain post", { 0.15f, 2.35f, 0.15f }, { anchor.x + 2.6f, 2.35f, anchor.z }, CourseColor::Wall);
	AddBox("Chain beam", { 2.75f, 0.12f, 0.15f }, { anchor.x, anchor.y + 0.25f, anchor.z }, CourseColor::Wall);
	AddBox("Chain holder", { 0.08f, 0.07f, 0.08f }, { anchor.x, anchor.y + 0.07f, anchor.z }, CourseColor::Chain);

	// starts swung to the side
	const XMFLOAT3 direction = { std::sin(chainStartAngle), -std::cos(chainStartAngle), 0.0f };
	const XMFLOAT4 rotation = Rotation(0.0f, 0.0f, chainStartAngle);
	const auto along = [&](float distance) { return XMFLOAT3{ anchor.x + direction.x * distance, anchor.y + direction.y * distance, anchor.z }; };

	const std::shared_ptr<const PhysicsShape> linkShape = std::make_shared<PhysicsCapsuleShape>(0.06f, linkLength - 0.01f);
	const PrimitiveDescription linkMesh = { .type = PrimitiveType::Capsule, .radius = 0.06f, .height = linkLength };

	PhysicsBody* pPrevious = nullptr;

	const auto join = [&](PhysicsBody& body, float distance)
		{
			PhysicsBallJointDescription description;
			description.bodyA = &body;
			description.bodyB = pPrevious;
			description.anchor = along(distance);
			description.axis = direction;

			m_chainJoints.push_back(m_world.CreateBallJoint(description));
			pPrevious = &body;
		};

	for (unsigned int i = 0; i < linkCount; i++)
	{
		PhysicsBodyDescription description;
		description.shape = linkShape;
		description.position = along((float(i) + 0.5f) * linkLength);
		description.rotation = rotation;
		description.mass = 1.0f;

		const size_t piece = AddPiece("Chain link", description, { Visual(linkMesh, CourseColor::Chain) });
		join(*m_pieces[piece].body, float(i) * linkLength);
	}

	PhysicsBodyDescription description;
	description.shape = std::make_shared<PhysicsSphereShape>(ballRadius);
	description.position = along(GetChainLength());
	description.mass = 20.0f;

	m_ball = AddPiece("Ball of the chain", description, { Visual({ .type = PrimitiveType::Sphere, .radius = ballRadius }, CourseColor::Ball) });
	join(GetBall(), float(linkCount) * linkLength);
}

void PlaygroundCourse::CreateSeesaw()
{
	constexpr XMFLOAT3 center = { -2.0f, 0.42f, -10.0f };

	AddBox("Seesaw foot", { 0.15f, 0.17f, 0.6f }, { center.x, 0.17f, center.z }, CourseColor::Wall);

	const XMFLOAT3 half = { 2.0f, 0.075f, 0.75f };

	PhysicsBodyDescription description;
	description.shape = std::make_shared<PhysicsBoxShape>(half);
	description.position = center;
	description.mass = 60.0f;
	description.centerOfMass = XMFLOAT3{ -0.15f, 0.0f, 0.0f }; // rests with this end down, to walk on

	const size_t plank = AddPiece("Seesaw", description, { Visual(Box(half), CourseColor::Seesaw) });

	PhysicsHingeJointDescription hinge;
	hinge.bodyA = m_pieces[plank].body.get();
	hinge.anchor = center;
	hinge.axis = { 0.0f, 0.0f, 1.0f };
	hinge.limits = PhysicsJointLimits{ -0.17f, 0.17f };

	m_seesawHinge = m_world.CreateHingeJoint(hinge);
}

void PlaygroundCourse::CreateLift()
{
	m_lift = AddBox("Lift", { 1.25f, 0.1f, 1.25f }, liftCenter, CourseColor::Lift, PhysicsMotionType::Kinematic);

	// landing beside it at the top
	const float top = liftCenter.y + liftTravel + 0.1f;
	const float x = liftCenter.x + 2.55f;

	AddBox("Lift landing", { 1.25f, 0.1f, 1.25f }, { x, top - 0.1f, liftCenter.z }, CourseColor::Stairs);

	for (const float offset : { -1.1f, 1.1f })
		AddBox("Lift pillar", { 0.1f, 0.5f * (top - 0.2f), 0.1f }, { x + 1.1f, 0.5f * (top - 0.2f), liftCenter.z + offset }, CourseColor::Wall);
}

void PlaygroundCourse::CreateHill()
{
	// triangle mesh with the form of a pyramid, without the base
	const XMFLOAT3 half = { 3.0f, 1.0f, 3.0f };

	const std::array<XMFLOAT3, 5> vertices = { {
		{ 0.0f, half.y, 0.0f }, { -half.x, -half.y, -half.z }, { half.x, -half.y, -half.z }, { half.x, -half.y, half.z }, { -half.x, -half.y, half.z } } };
	const std::array<std::uint32_t, 12> indices = { 1, 0, 2, 2, 0, 3, 3, 0, 4, 4, 0, 1 };

	PhysicsBodyDescription description;
	description.shape = std::make_shared<PhysicsMeshShape>(vertices, indices);
	description.motionType = PhysicsMotionType::Static;
	description.position = { 2.0f, half.y, -17.0f };

	AddPiece("Hill", description, { Visual({ .type = PrimitiveType::Pyramid, .halfExtents = half }, CourseColor::Hill) });
}

void PlaygroundCourse::CreateVehicleArea()
{
	// a hill of 10 degrees to park on, its lower end at z = 6
	const float angle = DirectX::XMConvertToRadians(10.0f);
	constexpr float halfLength = 7.0f;
	constexpr float halfThickness = 0.15f;

	AddBox("Parking slope", { 4.0f, halfThickness, halfLength },
		{ 40.0f, halfLength * std::sin(angle) - halfThickness * std::cos(angle), 6.0f + halfLength * std::cos(angle) + halfThickness * std::sin(angle) },
		CourseColor::Ramp, PhysicsMotionType::Static, 1.0f, Rotation(-angle, 0.0f, 0.0f));

	// loose posts to drive into
	for (unsigned int i = 0; i < 4; i++)
		AddBox("Post", { 0.2f, 0.45f, 0.2f }, { 29.0f, 0.45f, 2.0f + 4.0f * float(i) }, CourseColor::Crate, PhysicsMotionType::Dynamic, 15.0f);
}

void PlaygroundCourse::OnTrigger(const PhysicsTriggerEvent& event)
{
	// the door is inside of the trigger too
	if (event.otherUserData == &doorTag)
		return;

	if (event.hasEntered)
	{
		// opens away from whoever comes first
		if (m_bodiesAtDoor++ == 0 && event.other != nullptr)
		{
			const bool isInFront = event.other->GetPose().position.z > doorCenter.z;

			m_doorHinge->SetSpring(isInFront ? doorOpenAngle : -doorOpenAngle, 150.0f, 50.0f, 400.0f);
		}
	}
	else if (m_bodiesAtDoor > 0 && --m_bodiesAtDoor == 0)
		m_doorHinge->SetSpring(0.0f, 150.0f, 50.0f, 400.0f);
}
