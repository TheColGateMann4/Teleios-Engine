#include "PlaygroundSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "PlaygroundLayers.h"

#include <imgui.h>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	constexpr XMFLOAT3 characterStart = { 0.0f, 0.92f, 0.0f };
	constexpr float enterDistance = 3.5f;
	constexpr float mouseSensitivity = 0.003f;
	constexpr float walkCameraDistance = 6.0f;
	constexpr float vehicleCameraDistance = 9.0f;
	constexpr float cameraRadius = 0.25f;

	float Approach(float rate, float deltaTime)
	{
		return 1.0f - std::exp(-rate * deltaTime);
	}

	float GetYaw(const XMFLOAT4& rotation)
	{
		XMFLOAT3 forward;
		DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), DirectX::XMLoadFloat4(&rotation)));

		return std::atan2(forward.x, forward.z);
	}

	XMFLOAT3 Offset(const PhysicsPose& pose, const XMFLOAT3& local)
	{
		XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&pose.position),
			DirectX::XMVector3Rotate(DirectX::XMLoadFloat3(&local), DirectX::XMLoadFloat4(&pose.rotation))));

		return result;
	}
}

PlaygroundSampleApplication::PlaygroundSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine)
	:
	Application(width, height, name),
	m_isDemo((" " + std::string(commandLine) + " ").find(" -demo ") != std::string::npos)
{

}

std::string PlaygroundSampleApplication::GetReportDetails()
{
	return m_demo ? m_demo->GetSummary() : "playground";
}

void PlaygroundSampleApplication::InitializeScene()
{
	// before there is any body: this solver holds the chain with its heavy end
	{
		PhysicsWorldOptions options;
		options.SetSolver(PhysicsSolver::TemporalGaussSeidel);

		physics = PhysicsWorld::Create(options);
	}

	{
		const Entity camera = EntityFactory::CreateCamera(graphics, scene, { 0.0f, 3.0f, -6.0f });

		// the camera follows the character, the free camera of the engine would move it too
		scene.GetRegistry().Remove<FreeCameraComponent>(camera);
	}

	EntityFactory::CreateDirectionalLight(scene, { 0.85f, -0.55f, 0.0f }, { 2.4f, 2.25f, 2.0f });

	// a clear day, with light from the sky on what the sun doesn't reach
	{
		SceneEnvironment& environment = scene.GetEnvironment();
		environment.sky.mode = SkyMode::Gradient;
		environment.ambientSky = { 0.42f, 0.5f, 0.66f };
		environment.ambientGround = { 0.26f, 0.23f, 0.19f };

		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.toneMapping = ToneMapping::Neutral;
		postProcess.ambientOcclusion.enabled = true;
		postProcess.ambientOcclusion.radius = 1.0f;
	}

	m_course = std::make_unique<PlaygroundCourse>(*physics);
	m_character = std::make_unique<PlayerCharacter>(*physics, characterStart);
	m_vehicle = std::make_unique<Vehicle>(*physics, PlaygroundCourse::vehicleStart, 0.0f);

	if (m_isDemo)
		m_demo = std::make_unique<PlaygroundDemo>(*m_course, *m_character, *m_vehicle);

	physics->SetContactHandler([this](const PhysicsContactEvent& event) { OnContact(event); });

	CreateCourseEntities();
	CreateCharacterEntities();
	CreateVehicleEntities();
}

std::string PlaygroundSampleApplication::AddColored(const std::string& name, DirectX::XMFLOAT3 color, float roughness, float metalness)
{
	scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness));

	return name;
}

PlaygroundSampleApplication::Attachment PlaygroundSampleApplication::CreateAttachment(const PrimitiveDescription& description, const std::string& material, DirectX::XMFLOAT3 position, std::string name)
{
	Attachment attachment;
	attachment.position = position;
	attachment.entity = EntityFactory::CreatePrimitive(graphics, scene, material, description, position, EntityFactory::noRotation, std::move(name));

	return attachment;
}

void PlaygroundSampleApplication::Place(const Attachment& attachment, const PhysicsPose& parent)
{
	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(attachment.entity);

	transform.SetPosition(Offset(parent, attachment.position));
	transform.SetQuaternionRotation(DirectX::XMQuaternionMultiply(DirectX::XMLoadFloat4(&attachment.rotation), DirectX::XMLoadFloat4(&parent.rotation)));
}

