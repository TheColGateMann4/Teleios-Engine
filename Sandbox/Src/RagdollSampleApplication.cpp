#include "RagdollSampleApplication.h"

#include "Animation/RagdollDescription.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Ragdolls.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/RagdollComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Systems/TransformSystem.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	constexpr const char* foxModel = "Assets/Models/glTF/Fox/glTF/Fox.gltf";
	constexpr const char* manModel = "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf";
	constexpr std::size_t markCount = 60;

	DirectX::XMFLOAT3 GetForward(const TransformComponent& transform)
	{
		DirectX::XMFLOAT3 forward;
		DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), transform.GetQuaternionRotation()));

		return forward;
	}

	std::string GetArgument(std::string_view commandLine, std::string_view argument)
	{
		const size_t found = commandLine.find(argument);

		if (found == std::string_view::npos)
			return {};

		const size_t begin = (std::min)(commandLine.find_first_not_of(' ', found + argument.size()), commandLine.size());
		const size_t end = (std::min)(commandLine.find(' ', begin), commandLine.size());

		return std::string(commandLine.substr(begin, end - begin));
	}
}

RagdollSampleApplication::RagdollSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_isAutomatic(commandLine.find("-auto") != std::string_view::npos),
	m_pictures(GetArgument(commandLine, "-pictures "))
{
	m_isAutomatic |= !m_pictures.empty();
}

std::string RagdollSampleApplication::GetReportDetails()
{
	return std::format("{} characters, {} falls, {} steps", m_characters.size(), m_falls, m_steps);
}

void RagdollSampleApplication::InitializeScene()
{
	EntityFactory::CreateCamera(graphics, scene, { 0.0f, 3.0f, -6.0f }, { 0.36f, 0.0f, 0.0f });
	EntityFactory::CreateDirectionalLight(scene, { 0.9f, 0.5f, 0.0f }, { 2.6f, 2.45f, 2.2f });

	SceneEnvironment& environment = scene.GetEnvironment();
	environment.sky.mode = SkyMode::Gradient;
	environment.ambientSky = { 0.3f, 0.36f, 0.46f };
	environment.ambientGround = { 0.14f, 0.13f, 0.11f };

	scene.AddMaterial("ragdollGround", Material::CreateColored(graphics, { 0.42f, 0.44f, 0.4f }, 0.9f, 0.0f));
	scene.AddMaterial("ragdollStep", Material::CreateColored(graphics, { 0.05f, 0.04f, 0.03f }, 0.95f, 0.0f));
	scene.AddMaterial("ragdollBlock", Material::CreateColored(graphics, { 0.5f, 0.3f, 0.2f }, 0.7f, 0.0f));

	// the ground and a low block, which bodies can lie across
	const auto addStatic = [&](const char* name, const char* material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position)
		{
			const Entity entity = EntityFactory::CreateCube(graphics, scene, material, size, position, EntityFactory::noRotation, name);

			PhysicsBodyDescription description;
			description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ size.x * 0.5f, size.y * 0.5f, size.z * 0.5f });
			description.motionType = PhysicsMotionType::Static;
			scene.AddPhysicsBody(entity, *physics, description);
		};

	addStatic("Ground", "ragdollGround", { 40.0f, 1.0f, 40.0f }, { 0.0f, -0.5f, 0.0f });
	addStatic("Block", "ragdollBlock", { 0.9f, 0.35f, 0.9f }, { 0.0f, 0.175f, 0.0f });

	AddCharacter(manModel, 1.0f, 3.6f, 2.0f, 1.0f, 0.0f, false);
	AddCharacter(foxModel, 0.01f, 2.4f, 1.7f, 0.8f, 0.0f, true);
	AddCharacter(manModel, 1.0f, 0.9f, 2.6f, 1.0f, 0.0f, false);
	AddCharacter(foxModel, 0.01f, 5.3f, 2.4f, 0.8f, 0.0f, true);

	CreateMarks();

	scene.SetAnimationEventHandler([this](const SceneAnimationEvent& event)
		{
			if (event.event.name == "footstep")
				MarkStep(event);
		});
}

void RagdollSampleApplication::AddCharacter(const char* model, float scale, float angle, float radius, float speed, float forward, bool isFox)
{
	const Entity entity = scene.AddModelFromFile(graphics, model, scale);

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);
	transform.SetPosition({ radius * std::sin(angle), 0.0f, radius * std::cos(angle) });
	transform.SetEulerRotation({ 0.0f, angle + DirectX::XM_PIDIV2 + forward, 0.0f });

	AnimatorComponent& animator = scene.GetRegistry().Get<AnimatorComponent>(entity);
	animator.Play(isFox ? animator.GetAnimations()->FindClip("Walk") : 0u);

	// records the poses from now on, so that a fall goes on with their movement
	Ragdolls::Add(scene, entity);

	m_characters.push_back({ entity, speed, forward, radius, 0.0f, isFox });
}

