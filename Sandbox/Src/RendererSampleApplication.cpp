#include "RendererSampleApplication.h"

#include "Scene/DebugDraw.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/ViewModelComponent.h"
#include "Macros/ErrorMacros.h"

#include <imgui.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace
{
	// stations beside each other along x, and a row behind them
	constexpr float stationDistance = 3.8f;
	constexpr float stationPositions[] = { -2.0f * stationDistance, -stationDistance, 0.0f, stationDistance, 2.0f * stationDistance };

	struct Station
	{
		const char* label;
	};

	constexpr Station stations[] =
	{
		{ "moved vertices" },
		{ "clipped, glowing edge" },
		{ "moved and glowing" },
		{ "transparent" },
		{ "skinned character" }
	};

	struct View
	{
		const char* name;
		DirectX::XMFLOAT3 position;
		float pitch;
	};

	constexpr View views[] =
	{
		{ "all stations", { 0.0f, 5.2f, -10.0f }, 0.39f },
		{ "flag and its shadow", { -6.6f, 4.2f, -3.4f }, 0.6f },
		{ "dissolve", { -stationDistance, 2.5f, -3.2f }, 0.34f },
		{ "core", { 0.0f, 2.5f, -3.2f }, 0.3f },
		{ "shield", { stationDistance, 2.5f, -3.4f }, 0.33f },
		{ "character", { 2.0f * stationDistance, 2.1f, -2.8f }, 0.34f },
		{ "mesh made in code", { -5.4f, 3.6f, -0.2f }, 0.22f },
		{ "instances", { 0.0f, 4.2f, -1.6f }, 0.23f }
	};

	struct DemoStep
	{
		unsigned int view;
		unsigned int effects; // bits of RendererEffect
		bool showsViewModel;
		bool showsLines;
	};

	constexpr unsigned int Bit(RendererEffect effect)
	{
		return 1u << static_cast<unsigned int>(effect);
	}

	constexpr DemoStep demoSteps[] =
	{
		{ 0, 0, false, false },
		{ 1, 0, false, false },
		{ 2, 0, false, false },
		{ 3, 0, false, false },
		{ 4, 0, false, false },
		{ 5, 0, false, false },
		{ 6, 0, false, false },
		{ 7, 0, false, false },
		{ 0, 0, false, true },
		{ 0, 0, true, false },
		{ 0, Bit(RendererEffect::Snow), false, false },
		{ 0, Bit(RendererEffect::Outline), false, false },
		{ 0, Bit(RendererEffect::Sonar), false, false },
		{ 0, Bit(RendererEffect::Shockwave), false, false },
		{ 3, Bit(RendererEffect::Echo), false, false },
		{ 0, Bit(RendererEffect::Streaks), false, false },
		{ 0, Bit(RendererEffect::Scan), false, false },
		{ 0, (1u << RendererSampleEffects::count) - 1u, true, false },
	};

	constexpr float demoStepTime = 3.0f;

	// where sonar and shockwave start
	constexpr DirectX::XMFLOAT3 burst = { 0.0f, 1.45f, 0.0f };

	// "-name value" of the command line, empty if not given
	std::string GetArgument(std::string_view commandLine, std::string_view name)
	{
		std::istringstream words{ std::string(commandLine) };
		std::string word;

		while (words >> word)
			if (word == name)
			{
				THROW_INTERNAL_ERROR_IF("An argument of the renderer sample needs a value", !(words >> word));

				return word;
			}

		return {};
	}
}

RendererSampleApplication::RendererSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_startEffects(GetArgument(commandLine, "-effects")),
	m_isDemo((" " + std::string(commandLine) + " ").find(" -demo ") != std::string::npos)
{
	const std::string view = GetArgument(commandLine, "-view");

	if (!view.empty())
	{
		const std::from_chars_result result = std::from_chars(view.data(), view.data() + view.size(), m_startView);

		THROW_INTERNAL_ERROR_IF("\"-view\" needs a number from 0 to 7", result.ec != std::errc{} || m_startView >= std::size(views));
	}

	for (size_t i = 0; i < RendererSampleEffects::count; i++)
		m_input.AddAction(RendererSampleEffects::GetInfo(static_cast<RendererEffect>(i)).name, { InputBinding::Key(static_cast<unsigned short>('1' + i)) });

	m_input.AddAction("allOff", { InputBinding::Key('0') });
	m_input.AddAction("weaker", { InputBinding::Key(VK_OEM_MINUS) });
	m_input.AddAction("stronger", { InputBinding::Key(VK_OEM_PLUS) });
	m_input.AddAction("lines", { InputBinding::Key('8') });
	m_input.AddAction("viewModel", { InputBinding::Key('V') });
	m_input.AddAction("nextView", { InputBinding::Key('C') });
}