void PlaygroundSampleApplication::CreateCourseEntities()
{
	struct ColorSetup
	{
		XMFLOAT3 color;
		float roughness;
		float metalness;
	};

	// in the order of CourseColor
	constexpr std::array<ColorSetup, static_cast<size_t>(CourseColor::Count)> colors = { {
		{ { 0.30f, 0.34f, 0.30f }, 0.95f, 0.0f },
		{ { 0.20f, 0.42f, 0.62f }, 0.75f, 0.0f },
		{ { 0.68f, 0.22f, 0.16f }, 0.75f, 0.0f },
		{ { 0.70f, 0.52f, 0.24f }, 0.8f, 0.0f },
		{ { 0.62f, 0.60f, 0.55f }, 0.9f, 0.0f },
		{ { 0.34f, 0.17f, 0.07f }, 0.55f, 0.0f },
		{ { 0.60f, 0.36f, 0.12f }, 0.7f, 0.0f },
		{ { 0.16f, 0.16f, 0.19f }, 0.5f, 0.3f },
		{ { 0.55f, 0.57f, 0.60f }, 0.35f, 0.8f },
		{ { 0.75f, 0.10f, 0.08f }, 0.35f, 0.3f },
		{ { 0.20f, 0.55f, 0.28f }, 0.7f, 0.0f },
		{ { 0.85f, 0.62f, 0.05f }, 0.5f, 0.2f },
		{ { 0.40f, 0.50f, 0.18f }, 0.9f, 0.0f } } };

	std::array<std::string, colors.size()> materials;

	for (size_t i = 0; i < colors.size(); i++)
		materials[i] = AddColored("playground" + std::to_string(i), colors[i].color, colors[i].roughness, colors[i].metalness);

	const std::vector<CoursePiece>& pieces = m_course->GetPieces();

	for (size_t i = 0; i < pieces.size(); i++)
		for (const CourseVisual& visual : pieces[i].visuals)
		{
			PieceVisual added;
			added.piece = i;
			added.attachment = CreateAttachment(visual.description, materials[static_cast<size_t>(visual.color)], visual.position, pieces[i].name);
			added.attachment.rotation = visual.rotation;

			Place(added.attachment, pieces[i].startPose);
			m_pieceVisuals.push_back(added);
		}
}

void PlaygroundSampleApplication::CreateCharacterEntities()
{
	const std::string body = AddColored("playerBody", { 0.9f, 0.42f, 0.08f }, 0.5f);
	const std::string visor = AddColored("playerVisor", { 0.04f, 0.08f, 0.12f }, 0.15f, 0.6f);
	const std::string pack = AddColored("playerPack", { 0.12f, 0.2f, 0.28f }, 0.8f);

	PrimitiveDescription capsule;
	capsule.type = PrimitiveType::Capsule;
	capsule.radius = PlayerCharacter::radius;
	capsule.height = PlayerCharacter::height;

	// the visor and the pack show where it looks to
	m_characterVisuals = {
		CreateAttachment(capsule, body, { 0.0f, 0.0f, 0.0f }, "Player"),
		CreateAttachment({ .halfExtents = { 0.22f, 0.08f, 0.08f } }, visor, { 0.0f, 0.5f, 0.3f }, "Player visor"),
		CreateAttachment({ .halfExtents = { 0.2f, 0.28f, 0.1f } }, pack, { 0.0f, 0.1f, -0.38f }, "Player pack") };
}

void PlaygroundSampleApplication::CreateVehicleEntities()
{
	const std::string paint = AddColored("carPaint", { 0.05f, 0.45f, 0.55f }, 0.3f, 0.4f);
	const std::string glass = AddColored("carGlass", { 0.05f, 0.07f, 0.1f }, 0.1f, 0.7f);
	const std::string light = AddColored("carLight", { 0.95f, 0.9f, 0.7f }, 0.2f);
	const std::string tire = AddColored("carTire", { 0.03f, 0.03f, 0.035f }, 0.9f);
	const std::string spoke = AddColored("carSpoke", { 0.7f, 0.72f, 0.75f }, 0.3f, 0.8f);

	const PhysicsPose start = m_vehicle->GetBody().GetPose();

	m_vehicleVisuals = {
		CreateAttachment({ .halfExtents = Vehicle::halfExtents }, paint, { 0.0f, 0.0f, 0.0f }, "Car"),
		CreateAttachment({ .halfExtents = { 0.85f, 0.28f, 0.95f } }, glass, { 0.0f, 0.58f, -0.35f }, "Car cabin"),
		CreateAttachment({ .halfExtents = { 0.9f, 0.04f, 0.8f } }, paint, { 0.0f, 0.9f, -0.35f }, "Car roof"),
		CreateAttachment({ .halfExtents = { 0.18f, 0.08f, 0.03f } }, light, { -0.65f, 0.05f, 2.02f }, "Car light"),
		CreateAttachment({ .halfExtents = { 0.18f, 0.08f, 0.03f } }, light, { 0.65f, 0.05f, 2.02f }, "Car light") };

	for (const Attachment& attachment : m_vehicleVisuals)
		Place(attachment, start);

	PrimitiveDescription sphere;
	sphere.type = PrimitiveType::Sphere;
	sphere.radius = Vehicle::wheelRadius;

	for (unsigned int i = 0; i < Vehicle::wheelCount; i++)
	{
		m_wheels[i] = CreateAttachment(sphere, tire, {}, "Wheel");
		m_spokes[i] = CreateAttachment({ .halfExtents = { 0.19f, 0.25f, 0.05f } }, spoke, {}, "Wheel spoke");

		// there is no cylinder, a flat ball looks like a wheel
		scene.GetRegistry().Get<TransformComponent>(m_wheels[i].entity).SetScale({ 0.42f, 1.0f, 1.0f });
	}
}

