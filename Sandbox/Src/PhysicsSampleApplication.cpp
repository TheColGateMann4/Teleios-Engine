#include "PhysicsSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Systems/PhysicsSystem.h"
#include "Physics/PhysicsShape.h"
#include "Macros/ErrorMacros.h"

#include <imgui.h>

namespace
{
	constexpr unsigned int sceneryLayer = 4;
	constexpr unsigned int platformLayer = 1;
	constexpr unsigned int ghostLayer = 2;

	constexpr float ballRadius = 0.4f;
	constexpr float stackBoxSize = 0.8f;
	constexpr float pyramidHalfHeight = 0.7f;

	const DirectX::XMFLOAT3 triggerCenter = { -4.5f, 0.85f, -0.5f };
	const DirectX::XMFLOAT3 triggerHalfExtents = { 1.0f, 0.75f, 1.0f };

	const DirectX::XMFLOAT3 pusherStart = { 2.2f, 0.45f, -2.0f };
	const DirectX::XMFLOAT3 crateStart = { 3.4f, 0.4f, -2.0f };

	DirectX::XMFLOAT4 Rotation(float pitch, float yaw, float roll)
	{
		DirectX::XMFLOAT4 result;
		DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionRotationRollPitchYaw(DirectX::XMConvertToRadians(pitch), DirectX::XMConvertToRadians(yaw), DirectX::XMConvertToRadians(roll)));

		return result;
	}

	float Length(const DirectX::XMFLOAT3& value)
	{
		return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
	}

	// y component of the local up axis, 1 when the object stands straight
	float GetUprightness(const DirectX::XMFLOAT4& rotation)
	{
		return 1.0f - 2.0f * (rotation.x * rotation.x + rotation.z * rotation.z);
	}
}

void PhysicsSampleApplication::InitializeScene()
{
	// yaw and pitch of the camera start at zero, so it must not be rotated here
	EntityFactory::CreateCamera(graphics, scene, { 0.0f, 6.0f, -13.0f });
	EntityFactory::CreatePointLight(graphics, scene, { -3.0f, 9.0f, -8.0f }, { 110.0f, 103.0f, 95.0f });

	physics->SetLayerCollision(platformLayer, ghostLayer, false);

	// ground
	AddBody(EntityFactory::CreateCube(graphics, scene, AddColored("ground", { 0.42f, 0.44f, 0.48f }, 0.85f), DirectX::XMFLOAT3{ 44.0f, 1.0f, 30.0f }, DirectX::XMFLOAT3{ 0.0f, -0.5f, 5.0f }, EntityFactory::noRotation, "Ground"),
		{ .motionType = PhysicsMotionType::Static, .layer = sceneryLayer });

	CreateFrontRow();
	CreateStack();
	CreateBounceBalls();
	CreateRamp();
	CreateCapsules();
	CreateLayerDemo();
	CreateTrigger();
	CreatePusher();
	CreateShotPool();
}

std::string PhysicsSampleApplication::AddColored(const std::string& name, DirectX::XMFLOAT3 color, float roughness, float metalness)
{
	scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness));

	return name;
}

std::string PhysicsSampleApplication::AddTextured(const std::string& name, float roughness, float metalness)
{
	scene.AddMaterial(name, Material::CreateTextured(graphics, "Assets/Images/brickwall.jpg", roughness, metalness));

	return name;
}

Entity PhysicsSampleApplication::AddBody(Entity entity, const BodySettings& settings)
{
	const PrimitiveComponent& primitive = scene.GetRegistry().Get<PrimitiveComponent>(entity);

	PhysicsBodyDescription description;
	description.shape = PrimitiveMesh::GetPhysicsShape(primitive.description);
	description.motionType = settings.motionType;
	description.mass = settings.mass;
	description.layer = settings.layer;
	description.friction = settings.friction;
	description.restitution = settings.restitution;

	const PhysicsComponent& component = scene.AddPhysicsBody(entity, *physics, description);
	m_bodyCount++;

	if (settings.motionType != PhysicsMotionType::Static)
		m_startPoses.push_back({ entity, component.body->GetPose() });

	return entity;
}

