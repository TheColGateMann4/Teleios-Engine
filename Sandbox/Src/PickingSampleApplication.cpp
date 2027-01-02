#include "PickingSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Physics/PhysicsShape.h"
#include "System/Log.h"

#include <imgui.h>
#include <imgui_internal.h> // the dock builder, which makes the first layout

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	constexpr const char* helmetModel = "Assets/Models/glTF/DamagedHelmet/glTF/DamagedHelmet.gltf";
	constexpr const char* manModel = "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf";
	constexpr const char* panelName = "Picking";

	std::string GetArgument(std::string_view commandLine, std::string_view argument)
	{
		const size_t found = commandLine.find(argument);

		if (found == std::string_view::npos)
			return {};

		const size_t begin = (std::min)(commandLine.find_first_not_of(' ', found + argument.size()), commandLine.size());
		const size_t end = (std::min)(commandLine.find(' ', begin), commandLine.size());

		return std::string(commandLine.substr(begin, end - begin));
	}

	const char* GetAccuracyName(PickAccuracy accuracy)
	{
		switch (accuracy)
		{
			case PickAccuracy::Triangle:
				return "triangle";

			case PickAccuracy::Box:
				return "box";

			default:
				return "marker";
		}
	}

	// the meshes of a model are on entities below its root
	bool IsPartOf(const Registry& registry, Entity entity, Entity root)
	{
		while (!entity.IsNull() && entity != root)
			entity = registry.Get<HierarchyComponent>(entity).parent;

		return entity == root;
	}

	// flat in the middle, with hills around it
	TerrainTileData CreateGround()
	{
		constexpr std::uint32_t samples = 65;

		TerrainLayer layer{ "Ground" };
		layer.tint = { 0.35f, 0.42f, 0.25f };

		TerrainTileData tile = TerrainTileData::Create(40.0f, samples, -1.0f, 8.0f, { layer });

		for (std::uint32_t z = 0; z < samples; z++)
			for (std::uint32_t x = 0; x < samples; x++)
			{
				const float fromMiddle = std::hypot(x / float(samples - 1) - 0.5f, z / float(samples - 1) - 0.5f) * 40.0f;
				const float rise = (std::max)(fromMiddle - 9.0f, 0.0f) * 0.35f;

				tile.SetSampleHeight(x, z, rise * (1.0f + 0.5f * std::sin(x * 0.4f) * std::cos(z * 0.3f)));
			}

		return tile;
	}
}

PickingSampleApplication::PickingSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_isDemo(commandLine.find("-demo") != std::string_view::npos),
	m_pictures(GetArgument(commandLine, "-pictures "))
{
	m_isDemo |= !m_pictures.empty();

	// as an editor does: its own tools and keys, and the camera only while the right button is held
	builtInTools.sceneInspector = false;
	builtInTools.input = false;
	builtInTools.renderer = false;
	builtInTools.profiler = false;
	builtInTools.audio = false;
	builtInTools.escapeKey = false;
	builtInTools.freeCamera = false;
}

std::string PickingSampleApplication::GetReportDetails()
{
	return std::format("{} of {} targets picked, body followed its entity: {}, falling box at y {:.2f}", m_found, m_targets.size(),
		m_didBodyFollow ? "yes" : "no", scene.GetRegistry().Get<TransformComponent>(m_fallingBox).GetPosition().y);
}

