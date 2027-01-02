#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsTypes.h"
#include <DirectXMath.h>

#include <limits>

// joints connect two bodies, or one body with the world
// angles and positions are those of body A relative to body B (or the world), and are 0 in the poses of creation
// positive is along the axis, and around it in the direction of XMQuaternionRotationAxis. The axis moves with the bodies

enum class PhysicsJointType
{
	Fixed,
	Hinge,
	Slider,
	Ball,
	Distance
};

// radians or metres
struct PhysicsJointLimits
{
	float lower = 0.0f;
	float upper = 0.0f;
};

struct PhysicsJointDescription
{
	PhysicsBody* bodyA = nullptr; // required, not static
	PhysicsBody* bodyB = nullptr; // null: joined to the world. One of the two has to be dynamic

	// in world space, for the poses the bodies have when the joint is created
	DirectX::XMFLOAT3 anchor = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 axis = { 0.0f, 1.0f, 0.0f };

	bool bodiesCollide = false; // the two bodies with each other

	// the joint breaks when it needs more than this to hold, in newtons and newton metres
	// forces of motors and springs do not count
	float breakForce = std::numeric_limits<float>::infinity();
	float breakTorque = std::numeric_limits<float>::infinity();

	void* userData = nullptr;
};

// holds A rigidly in its place
struct PhysicsFixedJointDescription : PhysicsJointDescription
{

};

// turns around the axis
struct PhysicsHingeJointDescription : PhysicsJointDescription
{
	std::optional<PhysicsJointLimits> limits; // inside of (-pi, pi)
};

// moves along the axis
struct PhysicsSliderJointDescription : PhysicsJointDescription
{
	std::optional<PhysicsJointLimits> limits;
};

// separate limits of the swing around two axes which are at right angles to the axis of the joint, each inside of (-pi, pi)
struct PhysicsSwingLimits
{
	PhysicsJointLimits y; // around swingAxis
	PhysicsJointLimits z; // around the cross product of axis and swingAxis
};

// turns freely around the anchor
struct PhysicsBallJointDescription : PhysicsJointDescription
{
	std::optional<float> swingLimit; // largest angle between the axes of the two bodies, inside of (0, pi)
	std::optional<PhysicsJointLimits> twistLimits; // turn around the axis, inside of (-pi, pi)

	// instead of swingLimit, for joints which turn further one way than the other, such as a knee
	std::optional<PhysicsSwingLimits> swingLimits;
	DirectX::XMFLOAT3 swingAxis = { 0.0f, 0.0f, 1.0f }; // of swingLimits, in world space, not along the axis
};

// keeps the distance between anchor, which is on A, and anchorB
struct PhysicsDistanceJointDescription : PhysicsJointDescription
{
	DirectX::XMFLOAT3 anchorB = { 0.0f, 0.0f, 0.0f }; // on B, in world space

	float minDistance = 0.0f;
	float maxDistance = std::numeric_limits<float>::infinity(); // infinity: no maximum

	// with one of these above 0 the distances are not hard, a spring pulls back into their range
	float stiffness = 0.0f; // newtons per metre
	float damping = 0.0f; // newtons per metre per second
};

enum class PhysicsJointDriveType
{
	None,
	Motor,
	Spring
};

// of hinges and sliders
struct PhysicsJointDrive
{
	PhysicsJointDriveType type = PhysicsJointDriveType::None;
	float target = 0.0f; // speed of a motor, angle or position of a spring
	float stiffness = 0.0f; // of a spring
	float damping = 0.0f; // of a spring
	float maxForce = 0.0f; // or torque
};

// everything a joint is, apart from its bodies and user data. PhysicsWorld::CreateJoint makes the same joint from it
struct PhysicsJointState
{
	PhysicsJointType type = PhysicsJointType::Fixed;

	// in the bodies, frameB in the world for a joint to the world. Angle and position are 0 where the two are the same
	PhysicsPose frameA;
	PhysicsPose frameB;

