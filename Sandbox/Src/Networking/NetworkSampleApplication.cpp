#include "NetworkSampleApplication.h"

#include "NetworkSampleHeadless.h"
#include "Physics/PhysicsBody.h"
#include "Scene/EntityFactory.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <imgui.h>

namespace
{
	// a longer frame, such as one while the window is dragged, would count as silence of the other machines
	constexpr float maxSessionDeltaTime = 0.5f;
	constexpr float stateInterval = 5.0f;
	constexpr float followDistance = 6.0f;

	const DirectX::XMFLOAT3 cameraStart = { 0.0f, 8.0f, -11.0f };
	const DirectX::XMFLOAT3 cameraStartRotation = { 0.55f, 0.0f, 0.0f };
	const DirectX::XMFLOAT3 lightPosition = { -2.0f, 14.0f, 1.0f };
	const DirectX::XMFLOAT3 lightColor = { 200.0f, 188.0f, 172.0f };

	// colors of players which don't choose one
	const DirectX::XMFLOAT3 playerColors[] = { { 0.2f, 0.6f, 0.9f }, { 0.9f, 0.3f, 0.2f }, { 0.3f, 0.8f, 0.3f }, { 0.9f, 0.7f, 0.1f } };

	DirectX::XMFLOAT3 Add(const DirectX::XMFLOAT3& left, const DirectX::XMFLOAT3& right, float scale = 1.0f)
	{
		return { left.x + right.x * scale, left.y + right.y * scale, left.z + right.z * scale };
	}

	float GetLength(const DirectX::XMFLOAT3& value)
	{
		return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
	}

	DirectX::XMFLOAT3 Normalize(const DirectX::XMFLOAT3& value)
	{
		const float length = GetLength(value);

		return length > 0.001f ? DirectX::XMFLOAT3{ value.x / length, value.y / length, value.z / length } : DirectX::XMFLOAT3{ 0.0f, 0.0f, 1.0f };
	}

	DirectX::XMFLOAT3 GetForward(const TransformComponent& transform)
	{
		DirectX::XMFLOAT3 forward;
		DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), transform.GetQuaternionRotation()));

		return forward;
	}
}