void PickingSampleApplication::InitializeScene()
{
	SetSimulating(false);
	graphics.GetRenderer().GetImguiLayer().SetDocking(true);

	EntityFactory::CreateCamera(graphics, scene, { 0.0f, 5.0f, -10.0f }, { 0.42f, 0.0f, 0.0f });
	EntityFactory::CreateDirectionalLight(scene, { 0.9f, 0.5f, 0.0f }, { 2.6f, 2.45f, 2.2f });

	SceneEnvironment& environment = scene.GetEnvironment();
	environment.sky.mode = SkyMode::Gradient;
	environment.ambientSky = { 0.3f, 0.36f, 0.46f };
	environment.ambientGround = { 0.14f, 0.13f, 0.11f };

	scene.AddMaterial("pickingRed", Material::CreateColored(graphics, { 0.55f, 0.12f, 0.08f }, 0.6f, 0.0f));
	scene.AddMaterial("pickingBlue", Material::CreateColored(graphics, { 0.1f, 0.22f, 0.5f }, 0.4f, 0.1f));
	scene.AddMaterial("pickingYellow", Material::CreateColored(graphics, { 0.7f, 0.5f, 0.08f }, 0.7f, 0.0f));

	const Entity ground = scene.CreateEntity("Ground");
	scene.GetRegistry().Get<TransformComponent>(ground).SetPosition({ -20.0f, 0.0f, -18.0f });
	scene.AddTerrain(ground, std::make_shared<const TerrainTileData>(CreateGround()));

	const auto addTarget = [&](Entity entity, DirectX::XMFLOAT3 point, PickAccuracy accuracy = PickAccuracy::Triangle)
		{
			m_targets.push_back({ entity, point, accuracy });
		};

	addTarget(ground, { 5.0f, 0.0f, -4.0f });

	addTarget(EntityFactory::CreateCube(graphics, scene, "pickingRed", { 1.4f, 1.4f, 1.4f }, { -4.0f, 0.7f, 0.0f }, EntityFactory::noRotation, "Red cube"),
		{ -4.0f, 0.7f, 0.0f });
	addTarget(EntityFactory::CreateSphere(graphics, scene, "pickingBlue", 1.5f, { -1.8f, 0.75f, 1.0f }, EntityFactory::noRotation, "Blue sphere"),
		{ -1.8f, 0.75f, 1.0f });
	addTarget(EntityFactory::CreatePyramid(graphics, scene, "pickingYellow", { 1.4f, 1.6f, 1.4f }, { 4.2f, 0.8f, 0.5f }, EntityFactory::noRotation, "Pyramid"),
		{ 4.2f, 0.6f, 0.5f });

	// it would fall with the simulation
	m_fallingBox = EntityFactory::CreateCube(graphics, scene, "pickingYellow", { 0.8f, 0.8f, 0.8f }, { 2.2f, 2.6f, 1.5f }, EntityFactory::noRotation, "Floating box");
	{
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.4f, 0.4f, 0.4f });
		scene.AddPhysicsBody(m_fallingBox, *physics, description);
	}
	addTarget(m_fallingBox, { 2.2f, 2.6f, 1.5f });

	// the demo moves it, the body has to follow
	m_movedBlock = EntityFactory::CreateCube(graphics, scene, "pickingRed", { 1.0f, 0.5f, 1.0f }, { -6.0f, 0.25f, 4.0f }, EntityFactory::noRotation, "Static block");
	{
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.5f, 0.25f, 0.5f });
		description.motionType = PhysicsMotionType::Static;
		scene.AddPhysicsBody(m_movedBlock, *physics, description);
	}

	const Entity helmet = scene.AddModelFromFile(graphics, helmetModel, 0.9f);
	scene.GetRegistry().Get<TransformComponent>(helmet).SetPosition({ 0.4f, 1.0f, -1.0f });

	const Entity man = scene.AddModelFromFile(graphics, manModel, 1.2f);
	scene.GetRegistry().Get<TransformComponent>(man).SetPosition({ 6.0f, 0.0f, 3.0f });

	// the triangles of models come from their files, skinned ones are picked by their boxes
	addTarget(helmet, { 0.4f, 1.0f, -1.0f });
	addTarget(man, { 6.0f, 0.9f, 3.0f }, PickAccuracy::Box);

	const Entity light = EntityFactory::CreatePointLight(graphics, scene, { -3.0f, 2.8f, 2.0f }, { 1.0f, 0.6f, 0.3f });
	addTarget(light, { -3.0f, 2.8f, 2.0f }, PickAccuracy::Marker);

	const Entity empty = scene.CreateEntity("Spawn point");
	scene.GetRegistry().Get<TransformComponent>(empty).SetPosition({ 0.0f, 0.4f, 4.0f });
	addTarget(empty, { 0.0f, 0.4f, 4.0f }, PickAccuracy::Marker);

	const Entity camera = EntityFactory::CreateCamera(graphics, scene, { 4.5f, 2.5f, 4.0f }, { 0.2f, 3.5f, 0.0f });
	addTarget(camera, { 4.5f, 2.5f, 4.0f }, PickAccuracy::Marker);
}