void RagdollSampleApplication::CreateMarks()
{
	// kept and moved, the oldest one first. Below the ground until they are used
	for (std::size_t i = 0; i < markCount; i++)
		m_marks.push_back(EntityFactory::CreateCube(graphics, scene, "ragdollStep", { 0.08f, 0.006f, 0.13f }, { 0.0f, -2.0f, 0.0f },
			EntityFactory::noRotation, "Footstep"));
}

void RagdollSampleApplication::MarkStep(const SceneAnimationEvent& event)
{
	const AnimatorComponent& animator = scene.GetRegistry().Get<AnimatorComponent>(event.entity);
	const std::uint32_t joint = animator.GetAnimations()->skeleton.FindJoint(event.event.text);

	if (joint == Joint::none)
		return;

	const TransformComponent& character = scene.GetRegistry().Get<TransformComponent>(event.entity);

	DirectX::XMFLOAT3 position;
	DirectX::XMStoreFloat3(&position, DirectX::XMVector3Transform(animator.GetModelMatrices()[joint].r[3], TransformSystem::CalculateWorldMatrix(scene.GetRegistry(), event.entity)));
	position.y = 0.003f;

	TransformComponent& mark = scene.GetRegistry().Get<TransformComponent>(m_marks[m_nextMark]);
	mark.SetPosition(position);
	mark.SetQuaternionRotation(character.GetQuaternionRotation());

	m_nextMark = (m_nextMark + 1) % m_marks.size();
	m_steps++;
}

void RagdollSampleApplication::Walk(Character& character, float deltaTime)
{
	if (Ragdolls::IsFalling(scene, character.entity) || Ragdolls::IsGettingUp(scene, character.entity))
		return;

	AnimatorComponent& animator = scene.GetRegistry().Get<AnimatorComponent>(character.entity);

	// a fox looks around before it walks on
	if (character.standing > 0.0f)
	{
		character.standing -= deltaTime;

		if (character.standing <= 0.0f)
			animator.Play("Walk", 0.4f);

		return;
	}

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(character.entity);

	DirectX::XMFLOAT3 position = transform.GetPosition();
	const DirectX::XMFLOAT3 front = GetForward(transform);

	const float distance = (std::max)(std::hypot(position.x, position.z), 0.1f);
	const float pull = std::clamp(character.radius - distance, -1.0f, 1.0f);

	// along its circle, and back to it from wherever it lay
	const float wantedX = position.z / distance + pull * position.x / distance;
	const float wantedZ = -position.x / distance + pull * position.z / distance;

	const float yaw = std::atan2(front.x, front.z);
	const float wanted = std::atan2(wantedX, wantedZ) + character.forward;
	const float turn = std::remainder(wanted - yaw, DirectX::XM_2PI);
	const float turned = yaw + std::clamp(turn, -2.5f * deltaTime, 2.5f * deltaTime);

	position.x += std::sin(turned - character.forward) * character.speed * deltaTime;
	position.z += std::cos(turned - character.forward) * character.speed * deltaTime;
	position.y = 0.0f;

	transform.SetPosition(position);
	transform.SetEulerRotation({ 0.0f, turned, 0.0f });
}

void RagdollSampleApplication::Push(Entity entity, DirectX::XMFLOAT3 point, DirectX::XMFLOAT3 direction)
{
	if (!Ragdolls::IsFalling(scene, entity))
	{
		// one which still gets up falls again from where it is
		Ragdolls::Start(scene, entity, *physics);
		m_falls++;
	}

	// as much as changes the speed of the whole character by a few metres per second
	float mass = 0.0f;

	for (const RagdollBody& body : scene.GetRegistry().Get<RagdollComponent>(entity).description->bodies)
		mass += body.mass;

	Ragdolls::AddImpulse(scene, entity, point, { direction.x * mass * 1.6f, (direction.y + 0.4f) * mass * 1.6f, direction.z * mass * 1.6f });
}

void RagdollSampleApplication::PushAimed(bool isPartOnly)
{
	const TransformComponent& camera = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera());
	const DirectX::XMFLOAT3 direction = GetForward(camera);

	const std::optional<Ragdolls::Hit> hit = Ragdolls::Raycast(scene, camera.GetPosition(), direction, 100.0f);

	if (!hit)
		return;

	if (!isPartOnly)
	{
		Push(hit->entity, hit->point, direction);
		return;
	}

	for (std::size_t i = 0; i < m_characters.size(); i++)
		if (m_characters[i].entity == hit->entity)
			PushPart(i);
}

