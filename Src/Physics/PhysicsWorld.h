#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsBody.h"
#include "Physics/PhysicsJoint.h"
#include "Physics/PhysicsTypes.h"

// how contacts and joints are solved
enum class PhysicsSolver
{
	ProjectedGaussSeidel,
	// holds joints which carry much more than the weight of their own bodies, such as a chain with a heavy end
	TemporalGaussSeidel
};

class PhysicsWorldOptions
{
public:
	DirectX::XMFLOAT3 GetGravity() const;
	float GetFixedTimestep() const;
	unsigned int GetMaxStepsPerUpdate() const;
	unsigned int GetWorkerThreadCount() const;
	PhysicsSolver GetSolver() const;

public:
	void SetGravity(DirectX::XMFLOAT3 gravity);
	void SetFixedTimestep(float fixedTimestep);
	void SetMaxStepsPerUpdate(unsigned int maxStepsPerUpdate);
	void SetWorkerThreadCount(unsigned int workerThreadCount); // 0 simulates on the calling thread
	void SetSolver(PhysicsSolver solver);

private:
	DirectX::XMFLOAT3 m_gravity = { 0.0f, -9.81f, 0.0f };
	float m_fixedTimestep = 0.02f;
	unsigned int m_maxStepsPerUpdate = 16;
	unsigned int m_workerThreadCount = 2;
	PhysicsSolver m_solver = PhysicsSolver::ProjectedGaussSeidel;
};

// a second receiver of trigger and contact events beside the handlers of the game, for the engine. It is told after
// the handler, and only the user data and hasEntered or hasBegun are sure to be valid: the handler may destroy bodies,
// whose pointers are then null
class PhysicsEventObserver
{
public:
	virtual void OnTrigger(const PhysicsTriggerEvent& event) = 0;
	virtual void OnContact(const PhysicsContactEvent& event) = 0;

protected:
	~PhysicsEventObserver() = default;
};

class PhysicsWorld
{
public:
	static std::unique_ptr<PhysicsWorld> Create(const PhysicsWorldOptions& options = {});

	PhysicsWorld() = default;
	PhysicsWorld(const PhysicsWorld&) = delete;
	PhysicsWorld& operator=(const PhysicsWorld&) = delete;
	virtual ~PhysicsWorld() = default;

public: // simulation
	// runs as many fixed steps as deltaTime allows, time above the step limit is dropped
	virtual void Update(float deltaTime, const std::function<void(float)>& onFixedStep = {}) = 0; // callback runs before each step, with the fixed timestep

	// part of a fixed step which is accumulated but not simulated yet, in range [0, 1)
	virtual float GetInterpolationAlpha() const = 0;

	virtual void SetLayerCollision(unsigned int layerA, unsigned int layerB, bool enabled) = 0;

public: // events
	// one handler for each world, an empty function removes it
	// events of a step are delivered by Update before the next one begins. Handlers may create, destroy, move and push bodies
	// and replace handlers, but not call Update or destroy the world
	// destroying a body which touches another gives the other one its event, after the next step or at once inside of a handler
	// when a handler throws, the remaining events are delivered after the next step
	virtual void SetTriggerHandler(std::function<void(const PhysicsTriggerEvent&)> handler) = 0;
	virtual void SetContactHandler(std::function<void(const PhysicsContactEvent&)> handler) = 0;

	// one for each world, nullptr removes it. It has to outlive the updates
	virtual void SetEventObserver(PhysicsEventObserver* observer) = 0;

	// called once for a joint which broke. A joint which was destroyed or detached before that gives no event
	virtual void SetJointBreakHandler(std::function<void(PhysicsJoint&)> handler) = 0;

public: // bodies
	virtual std::unique_ptr<PhysicsBody> CreateBody(const PhysicsBodyDescription& description) = 0;

	// a function which cooks what bodies of a shape need, so that creating them later costs little. Every thread may call it,
	// also after the world is gone. Throws for a shape which can't be cooked
	virtual std::function<void(const PhysicsShape&)> GetShapeCooker() const = 0;

public: // joints
	// whoever holds the joint owns it
	virtual std::unique_ptr<PhysicsFixedJoint> CreateFixedJoint(const PhysicsFixedJointDescription& description) = 0;
	virtual std::unique_ptr<PhysicsHingeJoint> CreateHingeJoint(const PhysicsHingeJointDescription& description) = 0;
	virtual std::unique_ptr<PhysicsSliderJoint> CreateSliderJoint(const PhysicsSliderJointDescription& description) = 0;
	virtual std::unique_ptr<PhysicsBallJoint> CreateBallJoint(const PhysicsBallJointDescription& description) = 0;
	virtual std::unique_ptr<PhysicsDistanceJoint> CreateDistanceJoint(const PhysicsDistanceJointDescription& description) = 0;

	// the joint which a state tells about, such as one of a file. Its frames are used as they are, not calculated from the
	// poses of the bodies, and GetState gives the same state. bodyB is null for the world
	// throws for values which are refused and for a broken state, which can't be made again
	virtual std::unique_ptr<PhysicsJoint> CreateJoint(const PhysicsJointState& state, PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData) = 0;

public: // queries
	// a query gives each body at most once, except GetPenetrations which has one entry for each overlapped part
	// a ray or sphere which starts inside of a shape hits it at distance 0
	virtual std::optional<PhysicsRaycastHit> Raycast(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter = {}) const = 0;

	// sorted by distance, the nearest hit of each body
	virtual std::vector<PhysicsRaycastHit> RaycastAll(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter = {}) const = 0;

	// point equals origin when the sphere starts inside of a shape
	virtual std::optional<PhysicsRaycastHit> SphereCast(const DirectX::XMFLOAT3& origin, float radius, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter = {}) const = 0;

	// casts and overlaps with any shape work with all shapes but meshes, height fields and compounds with such a part, those throw
	// a cast which starts inside of a shape hits it at distance 0, point is the position and normal is against the direction
	// GetPenetrations tells how to get out
	virtual std::optional<PhysicsRaycastHit> ShapeCast(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter = {}) const = 0;

	// sorted by distance, the nearest hit of each body
	virtual std::vector<PhysicsRaycastHit> ShapeCastAll(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter = {}) const = 0;

	virtual std::vector<PhysicsBody*> OverlapShape(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter = {}) const = 0;

	// deepest first, shapes which only touch are left out
	// for a compound as the asking shape the deepest of its parts counts for each part of a body
	virtual std::vector<PhysicsPenetration> GetPenetrations(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter = {}) const = 0;

	virtual std::vector<PhysicsBody*> OverlapSphere(const DirectX::XMFLOAT3& center, float radius, const PhysicsQueryFilter& filter = {}) const = 0;
	virtual std::vector<PhysicsBody*> OverlapBox(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& halfExtents, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter = {}) const = 0;
};
