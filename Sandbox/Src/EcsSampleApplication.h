#pragma once
#include "Application.h"

// the sample's own components, engine and game components are added to entities the same way
struct SpinComponent
{
	float speed = 1.0f; // radians per second
	float angle = 0.0f;
};

struct BobComponent
{
	DirectX::XMFLOAT3 origin = {};
	float amplitude = 0.5f;
	float speed = 2.0f;
	float time = 0.0f;
};

struct LifetimeComponent
{
	float remaining = 4.0f; // seconds
};

// tags
struct SpawnedComponent {}; // created while the sample was running
struct StressComponent {}; // created by the mass creation test

class EcsSampleApplication : public Application
{
public:
	using Application::Application;

protected:
	virtual void InitializeScene() override;
	virtual void OnFixedUpdate(float fixedDeltaTime) override;
	virtual void OnUpdate(float deltaTime) override;
	virtual void OnLateUpdate(float deltaTime) override;

private:
	enum class CheckResult
	{
		Waiting,
		Passed,
		Failed
	};

	enum CheckType
	{
		check_handle,
		check_components,
		check_children,
		check_transform,
		check_body,
		check_stages,
		check_massCreation,
		check_count
	};

	// order in which parts of the frame ran, zero when a part did not run
	struct StageOrder
	{
		unsigned int fixedSystem = 0;
		unsigned int fixedHook = 0;
		unsigned int normalSystem = 0;
		unsigned int updateHook = 0;
		unsigned int lateSystem = 0;
		unsigned int lateHook = 0;
	};

private: // scene creation
	void CreateMaterials();
	void CreateSolarSystem();
	void CreateBobbingCubes();
	void AddSystems();

private: // systems
	void UpdateLifetimes(Scene& targetScene, float deltaTime);
	void UpdateFountain(float deltaTime);
	void UpdateSpin(Scene& targetScene, float deltaTime);
	void UpdateBob(Scene& targetScene, float deltaTime);

private: // interaction
	void HandleKeys();
	void AddLight();
	void RemoveNewestLight();
	void AddCamera();
	void DestroySpawned();

private: // checks
	void RunImmediateChecks();
	void BeginDeferredChecks();
	void FinishDeferredChecks();
	void StartMassCreation();
	void UpdateMassCreation(float deltaTime);
	void SetCheck(CheckType check, bool passed);
	void DrawPanel();

private:
	bool m_fountainEnabled = true;
	float m_fountainTime = 0.0f;
	unsigned int m_fountainCount = 0;
	unsigned int m_addedLightCount = 0;
	unsigned int m_addedCameraCount = 0;

	std::array<CheckResult, check_count> m_checks = {};

	// deferred checks, entities are created in the first frame and verified in the second
	unsigned int m_frameCount = 0;
	Entity m_checkParent;
	Entity m_checkChild;
	Entity m_checkFollowParent;
	Entity m_checkFollowChild;
	Entity m_checkBody;
	bool m_childrenMarked = false;
	bool m_bodyFound = false;

	// mass creation
	bool m_massCreationRunning = false;
	bool m_massCreationDestroyed = false;
	float m_massCreationTime = 0.0f;
	size_t m_entityCountBefore = 0;

	StageOrder m_stageOrder;
	unsigned int m_stageSequence = 0;
};