void PhysicsSampleApplication::CreateFrontRow()
{
	const DirectX::XMFLOAT3 cubeSize = { 1.4f, 1.4f, 1.4f };
	const DirectX::XMFLOAT3 pyramidSize = { 1.6f, 2.0f * pyramidHalfHeight, 1.6f };
	constexpr float z = -5.0f;

	AddBody(EntityFactory::CreateCube(graphics, scene, AddColored("redCube", { 0.8f, 0.1f, 0.08f }, 0.85f), cubeSize, DirectX::XMFLOAT3{ -6.0f, 1.4f, z }, Rotation(0.0f, -30.0f, 0.0f), "Colored cube"), {});
	AddBody(EntityFactory::CreateCube(graphics, scene, AddTextured("brickCube", 0.75f), cubeSize, DirectX::XMFLOAT3{ -3.6f, 1.4f, z }, Rotation(0.0f, -30.0f, 0.0f), "Textured cube"), {});
	AddBody(EntityFactory::CreateSphere(graphics, scene, AddColored("goldSphere", { 1.0f, 0.72f, 0.25f }, 0.4f, 0.6f), 1.4f, DirectX::XMFLOAT3{ -1.2f, 1.4f, z }, EntityFactory::noRotation, "Colored sphere"), {});
	AddBody(EntityFactory::CreateSphere(graphics, scene, AddTextured("brickSphere", 0.6f), 1.4f, DirectX::XMFLOAT3{ 1.2f, 1.4f, z }, EntityFactory::noRotation, "Textured sphere"), {});
	m_pyramids[0] = AddBody(EntityFactory::CreatePyramid(graphics, scene, AddColored("greenPyramid", { 0.12f, 0.65f, 0.2f }, 0.45f), pyramidSize, DirectX::XMFLOAT3{ 3.6f, 3.0f, z }, Rotation(0.0f, 30.0f, 0.0f), "Colored pyramid"), {});
	m_pyramids[1] = AddBody(EntityFactory::CreatePyramid(graphics, scene, AddTextured("brickPyramid", 0.8f), pyramidSize, DirectX::XMFLOAT3{ 6.0f, 2.0f, z }, Rotation(0.0f, 30.0f, 0.0f), "Textured pyramid"), {});
}

void PhysicsSampleApplication::CreateStack()
{
	const std::string materials[] = { AddColored("stackBlue", { 0.1f, 0.3f, 0.8f }), AddColored("stackWhite", { 0.75f, 0.75f, 0.72f }) };
	const DirectX::XMFLOAT3 size = { stackBoxSize, stackBoxSize, stackBoxSize };

	constexpr unsigned int rowCount = 4;

	for (unsigned int row = 0; row < rowCount; row++)
		for (unsigned int column = 0; column < rowCount - row; column++)
		{
			const float x = (float(column) - float(rowCount - row - 1) * 0.5f) * (stackBoxSize + 0.05f);
			const float y = stackBoxSize * (float(row) + 0.5f) + 0.005f * float(row + 1);

			m_stack.push_back(AddBody(EntityFactory::CreateCube(graphics, scene, materials[(row + column) % 2], size, DirectX::XMFLOAT3{ x, y, 1.5f }, EntityFactory::noRotation, "Stacked box"), {}));
		}
}

void PhysicsSampleApplication::CreateBounceBalls()
{
	const float restitutions[] = { 0.0f, 0.5f, 0.9f };
	const DirectX::XMFLOAT3 colors[] = { { 0.5f, 0.05f, 0.5f }, { 0.9f, 0.4f, 0.02f }, { 0.05f, 0.75f, 0.75f } };

	for (size_t i = 0; i < m_bounceBalls.size(); i++)
		m_bounceBalls[i] = AddBody(EntityFactory::CreateSphere(graphics, scene, AddColored("bounce" + std::to_string(i), colors[i], 0.4f), 2.0f * ballRadius, DirectX::XMFLOAT3{ 3.2f + 1.2f * float(i), 5.0f, 1.5f }, EntityFactory::noRotation, "Bouncing ball " + std::to_string(i + 1)),
			{ .restitution = restitutions[i] });
}

