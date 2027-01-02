// UI screens of scenes: what documents report beyond clicks, the component, SceneUi and what a scene offers
#include "EditorEndpoints.h"
#include "EditorTestTools.h"
#include "Scene/Prefab.h"
#include "Scene/SceneFile.h"
#include "Scene/SceneObjects.h"
#include "Scene/SceneUi.h"
#include "Scene/Components/UiDocumentComponent.h"
#include "System/ContentPaths.h"
#include "System/Input.h"
#include "TestApplication.h"
#include "Ui/UiSource.h"
#include "Ui/UiSystem.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>

namespace
{
	class SilentBackend : public UiRenderBackend
	{
	public:
		virtual UiGeometryHandle CreateGeometry(std::span<const UiVertex>, std::span<const int>) override { return m_next++; }
		virtual void ReleaseGeometry(UiGeometryHandle) override {}
		virtual UiTextureHandle CreateTexture(std::span<const std::byte>, unsigned int, unsigned int) override { return m_next++; }
		virtual UiTextureHandle LoadImageFile(const std::string&, unsigned int&, unsigned int&, std::string&) override { return 0; }
		virtual UiTextureHandle CreateEngineTexture(std::shared_ptr<IndexedTexture>) override { return 0; }
		virtual void ReleaseTexture(UiTextureHandle) override {}
		virtual void SetDrawList(const UiDrawList*) override {}

	private:
		unsigned int m_next = 1;
	};

	std::string Rml(const std::string& body, const std::string& bodyAttributes = "")
	{
		return "<rml><head><link type=\"text/rcss\" href=\"engine:base.rcss\"/><style>body { width: 100%; height: 100%; } "
			"button, input, div, span { display: block; height: 40px; width: 300px; } div.box { height: 80px; }</style></head><body "
			+ bodyAttributes + ">" + body + "</body></rml>";
	}

	// files of documents in a folder of their own
	struct Folder
	{
		std::filesystem::path path;

		Folder()
		{
			static int count = 0;
			path = std::filesystem::temp_directory_path() / std::format("TeleiosSceneUi-{}-{}", GetCurrentProcessId(), count++);
			std::filesystem::remove_all(path);
			std::filesystem::create_directories(path);
		}

		~Folder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}

		std::string Write(const std::string& name, const std::string& text) const
		{
			std::ofstream(path / name, std::ios::binary) << text;

			return (path / name).generic_string();
		}
	};

	std::vector<std::string> Describe(const std::vector<EndpointEvent>& events)
	{
		std::vector<std::string> result;

		for (const EndpointEvent& event : events)
		{
			const auto known = UiSource::GetEndpointEvents();
			const auto found = std::ranges::find(known, event.kind, &UiEndpointEvent::kind);
			result.push_back(event.name + " " + (found != known.end() ? found->name : "?"));
		}

		return result;
	}

	// the parts of Application which take part, called in the order of its update
	struct App
	{
		EventHub events;
		Scene scene;
		SceneEndpoints endpoints{ events, scene };
		Input input;
		UiSystem ui{ std::make_unique<SilentBackend>() };
		SceneUi sceneUi{ scene, ui };
		std::vector<EndpointEvent> received;
		std::vector<EventSubscription> subscriptions;
		std::function<void()> game; // OnUpdate

		App()
		{
			ui.SetSize(1920, 1080);
			ui.ConnectEndpoints(events);
			endpoints.SetDocumentFinder([this](const std::string& document) { return ui.FindDocument(document); });
			subscriptions.push_back(events.Listen("*", [this](const EndpointEvent& event) { received.push_back(event); }));
		}

		void Frame()
		{
			input.SetKeyboardCaptured(false);
			input.SetMouseCaptured(false);
			sceneUi.Update();
			ui.ProcessInput(input, true, true);

			if (game)
				game();

			sceneUi.CloseGone();
			ui.Update(0.016f);
			scene.UpdateHeadless();
			input.Update();
		}

		std::vector<std::string> Take()
		{
			std::vector<std::string> result = Describe(received);
			received.clear();

			return result;
		}

		void MoveTo(const UiElement& element, float offset = 0.5f)
		{
			const UiBounds bounds = element.GetBounds();
			input.SetMousePosition({ static_cast<short>(bounds.x + bounds.width * offset), static_cast<short>(bounds.y + bounds.height * 0.5f) });
			Frame();
		}

		void MoveAway()
		{
			input.SetMousePosition({ 1500, 900 });
			Frame();
		}

		void Press(unsigned short key)
		{
			input.PushKeyEvent(key, Input::KeyState::Pressed);
			Frame();
			input.PushKeyEvent(key, Input::KeyState::Released);
			Frame();
		}

		UiDocument Load(const std::string& body, const std::string& bodyAttributes = "", bool isModal = false)
		{
			UiDocument document = ui.LoadDocumentFromMemory(Rml(body, bodyAttributes), "menu.rml");
			document.Show(isModal);
			Frame();

			return document;
		}

		Entity AddScreen(const std::string& document, const std::string& name = "Menu", bool isShown = true)
		{
			const Entity entity = scene.CreateEntity(name);
			scene.GetRegistry().Add<UiDocumentComponent>(entity, UiDocumentComponent{ document, isShown });

			return entity;
		}
	};

	using Names = std::vector<std::string>;
}