void PlaygroundSampleApplication::OnFixedUpdate(float fixedDeltaTime)
{
	if (m_demo)
	{
		const PlaygroundDemoControls controls = m_demo->FixedUpdate(fixedDeltaTime);

		m_characterInput = controls.character;
		m_vehicleInput = controls.vehicle;
		m_wantedCameraYaw = controls.cameraYaw;

		if (controls.enterOrLeaveVehicle)
			EnterOrLeaveVehicle();
	}

	m_course->StorePoses();
	m_vehicle->StorePose();

	m_course->FixedUpdate(fixedDeltaTime);
	m_character->Update(fixedDeltaTime, m_characterInput);
	m_vehicle->FixedUpdate(fixedDeltaTime, m_isDriving ? m_vehicleInput : VehicleInput{});

	// a press is used by one step only, and a frame may have none
	m_characterInput.jump = false;

	if (m_character->IsActive() && m_character->GetPosition().y < -20.0f)
		m_character->Teleport(characterStart);
}

void PlaygroundSampleApplication::OnUpdate(float deltaTime)
{
	if (!m_demo)
		ReadInput(deltaTime);

	// short shake of the pads after a hard hit
	{
		const bool wasShaking = m_vibrationTime > 0.0f;
		m_vibrationTime = std::max(m_vibrationTime - deltaTime, 0.0f);

		if (wasShaking)
		{
			const float strength = m_vibrationTime > 0.0f ? m_vibration : 0.0f;
			window.input.SetGamepadVibration(strength, strength * 0.5f);
		}
	}

	DrawPanel();
}

void PlaygroundSampleApplication::OnLateUpdate(float deltaTime)
{
	UpdateVisuals();
	UpdateCamera(deltaTime);
}

void PlaygroundSampleApplication::ReadInput(float deltaTime)
{
	const Input& input = window.input;
	const bool isRebinding = m_controls.UpdateRebinding(window, graphics.GetRenderer().GetImguiLayer());

	m_controls.walking.SetEnabled(!m_isDriving && !isRebinding);
	m_controls.driving.SetEnabled(m_isDriving && !isRebinding);
	m_controls.common.SetEnabled(!isRebinding);
	m_controls.mouse.SetEnabled(!isRebinding);

	// camera
	{
		float yaw = 0.0f;
		float pitch = 0.0f;

		if (window.GetCursorLocked())
		{
			yaw += m_controls.mouse.GetValue(input, "Mouse look X") * mouseSensitivity;
			pitch += m_controls.mouse.GetValue(input, "Mouse look Y") * mouseSensitivity;
		}

		const auto stick = [&](const char* name) { return std::max(m_controls.common.GetValue(input, name), 0.0f); };

		yaw += (stick("Look right") - stick("Look left")) * 2.8f * deltaTime;
		pitch += (stick("Look down") - stick("Look up")) * 2.0f * deltaTime;

		m_cameraYaw = std::remainder(m_cameraYaw + yaw, DirectX::XM_2PI);
		m_cameraPitch = std::clamp(m_cameraPitch + pitch, -0.6f, 1.3f);
		m_timeWithoutLook = yaw != 0.0f || pitch != 0.0f ? 0.0f : m_timeWithoutLook + deltaTime;

		float zoom = -m_controls.mouse.GetValue(input, "Mouse zoom") * 0.1f;
		zoom += (std::max(m_controls.common.GetValue(input, "Zoom out"), 0.0f) - std::max(m_controls.common.GetValue(input, "Zoom in"), 0.0f)) * deltaTime;

		m_cameraZoom = std::clamp(m_cameraZoom + zoom, 0.4f, 2.5f);
	}

	const auto value = [&](const InputActionMap& map, const char* name) { return std::max(map.GetValue(input, name), 0.0f); };

	// walking, relative to the camera
	{
		const float right = value(m_controls.walking, "Walk right") - value(m_controls.walking, "Walk left");
		const float forward = value(m_controls.walking, "Walk forward") - value(m_controls.walking, "Walk back");
		const float sine = std::sin(m_cameraYaw);
		const float cosine = std::cos(m_cameraYaw);

		m_characterInput.move = { sine * forward + cosine * right, cosine * forward - sine * right };
		m_characterInput.run = m_controls.walking.IsHeld(input, "Run");
		m_characterInput.jump = m_characterInput.jump || m_controls.walking.IsPressed(input, "Jump");
	}

	// driving
	{
		m_vehicleInput.throttle = value(m_controls.driving, "Accelerate") - value(m_controls.driving, "Reverse");
		m_vehicleInput.steer = value(m_controls.driving, "Steer right") - value(m_controls.driving, "Steer left");
		m_vehicleInput.brake = m_controls.driving.IsHeld(input, "Brake");
	}

	if (m_controls.common.IsPressed(input, "Enter or leave vehicle"))
		EnterOrLeaveVehicle();

	if (m_controls.common.IsPressed(input, "Reset"))
		Reset();

	if (m_controls.common.IsPressed(input, "Fullscreen"))
		window.SetFullscreen(!window.IsFullscreen());
}