void PhysicsSampleApplication::CreateRamp()
{
	const DirectX::XMFLOAT3 center = { -9.0f, 1.55f, 4.5f };
	const DirectX::XMFLOAT4 rotation = Rotation(-22.0f, 0.0f, 0.0f); // lower end is towards the camera

	AddBody(EntityFactory::CreateCube(graphics, scene, AddColored("ramp", { 0.35f, 0.22f, 0.12f }, 0.6f), DirectX::XMFLOAT3{ 4.5f, 0.3f, 7.0f }, center, rotation, "Ramp"),
		{ .motionType = PhysicsMotionType::Static, .layer = sceneryLayer, .friction = 0.2f });

	const float frictions[] = { 0.05f, 0.25f, 0.7f };
	const DirectX::XMFLOAT3 colors[] = { { 0.85f, 0.85f, 0.1f }, { 0.9f, 0.45f, 0.1f }, { 0.75f, 0.08f, 0.1f } };

	for (size_t i = 0; i < m_slidingBoxes.size(); i++)
	{
		const DirectX::XMVECTOR local = DirectX::XMVectorSet(1.4f * (float(i) - 1.0f), 0.15f + 0.36f, 2.5f, 0.0f);

		DirectX::XMFLOAT3 position;
		DirectX::XMStoreFloat3(&position, DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&center), DirectX::XMVector3Rotate(local, DirectX::XMLoadFloat4(&rotation))));

		m_slidingBoxes[i] = AddBody(EntityFactory::CreateCube(graphics, scene, AddColored("friction" + std::to_string(i), colors[i], 0.6f), DirectX::XMFLOAT3{ 0.7f, 0.7f, 0.7f }, position, rotation, "Sliding box " + std::to_string(i + 1)),
			{ .friction = frictions[i] });
	}
}

void PhysicsSampleApplication::CreateCapsules()
{
	const std::string material = AddColored("capsule", { 0.85f, 0.25f, 0.45f }, 0.35f);

	for (unsigned int i = 0; i < 4; i++)
		AddBody(EntityFactory::CreateCapsule(graphics, scene, material, 0.7f, 1.8f, DirectX::XMFLOAT3{ 1.5f + 2.3f * float(i), 3.0f + 1.0f * float(i), 6.5f }, Rotation(20.0f + 25.0f * float(i), 40.0f * float(i), 35.0f + 30.0f * float(i)), "Capsule"), {});
}

void PhysicsSampleApplication::CreateLayerDemo()
{
	AddBody(EntityFactory::CreateCube(graphics, scene, AddColored("platform", { 0.2f, 0.55f, 0.6f }, 0.5f), DirectX::XMFLOAT3{ 3.2f, 0.25f, 2.0f }, DirectX::XMFLOAT3{ 8.5f, 2.8f, 2.0f }, EntityFactory::noRotation, "Platform"),
		{ .motionType = PhysicsMotionType::Static, .layer = platformLayer });

	m_ghostBall = AddBody(EntityFactory::CreateSphere(graphics, scene, AddColored("ghostBall", { 0.9f, 0.9f, 0.95f }, 0.3f, 0.1f), 2.0f * ballRadius, DirectX::XMFLOAT3{ 7.7f, 4.8f, 2.0f }, EntityFactory::noRotation, "Ball passing through"),
		{ .layer = ghostLayer });

	m_landingBall = AddBody(EntityFactory::CreateSphere(graphics, scene, AddColored("landingBall", { 0.1f, 0.2f, 0.85f }, 0.5f), 2.0f * ballRadius, DirectX::XMFLOAT3{ 9.3f, 4.8f, 2.0f }, EntityFactory::noRotation, "Landing ball"), {});
}