void PickingSampleApplication::OnUpdate(float deltaTime)
{
	LookAround(deltaTime);

	const ScreenView view = ScenePicking::GetView(scene.GetActiveCameraComponent(), graphics.GetWidth(), graphics.GetHeight());

	// the camera has no matrices before the first update of the scene
	if (view.projection._11 == 0.0f)
		return;

	const POINTS mouse = window.input.GetMousePosition();
	const DirectX::XMFLOAT2 point = { static_cast<float>(mouse.x), static_cast<float>(mouse.y) };
	const bool isMouseFree = !window.GetCursorLocked() && !window.input.IsMouseCaptured();

	m_underMouse.clear();

	if (isMouseFree)
		m_underMouse = m_picker.Pick(scene, view, point);

	if (isMouseFree && window.input.GetKeyDown(VK_LBUTTON))
		m_selected = m_underMouse.empty() ? Entity{} : m_underMouse.front().entity;

	if (!window.input.IsKeyboardCaptured())
	{
		if (window.input.GetKeyDown('P'))
			SetSimulating(!IsSimulating());

		if (window.input.GetKeyDown('G') && isMouseFree)
			MoveSelectedToGround(view, point);
	}

	if (m_isDemo)
		RunDemo(view, deltaTime);

	DrawMarks(view);

	if (graphics.GetRenderer().GetImguiLayer().IsVisible())
		DrawPanel(view);
}

void PickingSampleApplication::LookAround(float deltaTime)
{
	const bool isHeld = window.input.GetKey(VK_RBUTTON) && (m_isLooking || !window.input.IsMouseCaptured());

	if (isHeld != m_isLooking)
	{
		m_isLooking = isHeld;
		SetCursorLocked(isHeld);
	}

	if (m_isLooking)
		scene.UpdateFreeCamera(window.input, true, deltaTime);
}

void PickingSampleApplication::MoveSelectedToGround(const ScreenView& view, DirectX::XMFLOAT2 point)
{
	if (!scene.IsAlive(m_selected))
		return;

	PickOptions options;
	options.markerRadius = 0.0f;
	options.isPickable = [&](Entity entity) { return entity != m_selected && scene.GetRegistry().Has<TerrainComponent>(entity); };

	const std::vector<PickHit> hits = m_picker.Pick(scene, view, point, options);

	// the application moves its body there too
	if (!hits.empty() && !scene.GetRegistry().Has<TerrainComponent>(m_selected))
		scene.GetRegistry().Get<TransformComponent>(m_selected).SetPosition({ hits.front().point.x, hits.front().point.y + 0.7f, hits.front().point.z });
}

void PickingSampleApplication::RunDemo(const ScreenView& view, float deltaTime)
{
	m_time += deltaTime;

	// after the models and their boxes are there
	if (m_phase == 0 && m_time > 1.0f)
	{
		scene.GetRegistry().Get<TransformComponent>(m_movedBlock).SetPosition({ -5.0f, 0.25f, 5.0f });
		m_phase = 1;
	}
	else if (m_phase == 1 && m_time > 1.5f)
	{
		const PhysicsPose pose = scene.GetRegistry().Get<PhysicsComponent>(m_movedBlock).body->GetPose();
		m_didBodyFollow = std::fabs(pose.position.x + 5.0f) < 0.001f && std::fabs(pose.position.z - 5.0f) < 0.001f;

		for (const Target& target : m_targets)
		{
			const std::optional<DirectX::XMFLOAT3> point = ScenePicking::ToScreen(view, target.point);

			if (!point)
				continue;

			const std::vector<PickHit> hits = m_picker.Pick(scene, view, { point->x, point->y });

			if (!hits.empty() && IsPartOf(scene.GetRegistry(), hits.front().entity, target.entity) && hits.front().accuracy == target.accuracy)
				m_found++;

			if (!hits.empty())
				m_demoHits.push_back(hits.front());

			if (target.entity == m_targets[2].entity && !hits.empty())
				m_selected = hits.front().entity;
		}

		m_phase = 2;
	}
	else if (m_phase == 2 && m_time > 2.5f && !m_pictures.empty())
	{
		graphics.RequestScreenshot(m_pictures + "picking.png");
		m_phase = 3;
	}
	else if (m_phase == 3 && m_time > 3.0f)
	{
		Log::Write(LogLevel::Info, "picking", GetReportDetails());
		RequestExit(m_found == m_targets.size() && m_didBodyFollow ? EXIT_SUCCESS : EXIT_FAILURE);
		m_phase = 4;
	}
}

