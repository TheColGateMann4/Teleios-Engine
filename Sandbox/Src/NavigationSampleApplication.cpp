#include "NavigationSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/Components/NavigationAgentComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainEditing.h"
#include "Terrain/TerrainQueries.h"
#include "Macros/ErrorMacros.h"

#include <imgui.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace
{
	constexpr float tileSize = 128.0f;
	constexpr float halfSize = tileSize * 0.5f;
	constexpr float agentOffset = 0.9f; // middle of a capsule above its feet

	// the wall which drops, across the way of the crowd
	constexpr DirectX::XMFLOAT3 wallSize = { 1.5f, 4.0f, 52.0f };
	constexpr float wallZ = -4.0f;

	constexpr float brushRadius = 6.0f;
	constexpr float raiseSpeed = 4.0f; // metres per second at the middle of the brush
	constexpr DirectX::XMFLOAT3 demoHill = { 8.0f, 0.0f, -34.0f };

	// flat in the middle, with hills towards the north and the south
	float GetGroundHeight(float x, float z)
	{
		const float rise = std::clamp((std::fabs(z) - 28.0f) / 20.0f, 0.0f, 1.0f);

		return rise * (3.0f + 3.0f * std::sin(x * 0.09f) * std::cos(z * 0.07f));
	}

	bool HasArgument(std::string_view commandLine, std::string_view argument)
	{
		return (" " + std::string(commandLine) + " ").find(" " + std::string(argument) + " ") != std::string::npos;
	}
}

NavigationSampleApplication::NavigationSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_isDemo(HasArgument(commandLine, "-demo"))
{
	constexpr std::string_view agents = "-agents ";
	const size_t found = commandLine.find(agents);

	if (found != std::string_view::npos)
	{
		const std::string_view value = commandLine.substr(found + agents.size());
		const std::from_chars_result result = std::from_chars(value.data(), value.data() + value.size(), m_agentCount);

		THROW_INTERNAL_ERROR_IF("\"-agents\" needs a number from 1 to 2000", result.ec != std::errc{} || m_agentCount < 1 || m_agentCount > 2000);
	}

	if (HasArgument(commandLine, "-debug"))
		m_debugOptions = { true, true, true, 80.0f };
}

std::string NavigationSampleApplication::GetReportDetails()
{
	const NavigationStatistics statistics = m_mesh->GetStatistics();
	const NavigationCrowdStatistics crowd = m_navigation->GetCrowd().GetStatistics();

	char text[512];
	std::snprintf(text, sizeof(text), "navigation agents %zu, most arrived %u, inside the wall %u, update average %.3f ms longest %.3f ms, "
		"of it synchronize average %.4f ms longest %.4f ms, "
		"mesh built in %.1f ms, tiles %zu with %zu polygons in %.0f kB, builds %llu longest %.2f ms, paths searched %llu reused %llu",
		crowd.agents, m_mostArrived, m_insideWall, m_measurements == 0 ? 0.0 : static_cast<double>(m_millisecondsSum / static_cast<float>(m_measurements)),
		static_cast<double>(m_longestMilliseconds),
		m_measurements == 0 ? 0.0 : static_cast<double>(m_synchronizeSum / static_cast<float>(m_measurements)),
		static_cast<double>(m_longestSynchronize), static_cast<double>(m_buildMilliseconds), statistics.tiles, statistics.polygons,
		static_cast<double>(statistics.bytes) / 1024.0, static_cast<unsigned long long>(statistics.builds),
		static_cast<double>(statistics.longestBuildMilliseconds), static_cast<unsigned long long>(crowd.searches), static_cast<unsigned long long>(crowd.reused));

	return text;
}

