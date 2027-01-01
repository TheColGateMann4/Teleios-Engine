#include "UiSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/CameraRenderTargetComponent.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace
{
	constexpr size_t backpackSlots = 72;
	constexpr size_t chestSlots = 240;
	constexpr int kindCount = 8;
	constexpr size_t maxMessages = 6;

	constexpr const char* itemNames[kindCount] = { "Ruby", "Emerald", "Sapphire", "Gold coin", "Potion", "Crystal", "Orb", "Stone" };

	struct Color
	{
		float r, g, b;
	};

	constexpr Color itemColors[kindCount] = {
		{ 0.9f, 0.2f, 0.25f }, { 0.2f, 0.8f, 0.4f }, { 0.25f, 0.45f, 0.95f }, { 0.95f, 0.75f, 0.2f },
		{ 0.85f, 0.3f, 0.8f }, { 0.4f, 0.85f, 0.9f }, { 0.95f, 0.55f, 0.2f }, { 0.55f, 0.55f, 0.6f } };

	// the messages show that Japanese lines break between characters, and Korean ones at spaces
	constexpr const char* messages[] =
	{
		"You picked up a ruby.",
		"古い扉の向こうから、かすかな風の音が聞こえてきます。「先へ進みますか、それとも引き返しますか」",
		"오래된 문 너머에서 희미한 바람 소리가 들려옵니다. 계속 나아가시겠습니까?",
		"Quest updated: find the keeper of the lighthouse before the night falls over the harbour.",
		"新しい依頼が届きました。港の灯台守を日が暮れる前に見つけてください。",
		"체력이 회복되었습니다."
	};

	// value after an argument, empty without it
	std::string_view GetArgument(std::string_view commandLine, std::string_view argument)
	{
		const size_t found = commandLine.find(argument);

		if (found == std::string_view::npos)
			return {};

		const size_t begin = (std::min)(commandLine.find_first_not_of(' ', found + argument.size()), commandLine.size());
		const size_t end = (std::min)(commandLine.find(' ', begin), commandLine.size());

		return commandLine.substr(begin, end - begin);
	}

	// a cut gem in a square of 'size' pixels, straight alpha
	std::vector<std::byte> DrawIcon(unsigned int size, int kind)
	{
		std::vector<std::byte> pixels(static_cast<size_t>(size) * size * 4);
		const float half = 0.5f * static_cast<float>(size);

		for (unsigned int y = 0; y < size; y++)
			for (unsigned int x = 0; x < size; x++)
			{
				const float u = (static_cast<float>(x) + 0.5f - half) / half;
				const float v = (static_cast<float>(y) + 0.5f - half) / half;

				// each kind has another outline
				const float round = std::hypot(u, v);
				const float diamond = std::abs(u) + std::abs(v);
				const float square = (std::max)(std::abs(u), std::abs(v));
				const float distance = kind % 3 == 0 ? diamond : (kind % 3 == 1 ? round * 1.15f : (square * 0.7f + round * 0.5f));

				const float alpha = std::clamp((0.92f - distance) * half + 0.5f, 0.0f, 1.0f);
				const float light = 0.75f - 0.35f * (u + v) * 0.5f + (distance < 0.45f ? 0.2f : 0.0f);
				const Color& color = itemColors[kind];
				std::byte* pixel = pixels.data() + (static_cast<size_t>(y) * size + x) * 4;

				pixel[0] = static_cast<std::byte>(std::clamp(color.r * light, 0.0f, 1.0f) * 255.0f);
				pixel[1] = static_cast<std::byte>(std::clamp(color.g * light, 0.0f, 1.0f) * 255.0f);
				pixel[2] = static_cast<std::byte>(std::clamp(color.b * light, 0.0f, 1.0f) * 255.0f);
				pixel[3] = static_cast<std::byte>(alpha * 255.0f);
			}

		return pixels;
	}
}

UiSampleApplication::UiSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_startScreen(GetArgument(commandLine, "-screen "))
{
	const std::string_view scale = GetArgument(commandLine, "-ui-scale ");

	if (!scale.empty())
	{
		const std::from_chars_result result = std::from_chars(scale.data(), scale.data() + scale.size(), m_scale);

		THROW_INTERNAL_ERROR_IF("\"-ui-scale\" needs a number from 0.5 to 1.3", result.ec != std::errc{} || m_scale < 0.5f || m_scale > 1.3f);
	}

#ifdef _DEBUG
	ui.AddFolder("../../Sandbox/Ui");
#else
	ui.AddFolder("Ui");
#endif

	ui.SetScale(m_scale);
}