bool PlaygroundSampleApplication::IsNearVehicle() const
{
	const XMFLOAT3 car = m_vehicle->GetBody().GetPose().position;
	const XMFLOAT3 player = m_character->GetPosition();

	return std::hypot(car.x - player.x, car.y - player.y, car.z - player.z) < enterDistance;
}

void PlaygroundSampleApplication::EnterOrLeaveVehicle()
{
	if (!m_isDriving)
	{
		if (!IsNearVehicle())
			return;

		m_isDriving = true;
		m_character->SetActive(false, {});
		return;
	}

	if (std::abs(m_vehicle->GetForwardSpeed()) > 3.0f)
		return;

	const PhysicsPose car = m_vehicle->GetBody().GetPose();

	// left, right, behind and on top, the first place with room
	for (const XMFLOAT3 side : { XMFLOAT3{ -1.8f, 0.3f, 0.0f }, XMFLOAT3{ 1.8f, 0.3f, 0.0f }, XMFLOAT3{ 0.0f, 0.3f, -3.0f }, XMFLOAT3{ 0.0f, 2.3f, 0.0f } })
	{
		const XMFLOAT3 position = Offset(car, side);

		if (!m_character->CanStandAt(position))
			continue;

		m_isDriving = false;
		m_character->SetActive(true, position);
		return;
	}
}

void PlaygroundSampleApplication::Reset()
{
	m_course->Reset();
	m_vehicle->Teleport(PlaygroundCourse::vehicleStart, 0.0f);

	m_isDriving = false;
	m_character->SetActive(true, characterStart);

	m_cameraYaw = 0.0f;
	m_cameraPitch = 0.35f;
	m_cameraHeight.reset();
}

void PlaygroundSampleApplication::OnContact(const PhysicsContactEvent& event)
{
	const bool isCar = event.userDataA == m_vehicle.get() || event.userDataB == m_vehicle.get();

	if (!m_isDriving || !event.hasBegun || !isCar || event.impulse < 100.0f)
		return;

	m_vibration = std::clamp(event.impulse / 3000.0f, 0.2f, 1.0f);
	m_vibrationTime = 0.2f;
}

void PlaygroundSampleApplication::UpdateVisuals()
{
	const float alpha = physics->GetInterpolationAlpha();
	const std::vector<CoursePiece>& pieces = m_course->GetPieces();

	for (const PieceVisual& visual : m_pieceVisuals)
	{
		const CoursePiece& piece = pieces[visual.piece];

		if (piece.body->GetMotionType() != PhysicsMotionType::Static)
			Place(visual.attachment, m_course->GetInterpolatedPose(piece, alpha));
	}

	// character, hidden below the ground while driving
	{
		PhysicsPose pose;
		pose.position = m_character->GetInterpolatedPosition(alpha);
		DirectX::XMStoreFloat4(&pose.rotation, DirectX::XMQuaternionRotationRollPitchYaw(0.0f, m_character->GetFacingYaw(), 0.0f));

		for (const Attachment& attachment : m_characterVisuals)
			Place(attachment, pose);
	}

	{
		const PhysicsPose car = m_vehicle->GetInterpolatedPose(alpha);

		for (const Attachment& attachment : m_vehicleVisuals)
			Place(attachment, car);

		for (unsigned int i = 0; i < Vehicle::wheelCount; i++)
		{
			const PhysicsPose local = m_vehicle->GetWheelPose(i);

			PhysicsPose pose;
			pose.position = Offset(car, local.position);
			DirectX::XMStoreFloat4(&pose.rotation, DirectX::XMQuaternionMultiply(DirectX::XMLoadFloat4(&local.rotation), DirectX::XMLoadFloat4(&car.rotation)));

			Place(m_wheels[i], pose);
			Place(m_spokes[i], pose);
		}
	}
}

