#include "OutdoorSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Macros/ErrorMacros.h"

#include <imgui.h>

#include <charconv>

namespace
{
	// lamps are lit while the sun is lower than this, the sine of its elevation
	constexpr float lampSunHeight = 0.08f;

	constexpr float lampHeight = 4.6f;
	constexpr unsigned int lampsPerSide = 10;
	constexpr float lampSpacing = 10.0f;

	const DirectX::XMFLOAT3 bulbColor = { 14.0f, 10.0f, 4.8f };
	const DirectX::XMFLOAT3 pointLampColor = { 26.0f, 18.0f, 9.5f };
	const DirectX::XMFLOAT3 spotLampColor = { 32.0f, 24.0f, 13.0f };

	// of the scripted camera
	const DirectX::XMFLOAT3 orbitTarget = { 0.0f, 1.5f, 12.0f };
	constexpr float orbitRadius = 27.0f;
	constexpr float orbitHeight = 9.0f;

	DayNightSettings GetDayNightSettings()
	{
		DayNightSettings settings;

		// the sun is behind the default camera, so the sides which it sees are lit
		settings.sunTilt = -DirectX::XM_PI / 5.0f;

		// brighter nights and dawns than the default, the picture is not tone mapped
		settings.moonLight = { 0.62f, 0.8f, 1.5f };
		settings.ambientSky = { { -0.2f, { 0.13f, 0.16f, 0.27f } }, { 0.0f, { 0.42f, 0.38f, 0.5f } }, { 0.4f, { 0.35f, 0.43f, 0.58f } } };
		settings.ambientGround = { { -0.2f, { 0.07f, 0.08f, 0.12f } }, { 0.0f, { 0.24f, 0.19f, 0.18f } }, { 0.4f, { 0.22f, 0.19f, 0.15f } } };

		return settings;
	}

	// value after "-hour", nothing without it
	std::optional<float> GetStartHour(std::string_view commandLine)
	{
		constexpr std::string_view argument = "-hour";

		const size_t found = commandLine.find(argument);

		if (found == std::string_view::npos)
			return std::nullopt;

		size_t begin = found + argument.size();

		while (begin < commandLine.size() && commandLine[begin] == ' ')
			begin++;

		float hour = 0.0f;
		const std::from_chars_result result = std::from_chars(commandLine.data() + begin, commandLine.data() + commandLine.size(), hour);

		THROW_INTERNAL_ERROR_IF("\"-hour\" needs a number from 0 to 24", result.ec != std::errc{} || !(hour >= 0.0f && hour <= 24.0f));

		return hour;
	}
}

OutdoorSampleApplication::OutdoorSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine)
	:
	Application(width, height, name),
	m_cycle(GetDayNightSettings()),
	m_isOrbiting(std::string_view(commandLine).find("-orbit") != std::string_view::npos)
{
	if (const std::optional<float> hour = GetStartHour(commandLine))
	{
		m_cycle.GetSettings().hour = *hour;
		// "-move-sun" lets the day go on from there
		m_cycle.GetSettings().paused = std::string_view(commandLine).find("-move-sun") == std::string_view::npos;
	}
}

void OutdoorSampleApplication::InitializeScene()
{
	m_camera = EntityFactory::CreateCamera(graphics, scene, { -7.0f, 7.5f, -15.0f }, { 0.24f, 0.22f, 0.0f });

	// the sun has to be created before the moon
	m_sun = EntityFactory::CreateDirectionalLight(scene, { 1.0f, 0.0f, 0.0f });
	m_moon = EntityFactory::CreateDirectionalLight(scene, { -1.0f, 0.0f, 0.0f });

	SceneEnvironment& environment = scene.GetEnvironment();
	// highlights are compressed instead of cut off, and what is brighter than white glows
	{
		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.toneMapping = ToneMapping::Neutral;
		postProcess.bloom.enabled = true;
		postProcess.bloom.threshold = 1.0f;
		postProcess.bloom.knee = 0.2f; // nothing of the daylight scene glows
		postProcess.bloom.intensity = 0.5f;
		postProcess.bloom.scatter = 0.85f;
		postProcess.ambientOcclusion.enabled = true;
		postProcess.ambientOcclusion.radius = 1.0f;
	}
	environment.sky.mode = SkyMode::Gradient;
	environment.fog.enabled = true;
	environment.fog.density = 0.009f;
	environment.fog.startDistance = 25.0f;
	environment.fog.heightFalloff = 0.07f;

	CreateMaterials();
	CreateStreet();
	CreateGlass();
	CreateMovingObjects();

	for (unsigned int i = 0; i < lampsPerSide; i++)
	{
		const float z = -2.0f + lampSpacing * float(i);

		CreateLampPost(-1.0f, z, false);
		CreateLampPost(1.0f, z + lampSpacing * 0.5f, true);
	}

	m_cycle.Update(scene, m_sun, m_moon, 0.0f);
	UpdateLamps();
	UpdateMovingObjects();
}