void PickingSampleApplication::DrawMarks(const ScreenView& view)
{
	DebugDraw& debugDraw = scene.GetDebugDraw();

	DebugStyle onTop;
	onTop.depth = DebugDepth::AlwaysVisible;
	onTop.color = { 1.0f, 1.0f, 1.0f, 1.0f };

	const auto drawHit = [&](const PickHit& hit)
		{
			debugDraw.Cross(hit.point, ScenePicking::GetWorldSize(view, hit.point, 20.0f), onTop);

			if (hit.normal)
			{
				const float length = ScenePicking::GetWorldSize(view, hit.point, 60.0f);

				debugDraw.Arrow(hit.point, { hit.point.x + hit.normal->x * length, hit.point.y + hit.normal->y * length, hit.point.z + hit.normal->z * length },
					{ { 0.2f, 1.0f, 0.3f }, 0.0f, DebugDepth::AlwaysVisible });
			}
		};

	for (const PickHit& hit : m_demoHits)
		drawHit(hit);

	if (!m_underMouse.empty())
		drawHit(m_underMouse.front());

	// entities without a mesh are seen by their markers, and the picked one has its name beside it
	for (const Target& target : m_targets)
	{
		const bool isSelected = target.entity == m_selected;

		if ((target.accuracy != PickAccuracy::Marker && !isSelected) || !scene.IsAlive(target.entity))
			continue;

		const DirectX::XMFLOAT3 position = scene.GetRegistry().Get<TransformComponent>(target.entity).GetPosition();
		const std::optional<DirectX::XMFLOAT3> point = ScenePicking::ToScreen(view, position);

		if (!point)
			continue;

		if (target.accuracy == PickAccuracy::Marker)
			debugDraw.Sphere(position, ScenePicking::GetWorldSize(view, position, 12.0f),
				{ isSelected ? DebugColor{ 1.0f, 0.5f, 0.0f } : DebugColor{ 0.3f, 0.8f, 1.0f }, 0.0f, DebugDepth::AlwaysVisible });

		if (graphics.GetRenderer().GetImguiLayer().IsVisible())
			ImGui::GetBackgroundDrawList()->AddText(ImVec2(point->x + 14.0f, point->y - 8.0f), IM_COL32_WHITE, scene.GetDisplayName(target.entity).c_str());
	}

	if (scene.IsAlive(m_selected))
	{
		const Registry& registry = scene.GetRegistry();

		if (const MeshComponent* mesh = registry.TryGet<MeshComponent>(m_selected); mesh != nullptr && mesh->initialized)
			debugDraw.BoundingBox(scene.GetWorldBounds()[mesh->sceneIndex], { { 1.0f, 0.5f, 0.0f }, 0.0f, DebugDepth::AlwaysVisible });
	}
}

void PickingSampleApplication::DrawPanel(const ScreenView& view)
{
	const unsigned int dockSpace = graphics.GetRenderer().GetImguiLayer().GetDockSpaceId();

	// once, and only without a layout of the user from imgui.ini
	if (!m_isDockLayoutMade && dockSpace != 0)
	{
		const ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockSpace);

		if (node != nullptr && !node->IsSplitNode() && ImGui::FindWindowSettingsByID(ImHashStr(panelName)) == nullptr)
		{
			ImGuiID rest = dockSpace;
			const ImGuiID right = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Right, 0.22f, nullptr, &rest);

			ImGui::DockBuilderDockWindow(panelName, right);
			ImGui::DockBuilderFinish(dockSpace);
		}

		m_isDockLayoutMade = true;
	}

	if (ImGui::Begin(panelName))
	{
		ImGui::TextUnformatted(IsSimulating() ? "Simulation runs (P)" : "Simulation paused (P)");
		ImGui::TextUnformatted("Click picks, G moves, right button looks");
		ImGui::Separator();
		ImGui::Text("Picked: %s", scene.IsAlive(m_selected) ? scene.GetDisplayName(m_selected).c_str() : "nothing");

		const auto list = [&](const char* title, const std::vector<PickHit>& hits)
			{
				ImGui::Separator();
				ImGui::TextUnformatted(title);

				for (const PickHit& hit : hits)
					if (scene.IsAlive(hit.entity))
						ImGui::BulletText("%s  %.2f m  %s", scene.GetDisplayName(hit.entity).c_str(), hit.distance, GetAccuracyName(hit.accuracy));
			};

		list("Under the mouse", m_underMouse);

		if (m_isDemo)
		{
			list("Nearest of each target of the demo", m_demoHits);
			ImGui::Separator();
			ImGui::TextWrapped("%s", GetReportDetails().c_str());
		}
	}

	ImGui::End();
}