std::string UiSampleApplication::GetReportDetails()
{
	const UiDrawList& list = ui.GetDrawList();

	char text[128];
	std::snprintf(text, sizeof(text), "ui draws %zu, output %ux%u, ratio %.2f", list.commands.size(), list.width, list.height, ui.GetPixelRatio());

	std::string result = text;

	for (const UiMessage& message : ui.TakeMessages())
		if (message.severity != UiMessageSeverity::Info)
			result += ", ui message: " + message.text;

	return result;
}

void UiSampleApplication::InitializeScene()
{
	CreateWorld();
	CreateImages();
	CreateModels();
	CreateDocuments();
	CreateInventory();

	m_hud.Show();

	if (m_startScreen == "settings")
		Open(Screen::Settings);
	else if (m_startScreen == "hud")
		Open(Screen::Hud);
	else if (m_startScreen == "inventory")
		Open(Screen::Inventory);
	else if (m_startScreen == "list")
		Open(Screen::List);
	else
	{
		THROW_INTERNAL_ERROR_IF("\"-screen\" got an unknown name", !m_startScreen.empty() && m_startScreen != "menu");
		Open(Screen::Menu);
	}
}

void UiSampleApplication::CreateWorld()
{
	{
		SceneEnvironment& environment = scene.GetEnvironment();
		environment.ambientSky = { 0.25f, 0.3f, 0.4f };
		environment.ambientGround = { 0.12f, 0.1f, 0.08f };
		environment.sky.mode = SkyMode::Gradient;
	}

	scene.AddMaterial("uiFloor", Material::CreateTextured(graphics, "Assets/Images/brickwall.jpg", 0.85f, 0.0f));
	scene.AddMaterial("uiCube", Material::CreateColored(graphics, { 0.9f, 0.45f, 0.08f }, 0.4f, 0.1f));
	scene.AddMaterial("uiPillar", Material::CreateColored(graphics, { 0.15f, 0.35f, 0.7f }, 0.5f, 0.0f));

	EntityFactory::CreateCube(graphics, scene, "uiFloor", { 24.0f, 0.5f, 24.0f }, { 0.0f, -0.25f, 0.0f }, EntityFactory::noRotation, "Floor");

	for (int i = 0; i < 5; i++)
	{
		const float x = -6.0f + 3.0f * static_cast<float>(i);

		m_cubes.push_back(EntityFactory::CreateCube(graphics, scene, "uiCube", { 1.2f, 1.2f, 1.2f }, { x, 1.4f, 3.0f }));
		EntityFactory::CreateCube(graphics, scene, "uiPillar", { 0.6f, 3.0f, 0.6f }, { x, 1.5f, 8.0f });
	}

	EntityFactory::CreateDirectionalLight(scene, { 0.75f, 0.6f, 0.0f }, { 3.0f, 2.8f, 2.6f });
	EntityFactory::CreateCamera(graphics, scene, { 0.0f, 4.5f, -10.0f }, { 0.28f, 0.0f, 0.0f });

	// looks straight down, for the map
	{
		CameraSettings settings;
		settings.aspectRatio = 1.0f;
		settings.matchViewportAspect = false;

		const Entity camera = EntityFactory::CreateCamera(graphics, scene, { 0.0f, 14.0f, 2.0f }, { 1.5f, 0.0f, 0.0f }, &settings);

		CameraRenderTargetComponent& target = scene.GetRegistry().Add<CameraRenderTargetComponent>(camera);
		target.texture = RenderTexture::Create(graphics, 256, 256);

		ui.SetImage("map", target.texture, 256, 256);
	}
}

void UiSampleApplication::CreateImages()
{
	for (int kind = 0; kind < kindCount; kind++)
		ui.CreateImage("item" + std::to_string(kind), DrawIcon(128, kind), 128, 128);
}