std::string RendererSampleApplication::GetReportDetails()
{
	std::string text = "effects:";

	for (size_t i = 0; i < RendererSampleEffects::count; i++)
		if (m_effects.IsOn(static_cast<RendererEffect>(i)))
			text += std::string(" ") + RendererSampleEffects::GetInfo(static_cast<RendererEffect>(i)).name;

	if (m_areLinesShown)
		text += " lines";

	return text + (m_isViewModelShown ? ", view model on" : ", view model off");
}

void RendererSampleApplication::InitializeScene()
{
	RegisterSurfaceShaders();
	CreateMaterials();
	CreateEnvironment();

	CreateFlagStation(stationPositions[0]);
	CreateDissolveStation(stationPositions[1]);
	CreateCoreStation(stationPositions[2]);
	CreateShieldStation(stationPositions[3]);
	CreateCharacterStation(stationPositions[4]);
	CreateMeshStation();
	CreateInstanceStation();

	{
		CameraSettings settings;
		settings.aspectRatio = static_cast<float>(graphics.GetWidth()) / static_cast<float>(graphics.GetHeight());

		// windows which are narrower than 16:9 see more above and below, so that all stations stay inside
		constexpr float halfHeight = 0.52f; // tangent of half the angle, about 55 degrees in all
		settings.fovAngleY = 2.0f * std::atan(halfHeight * (std::max)(1.0f, 16.0f / 9.0f / settings.aspectRatio));

		m_camera = EntityFactory::CreateCamera(graphics, scene, views[0].position, { views[0].pitch, 0.0f, 0.0f }, &settings);
		SetView(m_startView);
	}

	m_effects.Create(graphics);

	if (!m_startEffects.empty())
	{
		std::istringstream names{ m_startEffects };
		std::string name;

		while (std::getline(names, name, ','))
		{
			const RendererEffect effect = RendererSampleEffects::Find(name);

			if (name == "all")
			{
				SetAllEffects(true);
				SetViewModel(true);
				m_areLinesShown = true;
			}
			else if (name == "lines")
				m_areLinesShown = true;
			else if (name == "viewmodel")
				SetViewModel(true);
			else
			{
				THROW_INTERNAL_ERROR_IF("\"-effects\" needs all or names like snow,outline,lines,viewmodel", effect == RendererEffect::Count);

				m_effects.Set(graphics, effect, true);
			}
		}
	}
}

void RendererSampleApplication::SetView(unsigned int view)
{
	m_view = view;

	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(m_camera);
	transform.SetPosition(views[view].position);
	transform.SetEulerRotation({ views[view].pitch, 0.0f, 0.0f });

	if (FreeCameraComponent* freeCamera = registry.TryGet<FreeCameraComponent>(m_camera))
	{
		freeCamera->pitch = views[view].pitch;
		freeCamera->yaw = 0.0f;
	}

	scene.ResetTemporalHistory();
}

// destroyed while it is hidden
void RendererSampleApplication::SetViewModel(bool isShown)
{
	if (isShown == m_isViewModelShown)
		return;

	m_isViewModelShown = isShown;

	if (isShown)
		CreateViewModel();
	else
		scene.DestroyEntity(m_viewModel);
}

void RendererSampleApplication::CreateViewModel()
{
	Registry& registry = scene.GetRegistry();

	m_viewModel = scene.CreateEntity("Gadget");
	registry.Add<ViewModelComponent>(m_viewModel);
	scene.SetParent(m_viewModel, m_camera);

	TransformComponent& transform = registry.Get<TransformComponent>(m_viewModel);
	transform.SetPosition({ 0.23f, -0.17f, 0.43f });
	transform.SetEulerRotation({ -0.12f, -0.25f, 0.0f });

	const auto add = [&](Entity part) { scene.SetParent(part, m_viewModel); };

	add(EntityFactory::CreateCube(graphics, scene, "rendererSteel", { 0.045f, 0.045f, 0.22f }, { 0.0f, -0.01f, -0.06f }, EntityFactory::noRotation, "Gadget body"));
	add(EntityFactory::CreateCube(graphics, scene, "rendererDark", { 0.035f, 0.11f, 0.05f }, { 0.0f, -0.08f, -0.11f }, EntityFactory::noRotation, "Gadget grip"));

	for (const float side : { -0.04f, 0.04f })
		add(EntityFactory::CreateCube(graphics, scene, "rendererBrass", { 0.012f, 0.02f, 0.11f }, { side, -0.005f, 0.09f }, EntityFactory::noRotation, "Gadget prong"));

	add(EntityFactory::CreateSphere(graphics, scene, "rendererOrb", 0.062f, { 0.0f, 0.0f, 0.11f }, EntityFactory::noRotation, "Gadget orb"));
}