NetworkSampleApplication::NetworkSampleApplication(const NetworkSampleOptions& options, unsigned int width, unsigned int height)
	:
	Application(width, height, "Teleios networking"),
	m_options(options)
{
	// settings of the menu start with what the command line gave
	{
		switch (options.mode)
		{
			case NetworkSampleMode::Client: m_settings.role = NetworkSampleRole::Client; break;
			case NetworkSampleMode::Host: m_settings.role = NetworkSampleRole::PeerHost; break;
			case NetworkSampleMode::Join: m_settings.role = NetworkSampleRole::PeerJoin; break;
			case NetworkSampleMode::Menu:
			case NetworkSampleMode::Server:
			case NetworkSampleMode::Dedicated:
			case NetworkSampleMode::Introducer:
			case NetworkSampleMode::SelfTest:
			default: m_settings.role = NetworkSampleRole::Server; break;
		}

		const std::size_t index = options.tile.value_or(0);
		const std::string name = options.name.empty() ? "player" + std::to_string(index) : options.name;

		options.address.copy(m_settings.address.data(), m_settings.address.size() - 1);

		if (options.serverKey)
			options.serverKey->ToString().copy(m_settings.serverKey.data(), m_settings.serverKey.size() - 1);
		name.copy(m_settings.name.data(), m_settings.name.size() - 1);
		m_settings.color = { playerColors[index].x, playerColors[index].y, playerColors[index].z };
		m_settings.port = options.port;
		m_settings.isTcp = options.isTcp;
		m_settings.isBot = options.isBot;
		m_settings.visibleDistance = options.visibleDistance;
		m_settings.loss = options.simulation.loss;
		m_settings.duplication = options.simulation.duplication;
		m_settings.latency = options.simulation.latency * 1000.0f;
		m_settings.jitter = options.simulation.jitter * 1000.0f;
	}

	// the size was chosen for this before, the render targets are sized only once
	if (options.tile)
	{
		RECT area = {};
		SystemParametersInfoA(SPI_GETWORKAREA, 0, &area, 0);

		const int x = area.left + (*options.tile % 2) * (area.right - area.left) / 2;
		const int y = area.top + (*options.tile / 2) * (area.bottom - area.top) / 2;

		SetWindowPos(window.GetHWnd(), nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	}
}

void NetworkSampleApplication::InitializeScene()
{
	EntityFactory::CreateCamera(graphics, scene, cameraStart, cameraStartRotation);
	m_cameraPosition = cameraStart;

	// only the oldest light is shaded and casts shadows, so the main one comes first
	EntityFactory::CreatePointLight(graphics, scene, lightPosition, lightColor);

	m_visuals = std::make_unique<NetworkSampleApplicationVisuals>(graphics, scene, *audio);
	m_session = std::make_unique<NetworkSampleSession>(scene, *physics, m_visuals.get());

	// scripted runs are checked through their output
	if (m_options.duration)
		m_session->SetLogSink([](const std::string& line) { NetworkSampleConsole::Print(line); });

	NetworkSampleActions actions;
	actions.start = [this]() { StartSession(); };
	actions.stop = [this]() { StopSession(); };
	actions.spawn = [this](unsigned int count) { Spawn(count); };
	actions.remove = [this]() { RemovePointed(); };
	actions.push = [this]() { m_session->Push(m_aim.direction); };
	actions.teleport = [this]() { Teleport(); };
	actions.effect = [this](NetworkSampleEffectKind kind, NetworkSampleSound sound) { SendEffect(kind, sound); };

	m_interface = std::make_unique<NetworkSampleInterface>(*m_session, *m_visuals, m_processes, m_settings, std::move(actions));
}

void NetworkSampleApplication::OnFixedUpdate(float fixedDeltaTime)
{
	m_session->FixedUpdate(fixedDeltaTime);
}

void NetworkSampleApplication::OnUpdate(float deltaTime)
{
	// the first frame includes the whole loading
	if (m_isFirstFrame)
	{
		m_isFirstFrame = false;
		m_startTime = std::chrono::steady_clock::now();
		deltaTime = 0.0f;

		if (m_options.mode != NetworkSampleMode::Menu)
			StartSession();
	}

	const float sessionDeltaTime = (std::min)(deltaTime, maxSessionDeltaTime);

	// explains timeouts in the output of scripted runs
	if (m_options.duration && deltaTime > 2.0f)
		NetworkSampleConsole::Print("a frame took " + std::to_string(deltaTime) + " s, " + std::to_string(GetElapsed()) + " s after the first one");

	const bool isUiVisible = graphics.GetRenderer().GetImguiLayer().IsVisible();

	// the engine moves the free camera even while a text is typed, so it is put back
	if (ImGui::GetIO().WantTextInput)
		scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera()).SetPosition(m_cameraPosition);

	UpdateAim();
	HandleKeys();
	RunScript(sessionDeltaTime);

	m_session->Update(sessionDeltaTime);

	CheckSession();

	m_visuals->Update(deltaTime);
	m_processes.Update();
	m_interface->Update(deltaTime);

	if (isUiVisible)
	{
		m_visuals->DrawLabels(m_session->GetPlayers(), scene.GetActiveCameraComponent());
		m_interface->Draw(m_aim);
	}

	UpdateTitle();
	UpdateDuration();

	m_sinceState += deltaTime;

	if (m_options.duration && m_sinceState >= stateInterval)
	{
		m_sinceState = 0.0f;
		PrintState();
	}
}

void NetworkSampleApplication::OnLateUpdate(float)
{
	Registry& registry = scene.GetRegistry();
	TransformComponent& camera = registry.Get<TransformComponent>(scene.GetActiveCamera());
	const Entity player = m_session->GetLocalPlayer();

	// behind the player, turned by the mouse as usual
	if (m_isFollowing && !player.IsNull())
	{
		DirectX::XMFLOAT3 position = registry.Get<TransformComponent>(player).GetPosition();
		position.y += 1.5f;

		camera.SetPosition(Add(position, GetForward(camera), -followDistance));
	}

	m_cameraPosition = camera.GetPosition();
}