void PhysicsSampleApplication::CreateTrigger()
{
	// volume itself is invisible, a flat quad marks it on the ground
	PhysicsBodyDescription description;
	description.motionType = PhysicsMotionType::Static;
	description.shape = std::make_shared<PhysicsBoxShape>(triggerHalfExtents);
	description.position = triggerCenter;
	description.layer = sceneryLayer;
	description.isTrigger = true;

	m_triggerVolume = physics->CreateBody(description);
	m_bodyCount++;

	EntityFactory::CreateQuad(graphics, scene, AddColored("triggerMarker", { 0.95f, 0.8f, 0.05f }, 0.9f), DirectX::XMFLOAT2{ 2.0f * triggerHalfExtents.x, 2.0f * triggerHalfExtents.z }, DirectX::XMFLOAT3{ triggerCenter.x, 0.01f, triggerCenter.z }, EntityFactory::noRotation, "Trigger marker");

	const std::string material = AddColored("triggerBall", { 0.3f, 0.8f, 0.15f }, 0.5f);

	for (size_t i = 0; i < m_triggerBalls.size(); i++)
		m_triggerBalls[i] = AddBody(EntityFactory::CreateSphere(graphics, scene, material, 0.7f, DirectX::XMFLOAT3{ triggerCenter.x - 0.45f + 0.9f * float(i), 2.5f + float(i), triggerCenter.z }, EntityFactory::noRotation, "Trigger ball"), {});
}

void PhysicsSampleApplication::CreatePusher()
{
	m_pusher = AddBody(EntityFactory::CreateCube(graphics, scene, AddColored("pusher", { 0.9f, 0.55f, 0.05f }, 0.4f, 0.2f), DirectX::XMFLOAT3{ 0.5f, 0.9f, 1.2f }, pusherStart, EntityFactory::noRotation, "Kinematic pusher"),
		{ .motionType = PhysicsMotionType::Kinematic });

	m_crate = AddBody(EntityFactory::CreateCube(graphics, scene, AddTextured("brickCrate", 0.8f), DirectX::XMFLOAT3{ 0.8f, 0.8f, 0.8f }, crateStart, EntityFactory::noRotation, "Pushed crate"), {});
}

void PhysicsSampleApplication::CreateShotPool()
{
	// shot balls are recycled, so their number stays limited. They wait on a shelf behind the camera
	PhysicsBodyDescription shelf;
	shelf.motionType = PhysicsMotionType::Static;
	shelf.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 12.0f, 0.25f, 2.0f });
	shelf.position = { 0.0f, -0.25f, -40.0f };
	shelf.layer = sceneryLayer;

	m_shotShelf = physics->CreateBody(shelf);
	m_bodyCount++;

	const std::string material = AddColored("shotBall", { 0.95f, 0.15f, 0.1f }, 0.3f, 0.6f);

	for (unsigned int i = 0; i < 16; i++)
		m_shotPool.push_back(AddBody(EntityFactory::CreateSphere(graphics, scene, material, 0.6f, DirectX::XMFLOAT3{ -10.5f + 1.4f * float(i), 0.3f, -40.0f }, EntityFactory::noRotation, "Shot ball"), {}));
}

void PhysicsSampleApplication::OnFixedUpdate(float fixedDeltaTime)
{
	// state seen here is the result of all previous steps
	UpdateChecks();

	m_simulationTime += fixedDeltaTime;

	// pusher goes 3 metres and back every 6 seconds
	const float travel = 1.5f * (1.0f - std::cos(DirectX::XM_2PI * m_simulationTime / 6.0f));

	GetBody(m_pusher).SetKinematicTarget({ pusherStart.x + travel, pusherStart.y, pusherStart.z }, EntityFactory::noRotation);
}

void PhysicsSampleApplication::OnUpdate(float deltaTime)
{
	if (window.input.GetKeyDown(KEY_F))
		Shoot();

	if (window.input.GetKeyDown(KEY_R))
		Reset();

	if (window.input.GetKeyDown(KEY_G))
		Push();

	DrawPanel();
}