	bool bodiesCollide = false;
	float breakForce = std::numeric_limits<float>::infinity();
	float breakTorque = std::numeric_limits<float>::infinity();

	std::optional<PhysicsJointLimits> limits; // angle of a hinge, position of a slider
	std::optional<float> swingLimit; // of ball joints, as the following two
	std::optional<PhysicsJointLimits> twistLimits;
	std::optional<PhysicsSwingLimits> swingLimits;

	// of distance joints
	float minDistance = 0.0f;
	float maxDistance = std::numeric_limits<float>::infinity();
	float stiffness = 0.0f;
	float damping = 0.0f;

	PhysicsJointDrive drive;
	bool isBroken = false;
};

// joint of a PhysicsWorld, destroying it removes it and wakes its bodies
// when one of its bodies or the world is destroyed first, the joint is detached: IsAttached is false, the other methods
// throw, apart from GetState, and destroying it is safe
// a broken joint stays attached and can be read, but it no longer acts, and its setters have no effect
// setters of limits, motors and springs wake the bodies
// PhysicsBody::SetPose works on jointed bodies, the joint then pulls them back together
class PhysicsJoint
{
public:
	PhysicsJoint() = default;
	PhysicsJoint(const PhysicsJoint&) = delete;
	PhysicsJoint& operator=(const PhysicsJoint&) = delete;
	virtual ~PhysicsJoint() = default;

public:
	virtual PhysicsJointType GetType() const = 0;
	virtual PhysicsBody* GetBodyA() const = 0; // not owned
	virtual PhysicsBody* GetBodyB() const = 0; // same, null for the world
	virtual void* GetUserData() const = 0;

	virtual bool IsBroken() const = 0;
	virtual bool IsAttached() const = 0;

	// the values as they were given to the joint, also of a detached one
	virtual PhysicsJointState GetState() const = 0;

	// moves a joint to the world to another place of it (frameB of the state), also one which is detached. Nothing is woken
	virtual void SetWorldFrame(const PhysicsPose& frame) = 0;
};

class PhysicsFixedJoint : public PhysicsJoint
{

};

class PhysicsHingeJoint : public PhysicsJoint
{
public:
	virtual float GetAngle() const = 0; // in [-pi, pi], whole turns are not counted

	virtual void SetLimits(const std::optional<PhysicsJointLimits>& limits) = 0;

public: // drive, a motor or a spring. One replaces the other
	// turns for any number of turns. The bodies don't fall asleep while the target speed is not 0
	virtual void SetMotor(float targetSpeed, float maxTorque) = 0; // radians per second, newton metres

	// targetAngle has to be inside of (-pi, pi), the spring goes the way which doesn't cross half a turn
	virtual void SetSpring(float targetAngle, float stiffness, float damping, float maxTorque) = 0;

	virtual void StopDrive() = 0;
};

class PhysicsSliderJoint : public PhysicsJoint
{
public:
	virtual float GetPosition() const = 0; // metres

	virtual void SetLimits(const std::optional<PhysicsJointLimits>& limits) = 0;

public: // drive, a motor or a spring. One replaces the other
	// the bodies don't fall asleep while the target speed is not 0
	virtual void SetMotor(float targetSpeed, float maxForce) = 0; // metres per second, newtons

	virtual void SetSpring(float targetPosition, float stiffness, float damping, float maxForce) = 0;

	virtual void StopDrive() = 0;
};

class PhysicsBallJoint : public PhysicsJoint
{
public:
	// replaces swingLimits of the description too
	virtual void SetLimits(const std::optional<float>& swingLimit, const std::optional<PhysicsJointLimits>& twistLimits) = 0;
};

class PhysicsDistanceJoint : public PhysicsJoint
{
public:
	virtual float GetDistance() const = 0; // between the anchors

	virtual void SetDistances(float minDistance, float maxDistance) = 0;
};
