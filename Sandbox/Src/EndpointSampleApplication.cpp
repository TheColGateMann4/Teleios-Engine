#include "EndpointSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/EndpointComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/UiDocumentComponent.h"
#include "Scene/Systems/PhysicsSystem.h"
#include "Physics/PhysicsShape.h"
#include "System/Log.h"

namespace
{
	constexpr size_t maxLines = 8;

	// where the ball starts and where the trigger is
	constexpr DirectX::XMFLOAT3 ballStart = { 0.0f, 6.0f, 0.0f };
	constexpr DirectX::XMFLOAT3 doorCenter = { 0.0f, 2.5f, 0.0f };
	constexpr DirectX::XMFLOAT3 doorHalfExtents = { 1.5f, 0.75f, 1.5f };

	// a short tone which fades out, so that the sample needs no files
	std::shared_ptr<AudioClip> CreateTone(AudioSystem& audio, float frequency, float seconds)
	{
		constexpr unsigned int rate = 48000;
		std::vector<float> samples(static_cast<size_t>(seconds * rate));

		for (size_t i = 0; i < samples.size(); i++)
		{
			const float time = static_cast<float>(i) / rate;
			const float fade = (std::min)(1.0f, time / 0.005f) * (1.0f - time / seconds);

			samples[i] = 0.25f * fade * std::sin(time * frequency * DirectX::XM_2PI);
		}

		return audio.CreateClip(samples, 1, rate);
	}

	std::string GetLevelPath()
	{
		// beside the executable
		std::wstring executable(32768, L'\0');
		executable.resize(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));

		const std::u8string path = (std::filesystem::path(executable).parent_path() / "Endpoints.scene").u8string();

		return { path.begin(), path.end() };
	}
}

EndpointSampleApplication::EndpointSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_isDemo((" " + std::string(commandLine) + " ").find(" -demo ") != std::string::npos)
{
#ifdef _DEBUG
	ui.AddFolder("../../Sandbox/Ui");
#else
	ui.AddFolder("Ui");
#endif
}

void EndpointSampleApplication::InitializeScene()
{
	const std::string path = GetLevelPath();
	WriteLevel(path);
	SceneFile::LoadFromFile(scene, std::filesystem::path(reinterpret_cast<const char8_t*>(path.c_str())), { &graphics, physics.get(), audio.get() });

	// after the load, which brings the settings of the file
	{
		SceneEnvironment& environment = scene.GetEnvironment();
		environment.ambientSky = { 0.25f, 0.3f, 0.4f };
		environment.ambientGround = { 0.12f, 0.1f, 0.08f };
		environment.sky.mode = SkyMode::Gradient;
	}

	EntityFactory::CreateDirectionalLight(scene, { 0.75f, 0.6f, 0.0f }, { 3.0f, 2.8f, 2.6f });
	scene.SetActiveCamera(EntityFactory::CreateCamera(graphics, scene, { 0.0f, 4.0f, -10.0f }, { 0.15f, 0.0f, 0.0f }));

	m_hoverSound = CreateTone(*audio, 880.0f, 0.05f);
	m_clickSound = CreateTone(*audio, 440.0f, 0.12f);
	m_openSound = CreateTone(*audio, 660.0f, 0.3f);

	// the scene names its menu, the application loads and shows it
	m_document = sceneUi.GetDocument(scene.FindEntity("Menu"));

	// one listener for the sounds of all of the menu, by the kind of what happened
	m_subscriptions.push_back(events.Listen("menu/*", [this](const EndpointEvent& event) { PlayMenuSound(event); }));

	// the game knows the names of the files, nothing else of them
	m_subscriptions.push_back(events.Listen("cellar/*", [this](const EndpointEvent& event)
		{
			AddLine(event.name + ": " + scene.GetDisplayName(event.other) + ", " + event.GetString("item", "no item"));
		}));

	m_subscriptions.push_back(events.Listen("menu/drop", [this](const EndpointEvent& event)
		{
			// it is also hovered and focused
			if (event.kind != EndpointKind::UiClick)
				return;

			AddLine(event.name + ": " + std::to_string(event.GetInteger("count", 1)) + " for " + m_player);
			DropBall();
		}));

	m_subscriptions.push_back(events.Listen("menu/name", [this](const EndpointEvent& event)
		{
			if (event.kind != EndpointKind::UiChange)
				return;

			m_player = event.GetString("value");
			AddLine(event.name + ": " + m_player);
		}));

	for (const std::string& name : events.GetUnmatched())
		Log::Write(LogLevel::Warning, "endpoints", "nothing declares " + name);
}