void RagdollSampleApplication::PushCharacter(std::size_t character, DirectX::XMFLOAT3 direction)
{
	const Entity entity = m_characters[character].entity;

	DirectX::XMFLOAT3 point = scene.GetRegistry().Get<TransformComponent>(entity).GetPosition();
	point.y += m_characters[character].isFox ? 0.5f : 1.2f;

	Push(entity, point, direction);
}

void RagdollSampleApplication::PushPart(std::size_t character)
{
	const Entity entity = m_characters[character].entity;

	if (Ragdolls::IsFalling(scene, entity) || Ragdolls::IsGettingUp(scene, entity))
		return;

	// an arm of the man, the head of a fox
	const char* joint = m_characters[character].isFox ? "b_Neck_04" : "Skeleton_arm_joint_L__4_";

	Ragdolls::Start(scene, entity, *physics, { .joint = joint });

	const DirectX::XMFLOAT3 front = GetForward(scene.GetRegistry().Get<TransformComponent>(entity));
	DirectX::XMFLOAT3 point = scene.GetRegistry().Get<TransformComponent>(entity).GetPosition();
	point.y += m_characters[character].isFox ? 0.6f : 1.3f;

	Ragdolls::AddImpulse(scene, entity, point, { -front.x * 5.0f, 3.0f, -front.z * 5.0f });
}

void RagdollSampleApplication::GetAllUp()
{
	for (Character& character : m_characters)
	{
		if (!Ragdolls::IsFalling(scene, character.entity))
			continue;

		Ragdolls::GetUp(scene, character.entity, *physics, { character.isFox ? "Survey" : "", 0.7f });

		if (character.isFox)
			character.standing = 2.0f;
	}
}

void RagdollSampleApplication::RunScript(float deltaTime)
{
	m_time += deltaTime;

	const auto at = [&](int phase, float when)
		{
			if (m_phase != phase || m_time < when)
				return false;

			m_phase++;

			return true;
		};

	const auto picture = [&](const char* name)
		{
			if (m_pictures.empty())
				return;

			graphics.GetRenderer().GetImguiLayer().ToggleVisibility(false);
			graphics.RequestScreenshot(m_pictures + name + ".png");
		};

	if (at(0, 2.0f))
		picture("walking");

	if (at(1, 2.5f))
	{
		PushCharacter(0, { 0.6f, 0.0f, -0.5f });
		PushCharacter(1, { -0.7f, 0.1f, 0.0f });
		PushPart(2);
	}

	if (at(2, 2.85f))
		picture("falling");

	if (at(3, 6.5f))
		picture("lying");

	if (at(4, 7.0f))
	{
		GetAllUp();

		if (Ragdolls::IsFalling(scene, m_characters[2].entity))
			Ragdolls::GetUp(scene, m_characters[2].entity, *physics, {});
	}

	if (at(5, 7.35f))
		picture("getting-up");

	if (at(6, 10.5f))
		picture("again-walking");

	if (at(7, 11.0f))
	{
		if (!m_pictures.empty())
			RequestExit(EXIT_SUCCESS);

		m_phase = 0;
		m_time = 0.0f;
	}
}

void RagdollSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	// the middle of the view, which the keys aim with
	const ImVec2 middle = { ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f };
	ImGui::GetForegroundDrawList()->AddCircle(middle, 5.0f, IM_COL32(255, 255, 255, 200), 12, 1.5f);

	ImGui::SetNextWindowPos({ 10.0f, 10.0f }, ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Ragdolls", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted("Click or F: push the character in the middle\nH: only its arm or head\nG: get up");
		ImGui::Checkbox("Automatic", &m_isAutomatic);

		if (ImGui::Button("Get up"))
			GetAllUp();

		int falling = 0;
		int resting = 0;

		for (const Character& character : m_characters)
		{
			falling += Ragdolls::IsFalling(scene, character.entity) ? 1 : 0;
			resting += Ragdolls::IsAtRest(scene, character.entity) ? 1 : 0;
		}

		ImGui::Text("Falling %d, asleep %d, steps %u", falling, resting, m_steps);
	}

	ImGui::End();
}

void RagdollSampleApplication::OnUpdate(float deltaTime)
{
	for (Character& character : m_characters)
		Walk(character, deltaTime);

	const bool isClick = window.GetCursorLocked() && window.input.GetKeyDown(VK_LBUTTON);

	if (isClick || window.input.GetKeyDown(KEY_F))
		PushAimed(false);

	if (window.input.GetKeyDown(KEY_H))
		PushAimed(true);

	if (window.input.GetKeyDown(KEY_G))
		GetAllUp();

	if (m_isAutomatic)
		RunScript(deltaTime);

	// not over the pictures
	if (m_pictures.empty())
		DrawPanel();
}
