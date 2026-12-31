#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Components/PrimitiveComponent.h"

enum class CourseColor
{
	Ground,
	Ramp,
	SteepRamp,
	Stairs,
	Wall,
	Door,
	Crate,
	Heavy,
	Chain,
	Ball,
	Seesaw,
	Lift,
	Hill,
	Count
};

// one drawn shape of a piece, relative to its body
struct CourseVisual
{
	PrimitiveDescription description;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	CourseColor color = CourseColor::Ground;
};

struct CoursePiece
{
	std::string name;
	std::unique_ptr<PhysicsBody> body;
	std::vector<CourseVisual> visuals;
	PhysicsPose startPose;
	PhysicsPose previousPose;
};

// everything in the playground which physics knows, apart from the character and the vehicle. It owns the bodies and
// joints and takes the trigger handler of the world
class PlaygroundCourse
{
public:
	// places, for the sample, its demo and the tests
	static constexpr float rampStart = 5.0f; // z of the lower end of every ramp
	static constexpr float rampLength = 6.0f;
	static constexpr std::array<float, 4> rampAngles = { { 20.0f, 35.0f, 50.0f, 60.0f } };
	static constexpr std::array<float, 4> rampX = { { -6.0f, -10.0f, -14.0f, -18.0f } };

	static constexpr float stairStart = 5.0f;
	static constexpr float stairTread = 0.5f;
	static constexpr std::array<float, 4> stairHeights = { { 0.15f, 0.25f, 0.35f, 0.5f } };
	static constexpr std::array<float, 4> stairX = { { 4.0f, 7.0f, 10.0f, 13.0f } };
	static constexpr unsigned int stairCount = 5;

	static constexpr DirectX::XMFLOAT3 doorCenter = { -12.0f, 1.1f, -6.5f };
	static constexpr DirectX::XMFLOAT3 chainAnchor = { 6.0f, 4.45f, -8.0f };
	static constexpr unsigned int linkCount = 10;
	static constexpr float linkLength = 0.34f;
	static constexpr float ballRadius = 0.3f;
	static constexpr DirectX::XMFLOAT3 liftCenter = { 14.0f, 0.0f, -8.0f }; // at the bottom
	static constexpr float liftTravel = 2.9f;
	static constexpr DirectX::XMFLOAT3 vehicleStart = { 22.0f, 1.0f, -4.0f };

public:
	explicit PlaygroundCourse(PhysicsWorld& world);
	~PlaygroundCourse();
	PlaygroundCourse(const PlaygroundCourse&) = delete;
	PlaygroundCourse& operator=(const PlaygroundCourse&) = delete;

public:
	// before every physics step
	void StorePoses();
	void FixedUpdate(float deltaTime);

	// puts everything back which moved
	void Reset();

public:
	const std::vector<CoursePiece>& GetPieces() const;
	PhysicsPose GetInterpolatedPose(const CoursePiece& piece, float alpha) const;

	float GetDoorAngle() const; // radians, 0 closed
	unsigned int GetBodiesAtDoor() const;

	// height of the platform above its lowest place
	float GetLiftHeight() const;

	// seconds which the lift still waits at the bottom, 0 while it moves or is at the top
	float GetLiftWaitAtBottom() const;

	float GetChainLength() const; // from the anchor to the middle of the ball, when stretched
	float GetBallDistance() const; // same, as it is now

	PhysicsBody& GetCrate() const;
	PhysicsBody& GetHeavyBlock() const;
	PhysicsBody& GetBall() const;

private:
	size_t AddPiece(std::string name, PhysicsBodyDescription description, std::vector<CourseVisual> visuals);
	size_t AddBox(std::string name, DirectX::XMFLOAT3 halfExtents, DirectX::XMFLOAT3 position, CourseColor color, PhysicsMotionType motionType = PhysicsMotionType::Static, float mass = 1.0f, DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f });

	void CreateRamps();
	void CreateStairs();
	void CreatePassage();
	void CreateRoom();
	void CreateLooseBoxes();
	void CreateChain();
	void CreateSeesaw();
	void CreateLift();
	void CreateHill();
	void CreateVehicleArea();

	void OnTrigger(const PhysicsTriggerEvent& event);

private:
	PhysicsWorld& m_world;

	// joints go first, so they are declared after the bodies
	std::vector<CoursePiece> m_pieces;
	std::unique_ptr<PhysicsBody> m_doorTrigger;
	std::unique_ptr<PhysicsHingeJoint> m_doorHinge;
	std::unique_ptr<PhysicsHingeJoint> m_seesawHinge;
	std::vector<std::unique_ptr<PhysicsBallJoint>> m_chainJoints;

	size_t m_door = 0;
	size_t m_lift = 0;
	size_t m_crate = 0;
	size_t m_heavyBlock = 0;
	size_t m_ball = 0;

	unsigned int m_bodiesAtDoor = 0;
	float m_liftTime = 0.0f;
};