void NavigationSampleApplication::InitializeScene()
{
	{
		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.toneMapping = ToneMapping::Neutral;
		postProcess.ambientOcclusion.enabled = true;
		postProcess.ambientOcclusion.radius = 1.0f;

		SceneEnvironment& environment = scene.GetEnvironment();
		environment.ambientSky = { 0.22f, 0.27f, 0.36f };
		environment.ambientGround = { 0.1f, 0.09f, 0.07f };
		environment.sky.mode = SkyMode::Gradient;
	}

	scene.AddMaterial("navigationWall", Material::CreateColored(graphics, { 0.6f, 0.56f, 0.5f }, 0.85f, 0.0f));
	scene.AddMaterial("navigationDropped", Material::CreateColored(graphics, { 0.65f, 0.08f, 0.05f }, 0.6f, 0.0f));
	scene.AddMaterial("navigationAgent", Material::CreateColored(graphics, { 0.2f, 0.55f, 0.12f }, 0.6f, 0.0f));

	CreateTerrain();
	CreateObstacles();
	CreateCrowd();

	EntityFactory::CreateDirectionalLight(scene, { 0.85f, 0.7f, 0.0f }, { 3.4f, 3.2f, 2.9f });
	EntityFactory::CreateCamera(graphics, scene, { 0.0f, 46.0f, -46.0f }, { 0.78f, 0.0f, 0.0f });

	{
		const auto start = std::chrono::steady_clock::now();

		m_mesh = std::make_unique<NavigationMesh>(NavigationSettings{}, &jobs);

		// the sample takes the changes of the scene itself, to measure them
		NavigationSystemSettings settings;
		settings.synchronizes = false;
		m_navigation = std::make_unique<NavigationSystem>(*m_mesh, settings);
		m_mesh->AddBounds({ { -halfSize, -10.0f, -halfSize }, { halfSize, 20.0f, halfSize } });
		m_navigation->Synchronize(scene);
		m_mesh->BuildAll();

		m_buildMilliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
	}

	// as NavigationSystem::Register, with its time measured
	scene.AddSystem(UpdateStage::Normal, "navigation", [this](Scene& updated, float deltaTime)
		{
			CPUProfilerScope scope(graphics.GetProfiler().GetCPUProfiler(), "Navigation");
			const auto start = std::chrono::steady_clock::now();

			m_navigation->Synchronize(updated);
			const float synchronize = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();

			m_navigation->Update(updated, deltaTime);

			m_milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();

			// the first updates plan the paths of the whole crowd
			if (m_time > 1.0f)
			{
				m_millisecondsSum += m_milliseconds;
				m_longestMilliseconds = (std::max)(m_longestMilliseconds, m_milliseconds);
				m_synchronizeSum += synchronize;
				m_longestSynchronize = (std::max)(m_longestSynchronize, synchronize);
				m_measurements++;
			}
		});

	SendToOtherSide();
}

void NavigationSampleApplication::CreateTerrain()
{
	std::vector<TerrainLayer> layers = { TerrainLayer{ "Ground" } };
	layers[0].tint = { 0.5f, 0.45f, 0.3f };

	TerrainTileData tile = TerrainTileData::Create(tileSize, 129, -10.0f, 40.0f, std::move(layers), 16);

	for (std::uint32_t z = 0; z < tile.heightSamples; z++)
		for (std::uint32_t x = 0; x < tile.heightSamples; x++)
			tile.SetSampleHeight(x, z, GetGroundHeight(static_cast<float>(x) * tile.GetCellSize() - halfSize, static_cast<float>(z) * tile.GetCellSize() - halfSize));

	m_tile = std::make_shared<const TerrainTileData>(std::move(tile));

	const Entity entity = scene.CreateEntity("Terrain");
	scene.GetRegistry().Get<TransformComponent>(entity).SetPosition({ -halfSize, 0.0f, -halfSize });
	scene.AddTerrain(entity, m_tile);

	PhysicsBodyDescription description;
	description.shape = TerrainAssets::BuildShape(*m_tile);
	description.motionType = PhysicsMotionType::Static;
	scene.AddPhysicsBody(entity, *physics, description);
}

