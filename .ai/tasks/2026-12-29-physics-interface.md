# Abstract physics interface, PhysX internal

Status: done

## Goal

Engine and game code use abstract physics classes. Everything PhysX lives in `Src/Physics/PhysX/` and is seen by nothing outside it except the factory. Requested by the user on 2026-12-29.

## Decisions

- `PhysicsWorld` and `PhysicsBody` are pure interfaces. `PhysicsWorld::Create` is the only place that names the backend.
- Bodies are objects, not handles. `CreateBody` returns `std::unique_ptr<PhysicsBody>`; destroying it removes the body from the world. `PhysicsBodyHandle`, `DestroyBody` and `IsBodyValid` are removed. Queries return non-owning `PhysicsBody*`.
- A world destroyed before its bodies detaches them: their methods then throw, and destroying them is safe.
- One body class for all motion types. Calls that do not fit the motion type throw, as before.
- Shapes are small immutable classes that check their sizes on construction. They hold no backend data; the backend converts them by `GetType()`.
- The scene link class `PhysicsBody` in `Src/Scene/` becomes `PhysicsComponent`. It keeps the pose synchronization and `Teleport`, and gives access to the body instead of forwarding every call.
- `Application::physics` becomes `std::unique_ptr<PhysicsWorld>`, still declared before `scene`.
- Behaviour, limits, error messages and comments that still apply stay the same.

## Public interface

`Src/Physics/PhysicsShape.h`

```cpp
enum class PhysicsShapeType { Box, Sphere, Capsule, Pyramid };

class PhysicsShape // abstract, not copyable
{
public:
	virtual ~PhysicsShape() = default;
	virtual PhysicsShapeType GetType() const = 0;
};

PhysicsBoxShape(DirectX::XMFLOAT3 halfExtents);      // GetHalfExtents()
PhysicsSphereShape(float radius);                    // GetRadius()
PhysicsCapsuleShape(float radius, float height);     // GetRadius(), GetHeight(). Along Y, total height with caps
PhysicsPyramidShape(DirectX::XMFLOAT3 halfExtents);  // GetHalfExtents()
```

`Src/Physics/PhysicsTypes.h`: `PhysicsMotionType`, `PhysicsPose`, `PhysicsQueryFilter`, `PhysicsBodyDescription` (as today, but `std::shared_ptr<const PhysicsShape> shape;`, which is required), `PhysicsRaycastHit` (as today, but `PhysicsBody* body = nullptr;`).

`Src/Physics/PhysicsBody.h`

```cpp
class PhysicsBody // abstract, not copyable
{
public:
	virtual ~PhysicsBody() = default;

	virtual PhysicsMotionType GetMotionType() const = 0;
	virtual unsigned int GetLayer() const = 0;
	virtual bool IsTrigger() const = 0;
	virtual void* GetUserData() const = 0;

	virtual PhysicsPose GetPose() const = 0;
	virtual void SetPose(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation) = 0;
	virtual void SetKinematicTarget(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation) = 0;

	virtual DirectX::XMFLOAT3 GetLinearVelocity() const = 0;
	virtual void SetLinearVelocity(const DirectX::XMFLOAT3& velocity) = 0;
	virtual DirectX::XMFLOAT3 GetAngularVelocity() const = 0;
	virtual void SetAngularVelocity(const DirectX::XMFLOAT3& velocity) = 0;

	virtual void AddForce(const DirectX::XMFLOAT3& force) = 0;
	virtual void AddImpulse(const DirectX::XMFLOAT3& impulse) = 0;
};
```

`Src/Physics/PhysicsWorld.h`: `PhysicsWorldOptions` unchanged, and

```cpp
class PhysicsWorld // abstract, not copyable
{
public:
	static std::unique_ptr<PhysicsWorld> Create(const PhysicsWorldOptions& options = {});
	virtual ~PhysicsWorld() = default;

	virtual void Update(float deltaTime, const std::function<void(float)>& onFixedStep = {}) = 0;
	virtual float GetInterpolationAlpha() const = 0;
	virtual void SetLayerCollision(unsigned int layerA, unsigned int layerB, bool enabled) = 0;

	virtual std::unique_ptr<PhysicsBody> CreateBody(const PhysicsBodyDescription& description) = 0;

	// Raycast, RaycastAll, SphereCast: signatures as today
	// OverlapSphere, OverlapBox: as today, but return std::vector<PhysicsBody*>
};
```

`Src/Scene/PhysicsComponent.h`

```cpp
class PhysicsComponent
{
public:
	PhysicsComponent(PhysicsWorld& world, SceneObject& owner, const PhysicsBodyDescription& description);

	static SceneObject* GetSceneObject(const PhysicsBody* body); // nullptr for nullptr and for bodies without user data

	PhysicsBody& GetBody();
	const PhysicsBody& GetBody() const;

	void Teleport(position, rotation);
	void StorePreviousPose();
	void ApplyToTransform(float alpha);
};

PhysicsComponent& SceneObject::AddPhysicsComponent(PhysicsWorld& world, PhysicsBodyDescription description);
PhysicsComponent* SceneObject::GetPhysicsComponent() const;
std::shared_ptr<const PhysicsShape> Primitive::GetPhysicsShape() const;
```

## Internal files, `Src/Physics/PhysX/`

`PhysXWorld`, `PhysXBody`, `PhysXFoundation` (today's `PhysicsFoundation`, renamed) and `PhysXConversions` for the shared helpers.

## Status

- [x] Implementation
- [x] Review, builds, physics test, visual check
- [x] Docs
