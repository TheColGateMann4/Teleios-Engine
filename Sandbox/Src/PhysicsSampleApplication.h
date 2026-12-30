#pragma once
#include "Application.h"
#include "Scene/Components/PhysicsComponent.h"

class PhysicsSampleApplication : public Application
{
public:
	using Application::Application;

protected:
	virtual void InitializeScene() override;
	virtual void OnFixedUpdate(float fixedDeltaTime) override;
	virtual void OnUpdate(float deltaTime) override;

private:
	enum class CheckResult
	{
		Waiting,
		Passed,
		Failed
	};

	enum CheckType
	{
		check_stack,
		check_bounce,
		check_friction,
		check_layer,
		check_trigger,
		check_kinematic,
		check_pyramid,
		check_count
	};

	struct BodySettings
	{
		PhysicsMotionType motionType = PhysicsMotionType::Dynamic;
		float mass = 1.0f;
		unsigned int layer = 0;
		float friction = 0.6f;
		float restitution = 0.0f;
	};

	struct StartPose
	{
		Entity entity;
		PhysicsPose pose;
	};

private: // scene creation
	// register a material and return its name
	std::string AddColored(const std::string& name, DirectX::XMFLOAT3 color, float roughness = 0.7f, float metalness = 0.0f);
	std::string AddTextured(const std::string& name, float roughness, float metalness = 0.0f);

	// gives the primitive a body shaped like its mesh
	Entity AddBody(Entity entity, const BodySettings& settings);

	void CreateFrontRow();
	void CreateStack();
	void CreateBounceBalls();
	void CreateRamp();
	void CreateCapsules();
	void CreateLayerDemo();
	void CreateTrigger();
	void CreatePusher();
	void CreateShotPool();

private: // interaction
	void Reset();
	void Shoot();
	void Push();
	std::optional<PhysicsRaycastHit> RaycastViewCenter() const;
	size_t CountBodiesInTrigger() const;

private: // checks
	void UpdateChecks();
	void Decide(CheckType check, float evaluationTime, bool passed);
	void DrawPanel();

private: // helpers
	PhysicsBody& GetBody(Entity entity) const;

private:
	// bodies which have no entity
	std::unique_ptr<PhysicsBody> m_triggerVolume;
	std::unique_ptr<PhysicsBody> m_shotShelf;

	std::vector<StartPose> m_startPoses;

	std::vector<Entity> m_stack;
	std::array<Entity, 3> m_bounceBalls = {};
	std::array<Entity, 3> m_slidingBoxes = {};
	std::array<Entity, 2> m_pyramids = {};
	std::array<Entity, 2> m_triggerBalls = {};
	Entity m_ghostBall;
	Entity m_landingBall;
	Entity m_pusher;
	Entity m_crate;

	std::vector<Entity> m_shotPool;
	size_t m_nextShot = 0;

	std::array<float, 3> m_bounceHeights = {};
	std::array<bool, 3> m_hasBounced = {};

	std::array<CheckResult, check_count> m_checks = {};
	float m_simulationTime = 0.0f; // since start or last reset
	unsigned int m_bodyCount = 0;
};