void OutdoorSampleApplication::CreateMaterials()
{
	const auto add = [this](const char* name, DirectX::XMFLOAT3 color, float roughness, float metalness = 0.0f, float opacity = 1.0f)
		{
			scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness, opacity));
		};

	add("outdoorGround", { 0.36f, 0.4f, 0.3f }, 0.95f);
	add("outdoorRoad", { 0.2f, 0.2f, 0.22f }, 0.85f);
	add("outdoorLine", { 0.85f, 0.82f, 0.6f }, 0.8f);
	add("outdoorBrick", { 0.66f, 0.36f, 0.26f }, 0.85f);
	add("outdoorPlaster", { 0.72f, 0.66f, 0.52f }, 0.9f);
	add("outdoorConcrete", { 0.5f, 0.55f, 0.62f }, 0.8f);
	add("outdoorStone", { 0.75f, 0.73f, 0.68f }, 0.7f);
	add("outdoorWindow", { 0.07f, 0.1f, 0.15f }, 0.2f, 0.4f);
	add("outdoorMetal", { 0.12f, 0.13f, 0.14f }, 0.5f, 0.3f);
	add("outdoorRed", { 0.8f, 0.16f, 0.1f }, 0.5f);
	add("outdoorYellow", { 0.85f, 0.62f, 0.08f }, 0.5f);
	add("outdoorBlue", { 0.1f, 0.35f, 0.75f }, 0.5f);
	add("outdoorGlassRed", { 0.9f, 0.08f, 0.05f }, 0.08f, 0.0f, 0.4f);
	add("outdoorGlassGreen", { 0.05f, 0.8f, 0.2f }, 0.08f, 0.0f, 0.4f);
	add("outdoorGlassBlue", { 0.08f, 0.3f, 0.95f }, 0.08f, 0.0f, 0.4f);
}

Entity OutdoorSampleApplication::AddBox(const char* material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position)
{
	return EntityFactory::CreateCube(graphics, scene, material, size, position);
}

void OutdoorSampleApplication::CreateStreet()
{
	AddBox("outdoorGround", { 200.0f, 1.0f, 220.0f }, { 0.0f, -0.5f, 65.0f });

	// thick enough above the ground to not fight with it far away
	AddBox("outdoorRoad", { 9.0f, 0.1f, 200.0f }, { 0.0f, 0.0f, 65.0f });

	for (float z = -30.0f; z < 160.0f; z += 6.0f)
		AddBox("outdoorLine", { 0.18f, 0.04f, 2.5f }, { 0.0f, 0.06f, z });

	// rows of small boxes, which show the fog and the cascades
	{
		constexpr const char* materials[] = { "outdoorRed", "outdoorYellow", "outdoorBlue" };

		for (unsigned int i = 0; i <= 52; i++)
		{
			const float z = -6.0f + 3.0f * float(i);

			for (const float side : { -1.0f, 1.0f })
				AddBox(materials[i % 3], { 0.7f, 0.7f, 0.7f }, { side * 7.5f, 0.35f, z });
		}
	}

	// buildings
	{
		constexpr const char* materials[] = { "outdoorBrick", "outdoorPlaster", "outdoorConcrete" };
		constexpr float heights[] = { 9.0f, 13.0f, 7.0f, 15.0f, 10.0f, 12.0f };

		for (unsigned int i = 0; i < 6; i++)
		{
			const float z = 14.0f + 22.0f * float(i);

			CreateBuilding({ 9.0f, heights[i], 13.0f }, { -16.0f, z }, materials[i % 3]);
			CreateBuilding({ 9.0f, heights[5 - i], 13.0f }, { 16.0f, z + 6.0f }, materials[(i + 1) % 3]);
		}

		CreateBuilding({ 14.0f, 30.0f, 10.0f }, { -6.0f, 155.0f }, "outdoorConcrete");
	}

	// colonnade
	for (unsigned int i = 0; i < 5; i++)
		AddBox("outdoorStone", { 0.6f, 4.0f, 0.6f }, { -11.0f, 2.0f, -8.0f + 3.0f * float(i) });

	AddBox("outdoorStone", { 1.0f, 0.5f, 13.0f }, { -11.0f, 4.25f, -2.0f });

	// pillars on the other side
	for (unsigned int i = 0; i < 3; i++)
		AddBox("outdoorStone", { 0.9f, 3.0f + float(i), 0.9f }, { 10.5f + 2.0f * float(i), 1.5f + 0.5f * float(i), -3.0f + 1.5f * float(i) });
}