// before the documents, which find their values while they load
void UiSampleApplication::CreateModels()
{
	m_menuModel = ui.CreateDataModel("menu");
	m_menuModel.SetNumber("scale", m_scale);
	m_menuModel.SetBool("crosshair", true);
	m_menuModel.SetString("color", "#ffffff");
	m_menuModel.SetString("name", "Player");

	m_menuModel.SetCommand("resume", [this](std::span<const UiValue>) { Open(Screen::Hud); });
	m_menuModel.SetCommand("openInventory", [this](std::span<const UiValue>) { Open(Screen::Inventory); });
	m_menuModel.SetCommand("openList", [this](std::span<const UiValue>) { Open(Screen::List); });
	m_menuModel.SetCommand("openSettings", [this](std::span<const UiValue>) { Open(Screen::Settings); });
	m_menuModel.SetCommand("closeSettings", [this](std::span<const UiValue>) { Open(Screen::Menu); });
	m_menuModel.SetCommand("quit", [this](std::span<const UiValue>) { RequestExit(0); });

	m_hudModel = ui.CreateDataModel("hud");
	m_hudModel.SetString("name", "Player");
	m_hudModel.SetBool("crosshair", true);
	m_hudModel.SetString("color", "#ffffff");
	m_hudModel.SetInteger("health", 100);
	m_hudModel.SetInteger("ammo", 30);
	m_hudModel.SetString("time", "0.0");
	m_hudModel.CreateList("messages", { "text" });

	for (const char* message : messages)
		m_hudModel.AddRow("messages", { std::string(message) });
}

void UiSampleApplication::CreateDocuments()
{
	m_hud = ui.LoadDocument("hud.rml");
	m_menu = ui.LoadDocument("menu.rml");
	m_inventory = ui.LoadDocument("inventory.rml");
	m_list = ui.LoadDocument("list.rml");

	m_menu.SetBackHandler([this]() { Open(m_screen == Screen::Settings ? Screen::Menu : Screen::Hud); });
	m_inventory.SetBackHandler([this]() { Open(Screen::Hud); });
	m_list.SetBackHandler([this]() { Open(Screen::Hud); });

	m_inventory.Find("close").On(UiEventType::Click, [this](UiEvent&) { Open(Screen::Hud); });
	m_list.Find("close").On(UiEventType::Click, [this](UiEvent&) { Open(Screen::Hud); });

	m_rows = ui.CreateVirtualList(m_list.Find("rows"), 40.0f,
		[](UiElement row)
		{
			row.SetContent("<div class=\"line focusable\"><img/><span class=\"title\"></span><span class=\"price\"></span></div>");
		},
		[](UiElement row, size_t index)
		{
			const int kind = static_cast<int>(index * 5 % kindCount);

			row.Query("img").SetAttribute("src", "image:item" + std::to_string(kind));
			row.Query(".title").SetText(std::to_string(index + 1) + ". " + itemNames[kind]);
			row.Query(".price").SetText(std::to_string(10 + index * 37 % 490));
		});

	m_rows->SetCount(1000);
	m_list.Find("count").SetText("Only the visible rows are elements");
}

void UiSampleApplication::CreateInventory()
{
	m_items.resize(backpackSlots + chestSlots);

	for (size_t i = 0; i < m_items.size(); i++)
		if ((i < backpackSlots ? i % 3 != 2 : i % 4 != 3) && i != 7)
			m_items[i] = { static_cast<int>((i * 7 + i / 5) % kindCount), 1 + static_cast<int>(i * 13 % 20) };

	UiElement containers[] = { m_inventory.Find("backpack"), m_inventory.Find("chest") };

	for (size_t i = 0; i < m_items.size(); i++)
	{
		UiElement slot = containers[i < backpackSlots ? 0 : 1].AppendChild("div");
		slot.SetClass("slot", true);
		slot.SetAttribute("index", std::to_string(i));
		m_slots.push_back(slot);
		FillSlot(i);
	}

	// one listener for each container, the events of the slots bubble up to it
	for (UiElement& container : containers)
	{
		// the slot which an element is in
		const auto findSlot = [](UiElement element)
			{
				while (element && !element.HasClass("slot"))
					element = element.GetParent();

				return element;
			};

		container.On(UiEventType::DragOver, [findSlot](UiEvent& event)
			{
				if (UiElement slot = findSlot(event.target))
					slot.SetClass("over", true);
			});

		container.On(UiEventType::DragOut, [findSlot](UiEvent& event)
			{
				if (UiElement slot = findSlot(event.target))
					slot.SetClass("over", false);
			});

		container.On(UiEventType::Drop, [this, findSlot](UiEvent& event)
			{
				const UiElement slot = findSlot(event.target);
				const UiElement source = findSlot(event.dragged);

				if (slot && source)
					MoveItem(std::stoul(source.GetAttribute("index")), std::stoul(slot.GetAttribute("index")));
			});
	}
}