void NetworkSampleApplication::StartSession()
{
	NetworkSimulation simulation = m_options.simulation;
	simulation.loss = m_settings.loss;
	simulation.duplication = m_settings.duplication;
	simulation.latency = m_settings.latency / 1000.0f;
	simulation.jitter = m_settings.jitter / 1000.0f;

	const bool isPeer = m_settings.role == NetworkSampleRole::PeerHost || m_settings.role == NetworkSampleRole::PeerJoin;

	NetworkSampleSessionOptions options;
	options.role = m_settings.role;
	options.address = m_settings.address.data();
	options.port = static_cast<std::uint16_t>(m_settings.port);
	options.network.SetProtocol(m_settings.isTcp && !isPeer ? NetworkProtocol::Tcp : NetworkProtocol::Udp);
	options.network.SetSimulation(simulation);

	const bool isConnecting = m_settings.role == NetworkSampleRole::Client || m_settings.role == NetworkSampleRole::PeerJoin;

	if (isConnecting && m_settings.serverKey[0] != '\0')
	{
		const std::optional<NetworkPublicKey> key = NetworkPublicKey::FromString(m_settings.serverKey.data());

		if (!key)
		{
			m_wasRunning = false;
			m_interface->SetNotice("the server key has to be 64 hexadecimal digits");
			return;
		}

		options.network.SetServerKey(*key);
	}

	options.color = { m_settings.color[0], m_settings.color[1], m_settings.color[2] };
	options.hasLocalPlayer = m_settings.hasLocalPlayer;
	options.isBot = m_settings.isBot;
	options.visibleDistance = m_settings.visibleDistance;

	if (m_settings.name[0] != '\0')
		options.name = m_settings.name.data();

	m_readyTime = 0.0f;
	m_scriptStep = 0;

	if (m_session->Start(options))
	{
		m_wasRunning = true;
		m_interface->SetNotice({});
	}
	else
	{
		m_wasRunning = false;
		m_interface->SetNotice("could not start: " + m_session->GetLastError());

		if (m_options.duration)
			NetworkSampleConsole::Print("could not start: " + m_session->GetLastError());
	}
}

void NetworkSampleApplication::StopSession()
{
	m_wasRunning = false;
	m_session->Stop();
}

// back to the menu with the reason when the session ended by itself
void NetworkSampleApplication::CheckSession()
{
	if (!m_wasRunning)
		return;

	std::string reason;

	if (!m_session->IsRunning())
		reason = "the session failed: " + m_session->GetLastError();
	else if (m_session->HasLostSession() && !m_settings.keepsLostSession)
		reason = "the session ended, " + m_session->GetStatus();
	else
		return;

	StopSession();
	m_interface->SetNotice(reason);

	if (m_options.duration)
		NetworkSampleConsole::Print(reason);
}

void NetworkSampleApplication::HandleKeys()
{
	const Registry& registry = scene.GetRegistry();
	const bool isTyping = ImGui::GetIO().WantTextInput;

	NetworkSampleInput input;

	const FreeCameraComponent* pFreeCamera = registry.TryGet<FreeCameraComponent>(scene.GetActiveCamera());
	const float cameraYaw = pFreeCamera != nullptr ? pFreeCamera->yaw : 0.0f;

	input.yaw = std::atan2(m_aim.direction.x, m_aim.direction.z);

	if (!isTyping && m_session->IsRunning())
	{
		const float forward = float(window.input.GetKey(VK_UP)) - float(window.input.GetKey(VK_DOWN));
		const float right = float(window.input.GetKey(VK_RIGHT)) - float(window.input.GetKey(VK_LEFT));

		input.moveX = forward * std::sin(cameraYaw) + right * std::cos(cameraYaw);
		input.moveZ = forward * std::cos(cameraYaw) - right * std::sin(cameraYaw);

		if (window.input.GetKey(KEY_J))
			input.buttons |= NetworkSampleButtons::Jump;

		if (window.input.GetKey(KEY_F))
			input.buttons |= NetworkSampleButtons::Shoot;
	}

	// before the actions, they use where the player looks
	m_session->SetInput(input);

	if (isTyping || !m_session->IsRunning())
		return;

	if (window.input.GetKeyDown(KEY_G))
		m_session->Push(m_aim.direction);

	if (window.input.GetKeyDown(KEY_B))
		Spawn(1);

	if (window.input.GetKeyDown(KEY_X))
		RemovePointed();

	if (window.input.GetKeyDown(KEY_T))
		Teleport();

	if (window.input.GetKeyDown(KEY_N))
		SendEffect(NetworkSampleEffectKind::Marker, NetworkSampleSound::Chime);

	if (window.input.GetKeyDown(KEY_H) && !m_aim.pointed.IsNull())
		m_session->SendHighlight(m_aim.pointed);

	if (window.input.GetKeyDown(KEY_C))
		m_isFollowing = !m_isFollowing;
}