void NavigationSampleApplication::AddBox(const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation,
	PhysicsMotionType type, Entity* created)
{
	const Entity entity = EntityFactory::CreateCube(graphics, scene, material, size, position, rotation, "Wall");

	PhysicsBodyDescription description;
	description.shape = PrimitiveMesh::GetPhysicsShape(scene.GetRegistry().Get<PrimitiveComponent>(entity).description);
	description.motionType = type;
	scene.AddPhysicsBody(entity, *physics, description);

	if (created != nullptr)
		*created = entity;
}

void NavigationSampleApplication::CreateObstacles()
{
	const auto add = [&](DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, float pitch = 0.0f, float yaw = 0.0f, float roll = 0.0f)
		{
			DirectX::XMFLOAT4 rotation;
			DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(pitch, yaw, roll));

			AddBox("navigationWall", size, position, rotation, PhysicsMotionType::Static);
		};

	// walls with gaps
	add({ 1.0f, 3.0f, 18.0f }, { -18.0f, 1.5f, 11.0f });
	add({ 1.0f, 3.0f, 18.0f }, { -18.0f, 1.5f, -17.0f });
	add({ 1.0f, 3.0f, 30.0f }, { 18.0f, 1.5f, -2.0f });
	add({ 5.0f, 3.0f, 5.0f }, { 30.0f, 1.5f, 10.0f }, 0.0f, 0.6f);
	add({ 4.0f, 3.0f, 4.0f }, { -30.0f, 1.5f, -8.0f }, 0.0f, 0.3f);

	// a platform with steps on one side and a ramp on the other
	add({ 10.0f, 2.0f, 8.0f }, { 2.0f, 1.0f, 20.0f });

	for (int i = 0; i < 5; i++)
		add({ 0.6f, 0.4f * static_cast<float>(5 - i), 8.0f }, { -3.3f - 0.6f * static_cast<float>(i), 0.2f * static_cast<float>(5 - i), 20.0f });

	// its top meets the ground and the platform
	const float angle = std::atan2(2.0f, 5.0f);
	add({ std::hypot(5.0f, 2.0f), 0.4f, 8.0f }, { 9.5f - 0.2f * std::sin(angle), 1.0f - 0.2f * std::cos(angle), 20.0f }, 0.0f, 0.0f, -angle);
}

void NavigationSampleApplication::CreateCrowd()
{
	const unsigned int columns = (std::max)(1u, static_cast<unsigned int>(std::sqrt(static_cast<float>(m_agentCount) * 0.5f)));

	for (unsigned int i = 0; i < m_agentCount; i++)
	{
		const float x = -52.0f + 1.2f * static_cast<float>(i % columns);
		const float z = -22.0f + 1.2f * static_cast<float>(i / columns) * (std::min)(1.0f, 44.0f * static_cast<float>(columns) / (1.2f * static_cast<float>(m_agentCount)));

		const Entity entity = EntityFactory::CreateCapsule(graphics, scene, "navigationAgent", 0.7f, 2.0f * agentOffset,
			{ x, GetGroundHeight(x, z) + agentOffset, z }, EntityFactory::noRotation, "Agent");

		NavigationAgentComponent& agent = scene.GetRegistry().Add<NavigationAgentComponent>(entity);
		agent.radius = 0.35f;
		agent.baseOffset = agentOffset;

		// not all at the same pace
		agent.speed = 3.0f + 0.25f * static_cast<float>(i % 7);

		m_agents.push_back(entity);
	}
}

void NavigationSampleApplication::ToggleWall()
{
	if (scene.IsAlive(m_wall))
	{
		scene.DestroyEntity(m_wall);
		m_wall = {};
	}
	else
		AddBox("navigationDropped", wallSize, { 0.0f, 0.5f * wallSize.y, wallZ }, EntityFactory::noRotation, PhysicsMotionType::Kinematic, &m_wall);
}

void NavigationSampleApplication::SendTo(DirectX::XMFLOAT3 goal)
{
	for (const Entity agent : m_agents)
		scene.GetRegistry().Get<NavigationAgentComponent>(agent).goal = goal;
}