void OutdoorSampleApplication::CreateBuilding(DirectX::XMFLOAT3 size, DirectX::XMFLOAT2 position, const char* material)
{
	AddBox(material, size, { position.x, size.y * 0.5f, position.y });
	AddBox("outdoorStone", { size.x + 0.4f, 0.3f, size.z + 0.4f }, { position.x, size.y + 0.15f, position.y });

	// windows towards the road and towards the camera, half inside of the wall
	const float roadSide = position.x < 0.0f ? position.x + size.x * 0.5f : position.x - size.x * 0.5f;
	const float frontSide = position.y - size.z * 0.5f;

	for (float height = 1.7f; height + 1.0f < size.y; height += 3.0f)
	{
		for (float offset = -size.z * 0.5f + 2.0f; offset <= size.z * 0.5f - 1.5f; offset += 3.0f)
			AddBox("outdoorWindow", { 0.1f, 1.6f, 1.2f }, { roadSide, height, position.y + offset });

		for (float offset = -size.x * 0.5f + 1.5f; offset <= size.x * 0.5f - 1.0f; offset += 3.0f)
			AddBox("outdoorWindow", { 1.2f, 1.6f, 0.1f }, { position.x + offset, height, frontSide });
	}
}

void OutdoorSampleApplication::CreateLampPost(float side, float z, bool isSpot)
{
	const float poleX = side * 5.6f;
	const float headX = side * 4.4f;

	AddBox("outdoorMetal", { 0.16f, lampHeight, 0.16f }, { poleX, lampHeight * 0.5f, z });
	AddBox("outdoorMetal", { 1.3f, 0.1f, 0.1f }, { (poleX + headX) * 0.5f, lampHeight, z });
	AddBox("outdoorMetal", { 0.55f, 0.16f, 0.55f }, { headX, lampHeight, z });

	Lamp lamp;
	lamp.position = { headX, lampHeight - 0.28f, z };
	lamp.isSpot = isSpot;

	m_lamps.push_back(lamp);
}

void OutdoorSampleApplication::CreateGlass()
{
	// one behind the other, so their order shows
	AddBox("outdoorGlassRed", { 2.4f, 2.6f, 0.06f }, { -3.4f, 1.4f, -1.0f });
	AddBox("outdoorGlassGreen", { 2.4f, 2.6f, 0.06f }, { -2.2f, 1.4f, 1.0f });
	AddBox("outdoorGlassBlue", { 2.4f, 2.6f, 0.06f }, { -1.0f, 1.4f, 3.0f });

	// in front of a lamp on the other side of the road
	AddBox("outdoorGlassBlue", { 0.06f, 2.4f, 2.4f }, { 3.2f, 1.3f, 3.0f });
}

void OutdoorSampleApplication::CreateMovingObjects()
{
	// a car, whose parts follow the body
	{
		m_car = AddBox("outdoorBlue", { 1.8f, 0.7f, 3.8f }, { 2.0f, 0.75f, 20.0f });

		const Entity cabin = AddBox("outdoorWindow", { 1.6f, 0.6f, 1.9f }, { 0.0f, 0.65f, -0.3f });
		scene.SetParent(cabin, m_car);

		for (const float x : { -0.9f, 0.9f })
			for (const float z : { -1.2f, 1.2f })
				scene.SetParent(AddBox("outdoorMetal", { 0.25f, 0.6f, 0.6f }, { x, -0.4f, z }), m_car);
	}

	// a bar which turns on a pole
	AddBox("outdoorStone", { 0.4f, 2.4f, 0.4f }, { 3.0f, 1.2f, -4.0f });
	m_rotor = AddBox("outdoorYellow", { 3.6f, 0.25f, 0.35f }, { 3.0f, 2.55f, -4.0f });

	for (unsigned int i = 0; i < 3; i++)
		m_orbiters.push_back(EntityFactory::CreateSphere(graphics, scene, i == 0 ? "outdoorRed" : (i == 1 ? "outdoorYellow" : "outdoorStone"), 0.8f, { 0.0f, 2.0f, 9.0f }));
}

void OutdoorSampleApplication::OnUpdate(float deltaTime)
{
	m_time += deltaTime;

	DrawPanel();

	m_cycle.Update(scene, m_sun, m_moon, deltaTime);

	UpdateLamps();
	UpdateMovingObjects();

	if (m_isOrbiting)
		UpdateCameraOrbit();
}

void OutdoorSampleApplication::UpdateLamps()
{
	bool lit = m_lampMode == LampMode::On;

	// the light of the sun travels downwards while it is up
	if (m_lampMode == LampMode::Automatic)
		lit = -m_cycle.Evaluate(m_cycle.GetSettings().hour).sunDirection.y < lampSunHeight;

	if (lit != m_areLampsLit)
		SetLamps(lit);
}