void EndpointSampleApplication::WriteLevel(const std::string& path)
{
	// without graphics, as an editor or a tool can
	const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
	Scene level;

	level.AddMaterialData("floor", Material::DescribeColored({ 0.35f, 0.38f, 0.42f }, 0.8f, 0.0f));
	level.AddMaterialData("ball", Material::DescribeColored({ 0.9f, 0.45f, 0.08f }, 0.4f, 0.1f));

	{
		PrimitiveDescription description;
		description.type = PrimitiveType::Box;
		description.halfExtents = { 6.0f, 0.25f, 6.0f };

		const Entity floor = EntityFactory::CreatePrimitive(level, "floor", description, { 0.0f, -0.25f, 0.0f }, EntityFactory::noRotation, "Floor");

		PhysicsBodyDescription body;
		body.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 6.0f, 0.25f, 6.0f });
		body.motionType = PhysicsMotionType::Static;
		level.AddPhysicsBody(floor, *world, body);
	}

	{
		const Entity door = level.CreateEntity("Door");
		level.GetRegistry().Get<TransformComponent>(door).SetPosition(doorCenter);

		PhysicsBodyDescription body;
		body.shape = std::make_shared<PhysicsBoxShape>(doorHalfExtents);
		body.motionType = PhysicsMotionType::Static;
		body.isTrigger = true;
		level.AddPhysicsBody(door, *world, body);

		EndpointComponent component;
		component.endpoints = { { EndpointKind::TriggerEnter, "cellar/door" }, { EndpointKind::TriggerExit, "cellar/left" } };
		component.values = { { "item", "key" } };
		level.GetRegistry().Add<EndpointComponent>(door, std::move(component));
	}

	{
		PrimitiveDescription description;
		description.type = PrimitiveType::Sphere;
		description.radius = 0.4f;

		const Entity ball = EntityFactory::CreatePrimitive(level, "ball", description, ballStart, EntityFactory::noRotation, "Ball");

		PhysicsBodyDescription body;
		body.shape = std::make_shared<PhysicsSphereShape>(0.4f);
		body.restitution = 0.4f;
		level.AddPhysicsBody(ball, *world, body);
	}

	// the document is found in the folders which the application added
	level.GetRegistry().Add<UiDocumentComponent>(level.CreateEntity("Menu"), UiDocumentComponent{ "endpoints.rml" });

	const SceneSaveResult saved = SceneFile::SaveToFile(level, std::filesystem::path(reinterpret_cast<const char8_t*>(path.c_str())));

	for (const std::string& issue : saved.issues)
		Log::Write(LogLevel::Warning, "endpoints", issue);
}

void EndpointSampleApplication::DropBall()
{
	const Entity ball = scene.FindEntity("Ball");

	if (!ball.IsNull())
		PhysicsSystem::Teleport(scene.GetRegistry(), ball, ballStart, EntityFactory::noRotation);
}

void EndpointSampleApplication::PlayMenuSound(const EndpointEvent& event)
{
	std::shared_ptr<AudioClip> clip;
	const char* name = "";

	if (event.kind == EndpointKind::UiHoverStart || event.kind == EndpointKind::UiFocus)
	{
		clip = m_hoverSound;
		name = "hover";
	}
	else if (event.kind == EndpointKind::UiClick)
	{
		clip = m_clickSound;
		name = "click";
	}
	else if (event.kind == EndpointKind::UiShow)
	{
		clip = m_openSound;
		name = "open";
	}
	else
		return;

	AudioSourceDescription description;
	description.isSpatial = false;
	audio->PlayOneShot(std::move(clip), description);

	Log::Write(LogLevel::Info, "endpoints", "sound " + std::string(name) + " for " + event.name);
}

void EndpointSampleApplication::AddLine(const std::string& text)
{
	Log::Write(LogLevel::Info, "endpoints", text);

	m_lines.push_back(text);

	if (m_lines.size() > maxLines)
		m_lines.erase(m_lines.begin());

	UiElement log = m_document.Find("log");
	log.SetContent("");

	for (const std::string& line : m_lines)
		log.AppendChild("p").SetText(line);
}

void EndpointSampleApplication::OnUpdate(float deltaTime)
{
	// the trigger has no mesh
	scene.GetDebugDraw().Box(doorCenter, doorHalfExtents, EntityFactory::noRotation);

	if (!m_isDemo)
		return;

	// the first frame takes as long as loading
	m_time += (std::min)(deltaTime, 0.1f);

	// what a player would do, which emits as from their hand
	if (m_demoStep == 0 && m_time > 1.5f)
	{
		m_document.Find("name").Focus();
		ui.CommitComposition("Ada");
		m_demoStep++;
	}
	else if (m_demoStep == 1 && m_time > 2.0f)
	{
		// as a mouse which moves onto the button
		const UiBounds bounds = m_document.Find("drop").GetBounds();
		window.input.SetMousePosition({ static_cast<SHORT>(bounds.x + bounds.width * 0.5f), static_cast<SHORT>(bounds.y + bounds.height * 0.5f) });
		m_demoStep++;
	}
	else if (m_demoStep == 2 && m_time > 2.5f)
	{
		m_document.Find("drop").Click();
		m_demoStep++;
	}
}