void NavigationSampleApplication::SendToOtherSide()
{
	SendTo({ m_isEastGoal ? 44.0f : -44.0f, 0.0f, 0.0f });
	m_isEastGoal = !m_isEastGoal;
}

// the ground under the mouse, or in the middle of the view while it is locked
std::optional<DirectX::XMFLOAT3> NavigationSampleApplication::FindTarget()
{
	const CameraComponent& camera = scene.GetActiveCameraComponent();

	float x = 0.0f;
	float y = 0.0f;

	if (!window.GetCursorLocked())
	{
		const POINTS mouse = window.input.GetMousePosition();
		x = 2.0f * static_cast<float>(mouse.x) / static_cast<float>(graphics.GetWidth()) - 1.0f;
		y = 1.0f - 2.0f * static_cast<float>(mouse.y) / static_cast<float>(graphics.GetHeight());
	}

	const DirectX::XMMATRIX inverse = DirectX::XMMatrixInverse(nullptr, DirectX::XMMatrixMultiply(camera.view, camera.projection));
	const DirectX::XMVECTOR start = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(x, y, 0.0f, 1.0f), inverse);
	const DirectX::XMVECTOR end = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(x, y, 1.0f, 1.0f), inverse);

	DirectX::XMFLOAT3 origin;
	DirectX::XMFLOAT3 direction;
	DirectX::XMStoreFloat3(&origin, start);
	DirectX::XMStoreFloat3(&direction, DirectX::XMVector3Normalize(DirectX::XMVectorSubtract(end, start)));

	const std::optional<PhysicsRaycastHit> hit = physics->Raycast(origin, direction, 1000.0f);

	if (!hit)
		return std::nullopt;

	return hit->point;
}

void NavigationSampleApplication::EditGround(DirectX::XMFLOAT3 position, float metres)
{
	TerrainEditing::Raise(scene, { { position.x, position.z }, brushRadius, 0.5f }, metres);
}

// across, with the wall dropped on the way, then back without it
void NavigationSampleApplication::RunDemo(float deltaTime)
{
	struct Step
	{
		float time;
		bool togglesWall;
		bool turns;
	};

	constexpr Step steps[] = { { 5.0f, true, false }, { 40.0f, true, true } };

	// a hill grows in the way round the wall, as long as a brush is held down, and goes again
	if (m_time >= 7.0f && m_time < 10.0f)
		EditGround(demoHill, raiseSpeed * deltaTime);
	else if (m_time >= 14.0f && m_time < 17.0f)
		EditGround(demoHill, -raiseSpeed * deltaTime);

	if (m_demoStep < std::size(steps) && m_time >= steps[m_demoStep].time)
	{
		if (steps[m_demoStep].togglesWall)
			ToggleWall();

		if (steps[m_demoStep].turns)
			SendToOtherSide();

		m_demoStep++;
	}
}

void NavigationSampleApplication::UpdateChecks()
{
	unsigned int arrived = 0;

	for (const Entity agent : m_agents)
	{
		arrived += scene.GetRegistry().Get<NavigationAgentComponent>(agent).state == NavigationAgentState::Arrived;

		const DirectX::XMFLOAT3 position = scene.GetRegistry().Get<TransformComponent>(agent).GetPosition();

		// those under the wall when it drops are pushed aside within the first moments
		if (scene.IsAlive(m_wall) && m_time > 0.0f && std::fabs(position.x) < 0.5f * wallSize.x && std::fabs(position.z - wallZ) < 0.5f * wallSize.z - 0.5f)
			m_insideWall++;
	}

	m_mostArrived = (std::max)(m_mostArrived, arrived);
}