void NetworkSampleApplication::UpdateAim()
{
	Registry& registry = scene.GetRegistry();
	const TransformComponent& camera = registry.Get<TransformComponent>(scene.GetActiveCamera());
	const DirectX::XMFLOAT3 position = camera.GetPosition();
	const DirectX::XMFLOAT3 forward = GetForward(camera);
	const Entity player = m_session->GetLocalPlayer();

	m_aim.target = Add(position, forward, 30.0f);

	for (const PhysicsRaycastHit& hit : physics->RaycastAll(position, forward, 60.0f))
	{
		const Entity entity = Entity::FromUserData(hit.body->GetUserData());

		if (entity == player || !scene.IsAlive(entity))
			continue;

		m_aim.target = hit.point;
		break;
	}

	if (player.IsNull())
		m_aim.direction = forward;
	else
	{
		DirectX::XMFLOAT3 eye = registry.Get<TransformComponent>(player).GetPosition();
		eye.y += 0.5f;

		m_aim.direction = Normalize(Add(m_aim.target, eye, -1.0f));
	}

	// lamps and speakers have no body, so the pointed object is chosen by its angle
	m_aim.pointed = {};
	float best = std::cos(0.12f);

	for (const NetworkSampleObjectKind kind : { NetworkSampleObjectKind::Prop, NetworkSampleObjectKind::Lamp, NetworkSampleObjectKind::Speaker,
		NetworkSampleObjectKind::Player })
	{
		for (const Entity entity : m_session->GetObjects(kind))
		{
			if (entity == player)
				continue;

			const DirectX::XMFLOAT3 toEntity = Normalize(Add(registry.Get<TransformComponent>(entity).GetPosition(), position, -1.0f));
			const float alignment = toEntity.x * forward.x + toEntity.y * forward.y + toEntity.z * forward.z;

			if (alignment > best)
			{
				best = alignment;
				m_aim.pointed = entity;
			}
		}
	}
}

void NetworkSampleApplication::Spawn(unsigned int count)
{
	NetworkSampleSpawnDescription description = m_interface->GetSpawnDescription();
	const bool hasPlayer = !m_session->GetLocalPlayer().IsNull();

	const float height = description.kind == NetworkSampleObjectKind::Lamp ? 2.5f : (description.kind == NetworkSampleObjectKind::Speaker ? 0.4f : 1.5f);

	DirectX::XMFLOAT3 position = hasPlayer ? m_session->GetPointInFront(3.0f, height) : Add(m_aim.target, { 0.0f, 1.0f, 0.0f }, height);

	for (unsigned int i = 0; i < count; i++)
	{
		description.position = Add(position, { static_cast<float>(i % 5) * 0.5f, static_cast<float>(i / 5) * 0.9f, 0.0f });
		m_session->Spawn(description);
	}
}

void NetworkSampleApplication::RemovePointed()
{
	if (!m_aim.pointed.IsNull() && scene.IsAlive(m_aim.pointed))
		m_session->Remove(m_aim.pointed);
}

void NetworkSampleApplication::Teleport()
{
	m_session->Teleport(Add(m_aim.target, { 0.0f, 1.0f, 0.0f }, 1.2f));
}

void NetworkSampleApplication::SendEffect(NetworkSampleEffectKind kind, NetworkSampleSound sound)
{
	// emotes come from the player, the others go where it looks
	const Entity player = m_session->GetLocalPlayer();

	if (kind == NetworkSampleEffectKind::Emote && !player.IsNull())
		m_session->SendEffect(kind, Add(scene.GetRegistry().Get<TransformComponent>(player).GetPosition(), { 0.0f, 1.0f, 0.0f }, 1.6f), sound);
	else
		m_session->SendEffect(kind, m_aim.target, sound);
}