TEST_SUITE("SceneUi")
{
	TEST_CASE("documents without endpoint-event report what they did, and several events are named at once")
	{
		App app;
		UiDocument document = app.Load("<button id=\"old\" endpoint=\"menu/old\">old</button>"
			"<button id=\"new\" endpoint=\"menu/new\" endpoint-event=\"click hover  leave focus blur\" data-item=\"7\">new</button>");

		app.MoveTo(document.Find("old"));
		app.Press(VK_LBUTTON);
		CHECK(app.Take() == Names{ "menu/old click" });

		app.MoveTo(document.Find("new"));
		CHECK(app.Take() == Names{ "menu/new hover" });
		app.Press(VK_LBUTTON);
		REQUIRE_FALSE(app.received.empty());
		CHECK(app.received.back().GetInteger("item") == 7);
		CHECK(app.Take() == Names{ "menu/new focus", "menu/new click" });

		app.MoveAway();
		CHECK(app.Take() == Names{ "menu/new leave" });
		app.Press(VK_LBUTTON); // onto the body
		CHECK(app.Take() == Names{ "menu/new blur" });

		const std::vector<EndpointDeclaration> declared = app.events.GetEndpoints();
		CHECK(declared.size() == 6);
	}

	TEST_CASE("hovering is of the mouse: children don't end it, and code starts and ends none")
	{
		App app;
		UiDocument document = app.Load("<div id=\"box\" class=\"box\" endpoint=\"box\" endpoint-event=\"hover leave\">"
			"<span id=\"a\">a</span><span id=\"b\">b</span></div>");
		app.MoveAway();
		app.Take();

		app.MoveTo(document.Find("a"));
		app.MoveTo(document.Find("b"));
		CHECK(app.Take() == Names{ "box hover" });

		// hidden and shown below the resting mouse
		document.Hide();
		app.Frame();
		document.Show();
		app.Frame();
		app.Frame();
		CHECK(app.Take().empty());

		app.MoveAway();
		CHECK(app.Take() == Names{ "box leave" });

		document.Find("box").SetAttribute("disabled", "");
		app.MoveTo(document.Find("a"));
		CHECK(app.Take().empty());
	}

	TEST_CASE("focus follows keys, and neither the code of the game nor its callbacks report it")
	{
		App app;
		UiDocument document = app.Load("<button id=\"a\" endpoint=\"a\" endpoint-event=\"focus blur\">a</button>"
			"<button id=\"b\" endpoint=\"b\" endpoint-event=\"focus blur\">b</button>", "", true);
		app.Take();

		app.Press(VK_TAB);
		const Names first = app.Take();
		REQUIRE_FALSE(first.empty());
		app.Press(VK_TAB);
		const Names second = app.Take();
		CHECK(second.size() == 2); // one loses it, the other gets it

		// and the directions of a pad
		GamepadReading reading;
		reading.isConnected = true;

		for (const GamepadButton button : { GamepadButton::Up, GamepadButton::Down })
		{
			reading.buttons = {};
			reading.buttons[static_cast<size_t>(button)] = true;
			app.input.SetGamepadReading(0, reading);
			app.Frame();
			reading.buttons = {};
			app.input.SetGamepadReading(0, reading);
			app.Frame();
			CHECK(app.Take().size() == 2);
		}

		document.Find("a").Focus();
		document.Find("b").Focus();
		app.Frame();
		CHECK(app.Take().empty());

		// what a callback of the game does is code too
		document.Find("b").On(UiEventType::Click, [&document](UiEvent&) { document.Find("a").Focus(); });
		app.Press(VK_RETURN);
		CHECK(app.Take().empty());
	}

	TEST_CASE("show and hide of a body are told once for each change, also for code and closing")
	{
		App app;
		UiDocument document = app.Load("<button endpoint=\"menu/start\">start</button>", "endpoint=\"menu\" endpoint-event=\"show hide\"");
		CHECK(app.Take() == Names{ "menu show" });

		document.Show();
		app.Frame();
		CHECK(app.Take().empty());

		document.Hide();
		document.Hide();
		app.Frame();
		CHECK(app.Take() == Names{ "menu hide" });

		document.Close();
		app.Frame();
		CHECK(app.Take().empty());

		document = app.Load("", "endpoint=\"menu\" endpoint-event=\"show hide\"");
		app.Take();
		document.Close();
		app.Frame();
		CHECK(app.Take() == Names{ "menu hide" });

		// a reload of an editor only reports these
		document = app.Load("<button id=\"x\" endpoint=\"x\" endpoint-event=\"focus blur hover leave\">x</button>",
			"endpoint=\"menu\" endpoint-event=\"show hide\"", true);
		app.MoveTo(document.Find("x"));
		document.Find("x").Focus();
		app.Frame();
		app.Take();
		app.ui.ReloadDocument(document, Rml("<button id=\"x\" endpoint=\"x\" endpoint-event=\"focus blur hover leave\">x</button>",
			"endpoint=\"menu\" endpoint-event=\"show hide\""), "menu.rml");
		app.Frame();
		const Names reloaded = app.Take();
		CHECK(reloaded.size() == 2);
		CHECK(std::ranges::contains(reloaded, "menu show"));
		CHECK(std::ranges::contains(reloaded, "menu hide"));
	}

	TEST_CASE("the events of a source are those of the loaded document, and warnings know them")
	{
		UiSource source("<rml><body endpoint=\"menu\" endpoint-event=\"show hide\">"
			"<button id=\"a\" endpoint=\"menu/a\" endpoint-event=\"click hover focus\">a</button>"
			"<button id=\"b\" endpoint=\"menu/a\">b</button><input id=\"c\" type=\"text\" endpoint=\"menu/c\" endpoint-event=\"change focus\"/></body></rml>");

		const std::vector<UiSourceEndpoint> endpoints = source.GetEndpoints();
		REQUIRE(endpoints.size() == 8);
		CHECK(source.GetEndpointWarnings().empty());

		App app;
		const UiDocument document = app.ui.LoadDocumentFromMemory(source.GetMarkedText());
		const std::vector<UiEndpoint> loaded = document.GetEndpoints();
		REQUIRE(loaded.size() == endpoints.size());

		for (size_t i = 0; i < loaded.size(); i++)
		{
			CHECK(loaded[i].name == endpoints[i].name);
			CHECK(loaded[i].kind == endpoints[i].kind);
		}

		CHECK(source.SetEndpoint("#b", "menu/a", "click leave"));
		CHECK(source.FindAttribute(source.FindByPath("#b"), "endpoint-event")->value == "click leave");
		CHECK_FALSE(source.SetEndpoint("#b", "menu/a", "click nothing"));

		CHECK(source.SetAttribute("#b", "endpoint-event", "show nothing"));
		CHECK(source.GetEndpointWarnings().size() == 2);
		CHECK(source.SetAttribute("#b", "endpoint-event", "submit"));
		CHECK(source.GetEndpointWarnings().size() == 1); // menu/a has no event in common
		CHECK(UiSource::GetEndpointEvents().size() == 9);
	}

	TEST_CASE("the component is saved, loaded to the same bytes and part of prefabs")
	{
		Scene scene;
		const Entity entity = scene.CreateEntity("Menu");
		scene.GetRegistry().Add<UiDocumentComponent>(entity, UiDocumentComponent{ "Assets/Ui/menu.rml", false, true, -3 });

		const SceneSaveResult saved = SceneFile::Save(scene);
		CHECK(saved.issues.empty());

		Scene loaded;
		CHECK(SceneFile::Load(loaded, saved.data).issues.empty());

		const UiDocumentComponent& component = loaded.GetRegistry().Get<UiDocumentComponent>(loaded.FindEntity("Menu"));
		CHECK(component.document == "Assets/Ui/menu.rml");
		CHECK_FALSE(component.isShown);
		CHECK(component.isModal);
		CHECK(component.order == -3);
		CHECK(SceneFile::Save(loaded).data == saved.data);

		const PrefabInstance copy = Prefab::CreateFromEntity(scene, entity).prefab->Instantiate(loaded, {}, {});
		CHECK(loaded.GetRegistry().Get<UiDocumentComponent>(copy.root).order == -3);

		const SceneObjects::Result made = SceneObjects::Create(loaded, "UI screen", {});
		REQUIRE_FALSE(made.root.IsNull());
		CHECK(loaded.GetRegistry().Has<UiDocumentComponent>(made.root));
	}

	TEST_CASE("documents of a scene are loaded, shown and closed with their entities, and their events name them")
	{
		const Folder folder;
		const std::string menu = folder.Write("menu.rml", Rml("<button id=\"start\" endpoint=\"menu/start\">start</button>",
			"endpoint=\"menu\" endpoint-event=\"show hide\""));
		const std::string hud = folder.Write("hud.rml", Rml("<span id=\"life\">life</span>"));

		App app;
		app.ui.AddFolder(folder.path.generic_string());

		// a name of a folder and a whole path
		const Entity entity = app.AddScreen("menu.rml");
		const Entity other = app.AddScreen(hud, "Hud", false);
		app.Frame();

		UiDocument document = app.sceneUi.GetDocument(entity);
		REQUIRE(document.IsValid());
		CHECK(document.IsShown());
		CHECK_FALSE(document.IsModal());
		CHECK_FALSE(app.sceneUi.GetDocument(other).IsShown());
		REQUIRE(app.received.size() == 1);
		CHECK(app.received.front().entity == entity);
		CHECK(app.Take() == Names{ "menu show" });

		// declared once, though it is loaded
		for (const EndpointDeclaration& declared : app.events.GetEndpoints())
		{
			CHECK(declared.count == 1);
			CHECK(declared.source == "menu.rml");
		}

		CHECK(app.events.GetEndpoints().size() == 3);

		// what code adds is declared too
		document.Find("start").GetParent().AppendChild("button").SetAttribute("endpoint", "menu/extra");
		CHECK(app.events.GetEndpoints().size() == 4);

		document.Find("start").Click();
		app.Frame();
		REQUIRE(app.received.size() == 1);
		CHECK(app.received.front().entity == entity);
		app.Take();

		// what the game does stays, what the component changes is applied
		document.Hide();
		app.Frame();
		CHECK_FALSE(document.IsShown());

		UiDocumentComponent& component = app.scene.GetRegistry().Get<UiDocumentComponent>(entity);
		component.isShown = false;
		app.Frame();
		component.isShown = true;
		component.isModal = true;
		component.order = 5;
		app.Frame();
		CHECK(document.IsModal());
		CHECK(document.GetComputedStyle("z-index").value == "5");

		// destroyed inside of its own event
		app.subscriptions.push_back(app.events.Listen("menu/start", [&app](const EndpointEvent& event) { app.scene.DestroyEntity(event.entity); }));
		app.Take();
		document.Find("start").Click();
		app.Frame();
		app.Frame();
		app.Frame();
		CHECK_FALSE(document.IsValid());
		CHECK_FALSE(app.sceneUi.GetDocument(entity).IsValid());
		const Names ended = app.Take();
		CHECK(std::ranges::contains(ended, "menu hide"));

		// the component alone
		const UiDocument life = app.sceneUi.GetDocument(other);
		app.scene.GetRegistry().Remove<UiDocumentComponent>(other);
		app.Frame();
		app.Frame();
		CHECK_FALSE(life.IsValid());
		CHECK(app.events.GetEndpoints().empty());

		CHECK(menu.ends_with("menu.rml"));
	}

	TEST_CASE("missing files, data models and documents which the game closes don't stop a scene")
	{
		const Folder folder;
		folder.Write("model.rml", Rml("<div data-model=\"stats\"><span>{{ life }}</span></div>"));

		App app;
		app.ui.AddFolder(folder.path.generic_string());

		const Entity missing = app.AddScreen("nowhere.rml", "Missing");
		const Entity model = app.AddScreen("model.rml", "Model");
		CHECK_NOTHROW(app.Frame());
		CHECK_FALSE(app.sceneUi.GetDocument(missing).IsValid());

		UiDocument document = app.sceneUi.GetDocument(model);
		REQUIRE(document.IsValid());
		document.Close();
		app.Frame();
		app.Frame();
		CHECK_FALSE(app.sceneUi.GetDocument(model).IsValid());

		// another path is loaded
		app.scene.GetRegistry().Get<UiDocumentComponent>(missing).document = "model.rml";
		app.Frame();
		CHECK(app.sceneUi.GetDocument(missing).IsValid());
	}

	TEST_CASE("the endpoints of documents are known without an interface, from the file of a scene and to an editor")
	{
		const Folder folder;
		const std::string menu = folder.Write("menu.rml", Rml("<button endpoint=\"menu/start\" endpoint-event=\"click hover\">start</button>"));

		TestApplication application;
		EventHub events;
		SceneEndpoints endpoints(events, application.scene);
		std::vector<std::string> heard;
		const EventSubscription start = events.Listen("menu/start", [](const EndpointEvent&) {});

		const Entity entity = application.scene.CreateEntity("Menu");
		// a hidden one counts too
		application.scene.GetRegistry().Add<UiDocumentComponent>(entity, UiDocumentComponent{ menu, false });

		CHECK(events.GetEndpoints().size() == 2);
		CHECK(events.GetUnmatched().empty());

		// a changed file is read again
		folder.Write("menu.rml", Rml("<button endpoint=\"menu/quit\">quit</button>"));
		std::filesystem::last_write_time(folder.path / "menu.rml", std::filesystem::file_time_type::clock::now() + std::chrono::seconds(5));
		CHECK(events.GetUnmatched() == Names{ "menu/start" });

		const Entity gone = application.scene.CreateEntity("Gone");
		application.scene.GetRegistry().Add<UiDocumentComponent>(gone, UiDocumentComponent{ "nowhere.rml" });

		const std::filesystem::path path = folder.path / "level.scene";
		SceneFile::SaveToFile(application.scene, path);

		const SceneFileEndpoints listed = SceneEndpoints::ReadSceneFile(path);
		REQUIRE(listed.endpoints.size() == 1);
		CHECK(listed.endpoints.front().name == "menu/quit");
		CHECK(listed.endpoints.front().source == menu);
		CHECK(listed.issues.size() == 1);

		// the panel of an editor lists them with the file which names them, and warns about one which is gone
		EditorTest::World world;
		const Entity screen = world.app.scene.CreateEntity("Screen");
		world.app.scene.GetRegistry().Add<UiDocumentComponent>(screen, UiDocumentComponent{ menu });
		const Entity lost = world.app.scene.CreateEntity("Lost");
		world.app.scene.GetRegistry().Add<UiDocumentComponent>(lost, UiDocumentComponent{ "nowhere.rml" });

		const std::vector<EditorEndpoint> rows = EditorEndpoints::Collect(*world.document);
		REQUIRE(rows.size() == 2);
		CHECK(rows[0].name.empty());
		CHECK(rows[0].warnings.size() == 1);
		CHECK(rows[1].name == "menu/quit");
		CHECK(rows[1].document == menu);
		CHECK(rows[1].entity == "Screen");
		CHECK(std::string(EditorEndpoints::GetKindName(rows[1].kind)) == "UI click");
	}
}