void PhysicsSampleApplication::Reset()
{
	for (const StartPose& startPose : m_startPoses)
		PhysicsSystem::Teleport(scene.GetRegistry(), startPose.entity, startPose.pose.position, startPose.pose.rotation);

	m_simulationTime = 0.0f;
	m_bounceHeights = {};
	m_hasBounced = {};
	m_checks = {};
}

void PhysicsSampleApplication::Shoot()
{
	const TransformComponent& camera = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera());
	const DirectX::XMVECTOR forward = DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), camera.GetQuaternionRotation());
	const DirectX::XMFLOAT3 cameraPosition = camera.GetPosition();

	DirectX::XMFLOAT3 position;
	DirectX::XMStoreFloat3(&position, DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&cameraPosition), forward));

	DirectX::XMFLOAT3 impulse;
	DirectX::XMStoreFloat3(&impulse, DirectX::XMVectorScale(forward, 20.0f));

	const Entity ball = m_shotPool[m_nextShot];
	m_nextShot = (m_nextShot + 1) % m_shotPool.size();

	// a ball can be destroyed from outside of this sample
	if (!scene.IsAlive(ball))
		return;

	PhysicsSystem::Teleport(scene.GetRegistry(), ball, position, EntityFactory::noRotation);
	GetBody(ball).AddImpulse(impulse);
}

void PhysicsSampleApplication::Push()
{
	const std::optional<PhysicsRaycastHit> hit = RaycastViewCenter();

	if (!hit)
		return;

	const Entity entity = Entity::FromUserData(hit->body->GetUserData());

	if (!scene.IsAlive(entity) || hit->body->GetMotionType() != PhysicsMotionType::Dynamic)
		return;

	const TransformComponent& camera = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera());
	const DirectX::XMVECTOR forward = DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), camera.GetQuaternionRotation());

	DirectX::XMFLOAT3 impulse;
	DirectX::XMStoreFloat3(&impulse, DirectX::XMVectorScale(forward, 6.0f));

	hit->body->AddImpulse(impulse);
}

std::optional<PhysicsRaycastHit> PhysicsSampleApplication::RaycastViewCenter() const
{
	const TransformComponent& camera = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera());

	DirectX::XMFLOAT3 direction;
	DirectX::XMStoreFloat3(&direction, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), camera.GetQuaternionRotation()));

	return physics->Raycast(camera.GetPosition(), direction, 200.0f);
}

size_t PhysicsSampleApplication::CountBodiesInTrigger() const
{
	PhysicsQueryFilter filter;
	filter.layerMask = ~(1u << sceneryLayer);

	return physics->OverlapBox(triggerCenter, triggerHalfExtents, EntityFactory::noRotation, filter).size();
}