void NetworkSampleApplication::RunScript(float deltaTime)
{
	if (!m_options.duration || !m_options.isBot || !m_session->IsReady())
		return;

	m_readyTime += deltaTime;

	// one step per second, a machine joining later sees the result of earlier ones
	if (m_readyTime < static_cast<float>(m_scriptStep + 1))
		return;

	m_scriptStep++;

	const float offset = static_cast<float>(m_session->GetMachineId().value % 8) * 1.2f - 4.0f;

	NetworkSampleSpawnDescription description;
	description.color = { m_settings.color[0], m_settings.color[1], m_settings.color[2] };
	description.position = { offset, 2.5f, 3.0f };

	constexpr PrimitiveType shapes[] = { PrimitiveType::Box, PrimitiveType::Sphere, PrimitiveType::Capsule, PrimitiveType::Pyramid };

	switch (m_scriptStep)
	{
		case 1:
			for (const PrimitiveType shape : shapes)
			{
				description.shape = shape;
				description.size = shape == PrimitiveType::Capsule ? DirectX::XMFLOAT3{ 0.3f, 1.2f, 0.3f } : DirectX::XMFLOAT3{ 0.4f, 0.4f, 0.4f };
				m_session->Spawn(description);
				description.position.y += 1.5f;
			}
			break;

		case 2:
			description.kind = NetworkSampleObjectKind::Lamp;
			description.position.z = 5.0f;
			m_session->Spawn(description);

			description.kind = NetworkSampleObjectKind::Speaker;
			description.sound = static_cast<NetworkSampleSound>(m_session->GetMachineId().value % 3);
			description.position = { offset, 0.4f, 5.5f };
			m_session->Spawn(description);
			break;

		case 3:
			m_session->SendChat("hello from " + std::string(m_settings.name.data()) + " %s %n");
			m_session->SendEffect(NetworkSampleEffectKind::Marker, { offset, 0.1f, 1.0f }, NetworkSampleSound::Chime);
			break;

		case 4:
			m_session->SendEcho();
			m_session->SendBlob(64 * 1024);
			m_session->Push({ 0.0f, 0.0f, 1.0f });

			if (const std::vector<Entity> lamps = m_session->GetObjects(NetworkSampleObjectKind::Lamp); !lamps.empty())
				m_session->SendHighlight(lamps.front());

			break;

		default:
			break;
	}
}

float NetworkSampleApplication::GetElapsed() const
{
	return std::chrono::duration<float>(std::chrono::steady_clock::now() - m_startTime).count();
}

void NetworkSampleApplication::UpdateDuration()
{
	if (!m_options.duration || m_isExitPosted)
		return;

	if (GetElapsed() < *m_options.duration)
		return;

	m_isExitPosted = true;

	PrintState();
	NetworkSampleConsole::Print("the duration is over");
	PostQuitMessage(EXIT_SUCCESS);
}

void NetworkSampleApplication::PrintState()
{
	std::size_t objects = 0;

	for (const NetworkSampleObjectKind kind : { NetworkSampleObjectKind::Prop, NetworkSampleObjectKind::Lamp,
		NetworkSampleObjectKind::Speaker, NetworkSampleObjectKind::Projectile })
		objects += m_session->GetObjects(kind).size();

	const NetworkSampleCounters& counters = m_session->GetCounters();

	NetworkSampleConsole::Print("state: at " + std::to_string(static_cast<int>(GetElapsed())) + " s " + m_session->GetStatus() + ", machine " + std::to_string(m_session->GetMachineId().value)
		+ ", connections " + std::to_string(m_session->GetConnections().size()) + ", players " + std::to_string(m_session->GetPlayers().size())
		+ ", objects " + std::to_string(objects) + ", chats " + std::to_string(counters.chatsReceived) + ", effects " + std::to_string(counters.effects)
		+ ", highlights " + std::to_string(counters.highlights) + ", errors " + std::to_string(counters.errors)
		+ ", ignored " + std::to_string(counters.ignoredPackets));
}

void NetworkSampleApplication::UpdateTitle()
{
	std::string title = "Teleios networking";

	if (m_session->IsRunning())
	{
		const char* role = "offline";

		switch (m_session->GetRole())
		{
			case NetworkSampleRole::Server: role = "server"; break;
			case NetworkSampleRole::Client: role = "client"; break;
			case NetworkSampleRole::PeerHost: role = "peer host"; break;
			case NetworkSampleRole::PeerJoin: role = "peer"; break;
			case NetworkSampleRole::Introducer: role = "introducer"; break;
			case NetworkSampleRole::Offline:
			default: break;
		}

		title += std::string(" - ") + role + " " + m_settings.name.data();

		if (const MachineId machine = m_session->GetMachineId(); machine)
			title += " #" + std::to_string(machine.value);
	}

	if (title != m_title)
	{
		m_title = std::move(title);
		SetWindowTextA(window.GetHWnd(), m_title.c_str());
	}
}