void PlaygroundSampleApplication::UpdateCamera(float deltaTime)
{
	const float alpha = physics->GetInterpolationAlpha();

	XMFLOAT3 pivot;
	float wantedDistance = walkCameraDistance;

	if (m_isDriving)
	{
		const PhysicsPose car = m_vehicle->GetInterpolatedPose(alpha);

		pivot = { car.position.x, car.position.y + 1.2f, car.position.z };
		wantedDistance = vehicleCameraDistance;

		// swings behind the car while the player doesn't look around
		if (m_timeWithoutLook > 1.0f && std::abs(m_vehicle->GetForwardSpeed()) > 1.0f)
			m_wantedCameraYaw = GetYaw(car.rotation);
		else if (!m_demo)
			m_wantedCameraYaw.reset();
	}
	else
	{
		pivot = m_character->GetInterpolatedPosition(alpha);
		pivot.y += 0.7f;

		if (!m_demo)
			m_wantedCameraYaw.reset();
	}

	if (m_wantedCameraYaw)
		m_cameraYaw = std::remainder(m_cameraYaw + std::remainder(*m_wantedCameraYaw - m_cameraYaw, DirectX::XM_2PI) * Approach(3.0f, deltaTime), DirectX::XM_2PI);

	// steps move the character in jumps, the height of the camera follows softly
	m_cameraHeight = m_cameraHeight ? *m_cameraHeight + (pivot.y - *m_cameraHeight) * Approach(12.0f, deltaTime) : pivot.y;
	pivot.y = *m_cameraHeight;

	const DirectX::XMVECTOR forward = DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), DirectX::XMQuaternionRotationRollPitchYaw(m_cameraPitch, m_cameraYaw, 0.0f));

	XMFLOAT3 back;
	DirectX::XMStoreFloat3(&back, DirectX::XMVectorNegate(forward));

	wantedDistance *= m_cameraZoom;

	// stays in front of walls
	PhysicsQueryFilter filter;
	filter.layerMask = 1u << PlaygroundLayers::scenery;

	const std::optional<PhysicsRaycastHit> wall = physics->SphereCast(pivot, cameraRadius, back, wantedDistance, filter);
	const float free = wall ? wall->distance : wantedDistance;

	// comes closer at once, goes away slowly
	m_cameraDistance = free < m_cameraDistance ? free : m_cameraDistance + (free - m_cameraDistance) * Approach(4.0f, deltaTime);

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera());
	transform.SetPosition({ pivot.x + back.x * m_cameraDistance, pivot.y + back.y * m_cameraDistance, pivot.z + back.z * m_cameraDistance });
	transform.SetEulerRotation({ m_cameraPitch, m_cameraYaw, 0.0f });
}

void PlaygroundSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 470.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(460.0f, 620.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Playground"))
	{
		ImGui::TextWrapped("Esc - mouse look, then the mouse turns the camera and the wheel zooms");
		ImGui::Separator();

		if (m_demo)
			ImGui::TextUnformatted(m_demo->GetSummary().c_str());
		else if (m_isDriving)
			ImGui::Text("Driving, %.1f m/s", m_vehicle->GetForwardSpeed());
		else
		{
			ImGui::Text("%s, slope %.0f deg, %.1f m/s", m_character->IsOnGround() ? "On ground" : "In the air", m_character->GetSlopeAngle(), m_character->GetSpeed());
			ImGui::TextUnformatted(IsNearVehicle() ? "The vehicle is near enough to enter" : "Walk to the vehicle to drive it");
		}

		ImGui::Text("Door: %.0f deg, bodies at it: %u", DirectX::XMConvertToDegrees(m_course->GetDoorAngle()), m_course->GetBodiesAtDoor());

		{
			std::string pads;

			for (unsigned int i = 0; i < maxGamepads; i++)
				if (window.input.IsGamepadConnected(i))
					pads += " " + std::to_string(i + 1);

			ImGui::Text("Gamepads:%s", pads.empty() ? " none" : pads.c_str());
		}

		ImGui::Separator();
		m_controls.DrawBindings();
	}

	ImGui::End();
}