void PhysicsSampleApplication::UpdateChecks()
{
	const auto pose = [this](Entity entity) { return GetBody(entity).GetPose(); };
	const auto isResting = [this](Entity entity) { return Length(GetBody(entity).GetLinearVelocity()) < 0.05f && Length(GetBody(entity).GetAngularVelocity()) < 0.1f; };

	// highest point reached after the first impact with the ground
	for (size_t i = 0; i < m_bounceBalls.size(); i++)
	{
		const float height = pose(m_bounceBalls[i]).position.y - ballRadius;

		if (height < 0.25f && m_simulationTime > 0.0f)
			m_hasBounced[i] = true;
		else if (m_hasBounced[i])
			m_bounceHeights[i] = std::max(m_bounceHeights[i], height);
	}

	{
		bool settled = true;

		for (const Entity box : m_stack)
			settled = settled && isResting(box) && GetUprightness(pose(box).rotation) > 0.98f;

		Decide(check_stack, 5.0f, settled && pose(m_stack.back()).position.y > 3.5f * stackBoxSize - 0.1f);
	}

	Decide(check_bounce, 3.5f, m_hasBounced[0] && m_hasBounced[1] && m_hasBounced[2] && m_bounceHeights[0] + 0.1f < m_bounceHeights[1] && m_bounceHeights[1] + 0.1f < m_bounceHeights[2]);

	{
		std::array<float, 3> distances = {};

		for (size_t i = 0; i < m_slidingBoxes.size(); i++)
			for (const StartPose& startPose : m_startPoses)
				if (startPose.entity == m_slidingBoxes[i])
				{
					const DirectX::XMFLOAT3 position = pose(m_slidingBoxes[i]).position;

					distances[i] = Length({ position.x - startPose.pose.position.x, position.y - startPose.pose.position.y, position.z - startPose.pose.position.z });
				}

		Decide(check_friction, 1.5f, distances[0] > distances[1] + 0.2f && distances[1] > distances[2] + 0.2f);
	}

	Decide(check_layer, 3.5f, pose(m_ghostBall).position.y < 1.0f && pose(m_landingBall).position.y > 3.0f && isResting(m_landingBall));

	{
		bool insideAndResting = true;

		for (const Entity ball : m_triggerBalls)
			insideAndResting = insideAndResting && std::abs(pose(ball).position.y - 0.35f) < 0.05f;

		Decide(check_trigger, 3.5f, insideAndResting && CountBodiesInTrigger() >= m_triggerBalls.size());
	}

	Decide(check_kinematic, 3.5f, pose(m_crate).position.x - crateStart.x > 1.0f);

	{
		bool resting = true;

		for (const Entity pyramid : m_pyramids)
			resting = resting && std::abs(pose(pyramid).position.y - pyramidHalfHeight) < 0.05f && isResting(pyramid) && GetUprightness(pose(pyramid).rotation) > 0.99f;

		Decide(check_pyramid, 4.0f, resting);
	}
}

void PhysicsSampleApplication::Decide(CheckType check, float evaluationTime, bool passed)
{
	// results are latched, so shooting things afterwards does not change them
	if (m_checks[check] == CheckResult::Waiting && m_simulationTime >= evaluationTime)
		m_checks[check] = passed ? CheckResult::Passed : CheckResult::Failed;
}

void PhysicsSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 470.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(460.0f, 360.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Physics sample"))
	{
		ImGui::Text("F - shoot a ball    G - push the object in view");
		ImGui::Text("R - reset           Esc - mouse look");
		ImGui::Text("W S A E Space Ctrl Shift - move the camera");
		ImGui::Separator();

		ImGui::Text("Bodies: %u", m_bodyCount);

		const std::optional<PhysicsRaycastHit> hit = RaycastViewCenter();
		const Entity entity = hit ? Entity::FromUserData(hit->body->GetUserData()) : Entity{};

		if (scene.IsAlive(entity))
			ImGui::Text("In view: %s, %.2f m", scene.GetDisplayName(entity).c_str(), hit->distance);
		else
			ImGui::Text("In view: nothing");

		ImGui::Text("Bodies in trigger: %zu", CountBodiesInTrigger());
		ImGui::Text("Bounce heights: %.2f / %.2f / %.2f m", m_bounceHeights[0], m_bounceHeights[1], m_bounceHeights[2]);
		ImGui::Separator();

		static constexpr const char* checkNames[check_count] =
		{
			"Box pyramid settled and upright",
			"Bounce heights ordered by restitution",
			"Slide distances ordered by friction",
			"Layer ball fell through, other one rests",
			"Trigger does not block",
			"Kinematic pusher moved the crate",
			"Dropped pyramids rest on the ground"
		};

		for (size_t i = 0; i < m_checks.size(); i++)
		{
			if (m_checks[i] == CheckResult::Waiting)
				ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.8f, 1.0f), "waiting  %s", checkNames[i]);
			else if (m_checks[i] == CheckResult::Passed)
				ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "PASS     %s", checkNames[i]);
			else
				ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "FAIL     %s", checkNames[i]);
		}
	}

	ImGui::End();
}

PhysicsBody& PhysicsSampleApplication::GetBody(Entity entity) const
{
	return *scene.GetRegistry().Get<PhysicsComponent>(entity).body;
}