void NavigationSampleApplication::OnUpdate(float deltaTime)
{
	m_time += deltaTime;

	const bool canType = !window.input.IsKeyboardCaptured();

	if (canType && window.input.GetKeyDown(KEY_B))
		ToggleWall();

	if (canType && window.input.GetKeyDown(KEY_G))
		SendToOtherSide();

	if (canType && window.input.GetKeyDown(KEY_M))
		m_debugOptions.polygons = !m_debugOptions.polygons;

	if (canType && window.input.GetKeyDown(KEY_T))
		m_debugOptions.tileBorders = !m_debugOptions.tileBorders;

	if (canType && window.input.GetKeyDown(KEY_P))
		m_debugOptions.paths = !m_debugOptions.paths;

	if (window.input.GetKeyDown(KEY_LMOUSEBUTTON) && !window.input.IsMouseCaptured())
	{
		if (const std::optional<DirectX::XMFLOAT3> target = FindTarget())
			SendTo(*target);
	}

	const float direction = canType ? static_cast<float>(window.input.GetKey(KEY_R)) - static_cast<float>(window.input.GetKey(KEY_F)) : 0.0f;

	if (direction != 0.0f)
	{
		if (const std::optional<DirectX::XMFLOAT3> target = FindTarget())
			EditGround(*target, direction * raiseSpeed * deltaTime);
	}

	if (m_isDemo)
		RunDemo(deltaTime);

	UpdateChecks();

	if (m_debugOptions.IsAnything())
	{
		// paths of every tenth agent, all of them would hide the rest
		std::vector<NavigationCrowd::AgentId> paths;

		for (size_t i = 0; i < m_agents.size(); i += 10)
			paths.push_back(m_navigation->GetAgentId(m_agents[i]));

		std::erase(paths, NavigationCrowd::AgentId{ 0 });

		m_debugDraw.Draw(m_debugOptions, *m_mesh, &m_navigation->GetCrowd(), paths, scene.GetActiveCameraComponent());
	}

	DrawPanel();
}

void NavigationSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(static_cast<float>(graphics.GetWidth()) - 390.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(380.0f, 350.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Navigation sample"))
	{
		const NavigationStatistics statistics = m_mesh->GetStatistics();
		const NavigationCrowdStatistics crowd = m_navigation->GetCrowd().GetStatistics();

		unsigned int states[6] = {};

		for (const Entity agent : m_agents)
			states[static_cast<size_t>(scene.GetRegistry().Get<NavigationAgentComponent>(agent).state)]++;

		ImGui::Text("Agents: %zu, moving %u, arrived %u", crowd.agents, states[static_cast<size_t>(NavigationAgentState::Moving)],
			states[static_cast<size_t>(NavigationAgentState::Arrived)]);
		ImGui::Text("Waiting for a path: %zu", crowd.waiting);
		ImGui::Text("Update: %.3f ms", static_cast<double>(m_milliseconds));
		ImGui::Text("Tiles: %zu, %zu polygons, %.0f kB", statistics.tiles, statistics.polygons, static_cast<double>(statistics.bytes) / 1024.0);
		ImGui::Text("Mesh built at the start in %.0f ms", static_cast<double>(m_buildMilliseconds));
		ImGui::Text("Last tile in %.2f ms, longest %.2f ms", static_cast<double>(statistics.lastBuildMilliseconds),
			static_cast<double>(statistics.longestBuildMilliseconds));

		ImGui::Checkbox("mesh (M)", &m_debugOptions.polygons);
		ImGui::SameLine();
		ImGui::Checkbox("tiles (T)", &m_debugOptions.tileBorders);
		ImGui::SameLine();
		ImGui::Checkbox("paths (P)", &m_debugOptions.paths);

		if (ImGui::Button(scene.IsAlive(m_wall) ? "take the wall away (B)" : "drop a wall (B)"))
			ToggleWall();

		ImGui::SameLine();

		if (ImGui::Button("other side (G)"))
			SendToOtherSide();

		ImGui::Text("Left click sends the crowd to a place");
		ImGui::Text("R raises and F lowers the ground under the cursor");
	}

	ImGui::End();
}