// lamps which are off have no lights at all, lights with a black color would still be shaded and get shadow maps
void OutdoorSampleApplication::SetLamps(bool lit)
{
	Registry& registry = scene.GetRegistry();

	for (Lamp& lamp : m_lamps)
	{
		if (!lit)
		{
			scene.DestroyEntity(lamp.light);
			scene.DestroyEntity(lamp.bulb);
			continue;
		}

		if (lamp.isSpot)
		{
			lamp.light = EntityFactory::CreateSpotLight(scene, lamp.position, { DirectX::XM_PIDIV2, 0.0f, 0.0f }, spotLampColor);

			SpotLightComponent& light = registry.Get<SpotLightComponent>(lamp.light);
			light.range = 14.0f;
			light.innerAngle = DirectX::XMConvertToRadians(35.0f);
			light.outerAngle = DirectX::XMConvertToRadians(60.0f);
		}
		else
		{
			lamp.light = scene.CreateEntity("LampLight");
			registry.Get<TransformComponent>(lamp.light).SetPosition(lamp.position);

			PointLightComponent& light = registry.Add<PointLightComponent>(lamp.light);
			light.color = pointLampColor;
			light.range = 16.0f;
		}

		// the visible bulb is the ball of a point light which reaches nothing, brighter than white so that it glows
		{
			lamp.bulb = EntityFactory::CreatePointLight(graphics, scene, lamp.position, bulbColor);

			PointLightComponent& bulb = registry.Get<PointLightComponent>(lamp.bulb);
			bulb.range = 0.01f;
			bulb.castsShadows = false;
		}
	}

	m_areLampsLit = lit;
}

void OutdoorSampleApplication::UpdateMovingObjects()
{
	Registry& registry = scene.GetRegistry();

	// back and forth on the right half of the road
	registry.Get<TransformComponent>(m_car).SetPosition({ 2.0f, 0.75f, 30.0f + 22.0f * std::sin(m_time * 0.25f) });

	registry.Get<TransformComponent>(m_rotor).SetEulerRotation({ 0.0f, std::fmod(m_time * 0.8f, DirectX::XM_2PI), 0.0f });

	for (size_t i = 0; i < m_orbiters.size(); i++)
	{
		const float angle = std::fmod(m_time * 0.6f, DirectX::XM_2PI) + DirectX::XM_2PI * float(i) / float(m_orbiters.size());

		registry.Get<TransformComponent>(m_orbiters[i]).SetPosition({ -1.0f + 2.8f * std::cos(angle), 2.2f + 0.5f * std::sin(2.0f * angle), 9.0f + 2.8f * std::sin(angle) });
	}
}

// swings around the start of the street, without ever leaving it
void OutdoorSampleApplication::UpdateCameraOrbit()
{
	const float angle = 0.45f * std::sin(0.2f * m_time + 1.5f);

	const DirectX::XMFLOAT3 position = { orbitTarget.x + orbitRadius * std::sin(angle), orbitHeight, orbitTarget.z - orbitRadius * std::cos(angle) };

	const float pitch = std::atan2(position.y - orbitTarget.y, orbitRadius);

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(m_camera);
	transform.SetPosition(position);
	transform.SetEulerRotation({ pitch, -angle, 0.0f });
}

void OutdoorSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 370.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(360.0f, 250.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Outdoor sample"))
	{
		DayNightSettings& settings = m_cycle.GetSettings();

		ImGui::SliderFloat("hour", &settings.hour, 0.0f, 24.0f, "%.2f");
		ImGui::SliderFloat("seconds per day", &settings.dayLength, 10.0f, 1200.0f, "%.0f", ImGuiSliderFlags_Logarithmic);
		ImGui::Checkbox("pause", &settings.paused);
		ImGui::Checkbox("fog", &scene.GetEnvironment().fog.enabled);

		int mode = static_cast<int>(m_lampMode);

		if (ImGui::Combo("lamps", &mode, "Automatic\0On\0Off\0"))
			m_lampMode = static_cast<LampMode>(mode);

		ImGui::Separator();
		ImGui::Text("Lamps lit: %zu", m_areLampsLit ? m_lamps.size() : size_t(0));
		ImGui::Text("Point lights: %u, with the bulbs", scene.GetPointLightCount());
		ImGui::Text("Spot lights: %zu", scene.GetRegistry().Count<SpotLightComponent>());
		ImGui::Text("Shadow views: %zu", scene.GetShadowViews().size());
		ImGui::Checkbox("orbit camera", &m_isOrbiting);
	}

	ImGui::End();
}