void RendererSampleApplication::SetAllEffects(bool isOn)
{
	for (size_t i = 0; i < RendererSampleEffects::count; i++)
		m_effects.Set(graphics, static_cast<RendererEffect>(i), isOn);
}

void RendererSampleApplication::AnimateStations(float deltaTime)
{
	m_time += deltaTime;

	// whole for a while, then gone for a short moment
	if (m_isDissolving)
		m_dissolve->SetParameter("amount", std::clamp(0.4f + 0.62f * std::sin(m_time * 0.7f), 0.0f, 1.0f));

	TransformComponent& cube = scene.GetRegistry().Get<TransformComponent>(m_shieldCube);
	cube.SetEulerRotation({ 0.5f, m_time * 0.6f, 0.3f });

	AnimateMeshStation(deltaTime);
	AnimateInstances();
}

void RendererSampleApplication::HandleKeys()
{
	for (size_t i = 0; i < RendererSampleEffects::count; i++)
	{
		const RendererEffect effect = static_cast<RendererEffect>(i);

		if (!m_input.IsPressed(window.input, RendererSampleEffects::GetInfo(effect).name))
			continue;

		m_effects.Set(graphics, effect, !m_effects.IsOn(effect));
		m_selected = effect;
	}

	if (m_selected != RendererEffect::Count)
	{
		const float step = RendererSampleEffects::GetInfo(m_selected).maximum * 0.1f;

		if (m_input.IsPressed(window.input, "weaker"))
			m_effects.SetStrength(m_selected, m_effects.GetStrength(m_selected) - step);

		if (m_input.IsPressed(window.input, "stronger"))
			m_effects.SetStrength(m_selected, m_effects.GetStrength(m_selected) + step);
	}

	if (m_input.IsPressed(window.input, "allOff"))
		SetAllEffects(false);

	if (m_input.IsPressed(window.input, "lines"))
		m_areLinesShown = !m_areLinesShown;

	if (m_input.IsPressed(window.input, "viewModel"))
		SetViewModel(!m_isViewModelShown);

	if (m_input.IsPressed(window.input, "nextView"))
		SetView((m_view + 1) % static_cast<unsigned int>(std::size(views)));
}

void RendererSampleApplication::RunDemo(float deltaTime)
{
	m_demoTime += deltaTime;

	const int step = static_cast<int>(m_demoTime / demoStepTime) % static_cast<int>(std::size(demoSteps));

	if (step == m_demoStep)
		return;

	m_demoStep = step;

	const DemoStep& current = demoSteps[step];

	if (current.view != m_view)
		SetView(current.view);

	for (size_t i = 0; i < RendererSampleEffects::count; i++)
		m_effects.Set(graphics, static_cast<RendererEffect>(i), (current.effects & (1u << i)) != 0);

	SetViewModel(current.showsViewModel);
	m_areLinesShown = current.showsLines;
}

void RendererSampleApplication::OnUpdate(float deltaTime)
{
	HandleKeys();

	if (m_isDemo)
		RunDemo(deltaTime);

	AnimateStations(deltaTime);
	DrawDebugLines();
	DrawPanel();
	DrawLabels();

	// after what may have changed them, and before the update of the scene uploads them
	m_effects.Update(graphics, scene, deltaTime, burst);
}

void RendererSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(static_cast<float>(graphics.GetWidth()) - 430.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(420.0f, 500.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Renderer sample"))
	{
		ImGui::Text("Passes of the application (keys 1 to 7, - and =, 0)");

		for (size_t i = 0; i < RendererSampleEffects::count; i++)
		{
			const RendererEffect effect = static_cast<RendererEffect>(i);
			const RendererSampleEffects::Info& info = RendererSampleEffects::GetInfo(effect);

			ImGui::PushID(static_cast<int>(i));

			bool isOn = m_effects.IsOn(effect);

			if (ImGui::Checkbox(info.description, &isOn))
			{
				m_effects.Set(graphics, effect, isOn);
				m_selected = effect;
			}

			float strength = m_effects.GetStrength(effect);

			ImGui::SetNextItemWidth(220.0f);

			if (ImGui::SliderFloat(info.stage, &strength, 0.0f, info.maximum, "%.2f"))
				m_effects.SetStrength(effect, strength);

			ImGui::PopID();
		}

		ImGui::Separator();
		ImGui::Text("Surface shaders");

		ImGui::Checkbox("the ball dissolves by itself", &m_isDissolving);

		if (!m_isDissolving)
		{
			float amount = m_dissolve->GetParameter("amount").x;

			if (ImGui::SliderFloat("dissolved", &amount, 0.0f, 1.0f))
				m_dissolve->SetParameter("amount", amount);
		}

		{
			float amplitude = m_flag->GetParameter("amplitude").x;

			if (ImGui::SliderFloat("flag waves", &amplitude, 0.0f, 0.3f))
				m_flag->SetParameter("amplitude", amplitude);

			float glow = m_core->GetParameter("glowStrength").x;

			if (ImGui::SliderFloat("core glow", &glow, 0.0f, 3.0f))
				m_core->SetParameter("glowStrength", glow);
		}

		ImGui::Checkbox("debug lines (8)", &m_areLinesShown);

		bool hasViewModel = m_isViewModelShown;

		if (ImGui::Checkbox("view model (V)", &hasViewModel))
			SetViewModel(hasViewModel);

		if (ImGui::Button("next view (C)"))
			SetView((m_view + 1) % static_cast<unsigned int>(std::size(views)));

		ImGui::SameLine();
		ImGui::Text("%s", views[m_view].name);
	}

	ImGui::End();
}

// under each station what it shows
void RendererSampleApplication::DrawLabels()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	const CameraComponent& camera = scene.GetActiveCameraComponent();
	const DirectX::XMMATRIX viewProjection = DirectX::XMMatrixMultiply(camera.view, camera.projection);

	const auto label = [&](DirectX::XMFLOAT3 position, const char* text)
		{
			DirectX::XMFLOAT4 clip;
			DirectX::XMStoreFloat4(&clip, DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&position), viewProjection));

			if (clip.w <= 0.1f)
				return;

			const float x = (0.5f + 0.5f * clip.x / clip.w) * static_cast<float>(graphics.GetWidth());
			const float y = (0.5f - 0.5f * clip.y / clip.w) * static_cast<float>(graphics.GetHeight());
			const ImVec2 size = ImGui::CalcTextSize(text);

			ImGui::GetBackgroundDrawList()->AddText(ImVec2(x - size.x * 0.5f, y), IM_COL32(255, 255, 255, 220), text);
		};

	for (size_t i = 0; i < std::size(stations); i++)
		label({ stationPositions[i], 0.0f, -1.2f }, stations[i].label);

	label({ -5.5f, 1.55f, 3.5f }, "mesh made in code, vertex colors");
	label({ 0.0f, 1.85f, 4.0f }, "instances with own tint and data");
}

void RendererSampleApplication::DrawDebugLines()
{
	if (!m_areLinesShown)
		return;

	DebugDraw& debug = scene.GetDebugDraw();

	debug.Grid({ 0.0f, 0.01f, 0.0f }, 1.0f, 20, { .color = { 0.75f, 0.8f, 0.9f } });

	for (const float x : stationPositions)
		debug.BoundingBox(::BoundingBox({ x - 0.95f, 0.0f, -0.95f }, { x + 0.95f, 2.4f, 0.95f }), { .color = { 1.0f, 0.85f, 0.2f } });

	debug.Sphere({ -5.5f, 2.6f, 4.0f }, 1.0f, { .color = { 0.3f, 1.0f, 0.6f } });

	// at the character
	debug.Axes(DirectX::XMMatrixTranslation(stationPositions[4], 0.27f, 0.0f), 1.0f, { .depth = DebugDepth::AlwaysVisible });

	// where the light of the sun goes
	DirectX::XMFLOAT3 direction;
	DirectX::XMStoreFloat3(&direction, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f),
		DirectX::XMQuaternionRotationRollPitchYaw(0.85f, 0.55f, 0.0f)));

	const DirectX::XMFLOAT3 from = { -2.6f, 4.1f, 0.0f };
	const DirectX::XMFLOAT3 to = { from.x + direction.x * 2.0f, from.y + direction.y * 2.0f, from.z + direction.z * 2.0f };

	debug.Arrow(from, to, { .color = { 1.0f, 0.6f, 0.1f }, .depth = DebugDepth::AlwaysVisible });
}