void UiSampleApplication::FillSlot(size_t slot)
{
	const Item& item = m_items[slot];
	UiElement element = m_slots[slot];

	if (item.kind < 0)
	{
		element.SetContent("");
		return;
	}

	const std::string tooltip = std::string(itemNames[item.kind]) + ", " + std::to_string(item.count);

	element.SetContent("<div class=\"item focusable\" tooltip=\"" + tooltip + "\"><img src=\"image:item" + std::to_string(item.kind)
		+ "\"/><span>" + std::to_string(item.count) + "</span></div>");
}

void UiSampleApplication::MoveItem(size_t from, size_t to)
{
	m_slots[to].SetClass("over", false);

	if (from == to)
		return;

	// the same kind is put together, others change places
	if (m_items[to].kind == m_items[from].kind)
	{
		m_items[to].count += m_items[from].count;
		m_items[from] = {};
	}
	else
		std::swap(m_items[from], m_items[to]);

	FillSlot(from);
	FillSlot(to);
}

void UiSampleApplication::Open(Screen screen)
{
	m_screen = screen;

	const bool isMenu = screen == Screen::Menu || screen == Screen::Settings;

	if (isMenu)
	{
		m_menu.Find("main").SetVisible(screen == Screen::Menu);
		m_menu.Find("settings").SetVisible(screen == Screen::Settings);
		m_menu.Show(true);
	}
	else
		m_menu.Hide();

	if (screen == Screen::Inventory)
		m_inventory.Show(true);
	else
		m_inventory.Hide();

	if (screen == Screen::List)
		m_list.Show(true);
	else
		m_list.Hide();
}

void UiSampleApplication::AddMessage()
{
	m_hudModel.RemoveRow("messages", 0);
	m_hudModel.AddRow("messages", { std::string(messages[m_messageCount++ % std::size(messages)]) });
}

void UiSampleApplication::UpdateHud(float deltaTime)
{
	m_time += deltaTime;
	m_messageTime += deltaTime;

	if (m_messageTime > 3.0f && m_hudModel.GetListSize("messages") >= maxMessages)
	{
		m_messageTime = 0.0f;
		AddMessage();
	}

	char text[32];
	std::snprintf(text, sizeof(text), "%.1f", m_time);

	m_hudModel.SetString("time", text);
	m_hudModel.SetInteger("health", 60 + static_cast<int>(40.0f * std::sin(m_time)));
	m_hudModel.SetInteger("ammo", 30 - static_cast<int>(m_time * 4.0f) % 31);
}

void UiSampleApplication::OnUpdate(float deltaTime)
{
	const bool isTyping = window.input.IsKeyboardCaptured();
	const auto isPressed = [this](unsigned short key) { return window.input.GetKeyDown(key) && !window.input.IsKeyConsumed(key); };

	if (!isTyping && isPressed('M'))
		Open(Screen::Menu);
	else if (!isTyping && isPressed('I'))
		Open(Screen::Inventory);
	else if (!isTyping && isPressed('L'))
		Open(Screen::List);
	else if (!window.input.IsGamepadCaptured() && window.input.GetGamepadButtonDown(GamepadButton::Start))
		Open(Screen::Menu);

	// settings of the menu
	const float scale = static_cast<float>(std::get<double>(m_menuModel.Get("scale")));

	// applied when the slider is let go, so that it doesn't move away under the cursor
	if (scale != ui.GetScale() && !window.input.GetKey(VK_LBUTTON))
		ui.SetScale(scale);

	m_hudModel.Set("crosshair", m_menuModel.Get("crosshair"));
	m_hudModel.Set("color", m_menuModel.Get("color"));
	m_hudModel.Set("name", m_menuModel.Get("name"));

	UpdateHud(deltaTime);

	Registry& registry = scene.GetRegistry();

	for (size_t i = 0; i < m_cubes.size(); i++)
		registry.Get<TransformComponent>(m_cubes[i]).SetEulerRotation({ 0.0f, m_time * 0.6f + static_cast<float>(i), 0.0f });
}
