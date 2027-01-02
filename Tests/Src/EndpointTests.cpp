// endpoints which scene files and UI documents name, and what a game gets from them
#include "Physics/PhysicsShape.h"
#include "Scene/ComponentAccess.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/EndpointComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "System/EventHub.h"
#include "System/Input.h"
#include "TestApplication.h"
#include "Ui/UiSystem.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <stdexcept>

namespace
{
	constexpr float step = 0.02f;

	// the hub and the connection of the application
	class EndpointApplication : public TestApplication
	{
	public:
		using TestApplication::events;
		using TestApplication::endpoints;

	public:
		void Simulate(int steps)
		{
			for (int i = 0; i < steps; i++)
				Step(step);
		}
	};

	struct Received
	{
		std::vector<EndpointEvent> events;
		std::vector<EventSubscription> subscriptions;

		void Listen(EventHub& hub, const char* name)
		{
			subscriptions.push_back(hub.Listen(name, [this](const EndpointEvent& event) { events.push_back(event); }));
		}

		std::vector<std::string> Names() const
		{
			std::vector<std::string> result;

			for (const EndpointEvent& event : events)
				result.push_back(event.name);

			return result;
		}
	};

	EndpointEvent Named(const std::string& name)
	{
		EndpointEvent event;
		event.name = name;

		return event;
	}

	PhysicsBodyDescription Box(float size, PhysicsMotionType motionType)
	{
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ size, size, size });
		description.motionType = motionType;

		return description;
	}

	// a trigger in the air which names enter and exit, and a box which falls through it
	struct Level
	{
		Entity trigger;
		Entity ball;
	};

	Level BuildLevel(EndpointApplication& app)
	{
		Level level;
		level.trigger = app.CreateEntityAt("Door", { 0.0f, 0.0f, 0.0f });
		level.ball = app.CreateEntityAt("Ball", { 0.0f, 2.0f, 0.0f });

		PhysicsBodyDescription trigger = Box(0.5f, PhysicsMotionType::Static);
		trigger.isTrigger = true;
		app.scene.AddPhysicsBody(level.trigger, *app.physics, trigger);
		app.scene.AddPhysicsBody(level.ball, *app.physics, Box(0.25f, PhysicsMotionType::Dynamic));

		EndpointComponent component;
		component.endpoints = { { EndpointKind::TriggerEnter, "cellar/door" }, { EndpointKind::TriggerExit, "cellar/left" } };
		component.values = { { "item", "key" }, { "count", "3" } };
		app.scene.GetRegistry().Add<EndpointComponent>(level.trigger, std::move(component));

		return level;
	}

	class CountingBackend : public UiRenderBackend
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

	// an interface with input, connected to a hub
	struct Interface
	{
		EventHub events;
		Input input;
		UiSystem ui{ std::make_unique<CountingBackend>() };
		Received received;

		Interface()
		{
			ui.SetSize(1920, 1080);
			ui.ConnectEndpoints(events);
		}

		// in the order of Application::Update
		void Frame()
		{
			input.SetKeyboardCaptured(false);
			input.SetMouseCaptured(false);
			ui.ProcessInput(input, true, true);
			ui.Update(0.016f);
			input.Update();
		}

		void Click(const UiElement& element)
		{
			const UiBounds bounds = element.GetBounds();
			input.SetMousePosition({ static_cast<short>(bounds.x + bounds.width * 0.5f), static_cast<short>(bounds.y + bounds.height * 0.5f) });
			Frame();
			input.PushKeyEvent(VK_LBUTTON, Input::KeyState::Pressed);
			Frame();
			input.PushKeyEvent(VK_LBUTTON, Input::KeyState::Released);
			Frame();
		}

		UiDocument Load(const std::string& body, const std::string& bodyAttributes = "")
		{
			const std::string rml = "<rml><head><link type=\"text/rcss\" href=\"engine:base.rcss\"/><style>body { width: 100%; height: 100%; } "
				"button, input, select, div { display: block; }</style></head><body " + bodyAttributes + ">" + body + "</body></rml>";

			UiDocument document = ui.LoadDocumentFromMemory(rml, "menu.rml");
			document.Show();
			Frame();

			return document;
		}
	};
}

TEST_SUITE("Endpoints")
{
	TEST_CASE("listeners of a name and of patterns are called in the order in which they listened")
	{
		EventHub hub;
		std::vector<int> calls;

		const auto add = [&](const char* name, int number) { return hub.Listen(name, [&calls, number](const EndpointEvent&) { calls.push_back(number); }); };

		const EventSubscription first = add("cellar/*", 1);
		EventSubscription second = add("cellar/door", 2);
		const EventSubscription third = add("*", 3);
		const EventSubscription fourth = add("cellar/door", 4);
		const EventSubscription deeper = add("cellar/north/*", 5);

		hub.Emit(Named("cellar/door"));
		CHECK(calls == std::vector<int>{ 1, 2, 3, 4 });

		calls.clear();
		hub.Emit(Named("cellar/north/door"));
		CHECK(calls == std::vector<int>{ 1, 3, 5 });

		// a pattern is everything below the path, not the path itself or what only starts like it
		calls.clear();
		hub.Emit(Named("cellar"));
		hub.Emit(Named("cellars/door"));
		CHECK(calls == std::vector<int>{ 3, 3 });

		// moving keeps the listener, destroying ends it
		EventSubscription moved = std::move(second);
		CHECK_FALSE(second.IsActive());
		calls.clear();
		hub.Emit(Named("cellar/door"));
		CHECK(calls == std::vector<int>{ 1, 2, 3, 4 });

		moved.Reset();
		calls.clear();
		hub.Emit(Named("cellar/door"));
		CHECK(calls == std::vector<int>{ 1, 3, 4 });
	}

	TEST_CASE("listeners may listen, stop and emit while they are called")
	{
		EventHub hub;
		std::vector<std::string> calls;
		EventSubscription first, second, added;

		first = hub.Listen("a", [&](const EndpointEvent&)
			{
				calls.push_back("first");
				second.Reset();
				first.Reset(); // itself
				added = hub.Listen("a", [&](const EndpointEvent&) { calls.push_back("added"); });
				hub.Emit(Named("b"));
			});
		second = hub.Listen("a", [&](const EndpointEvent&) { calls.push_back("second"); });
		const EventSubscription other = hub.Listen("b", [&](const EndpointEvent&) { calls.push_back("b"); });

		hub.Emit(Named("a"));
		CHECK(calls == std::vector<std::string>{ "first", "b" });

		calls.clear();
		hub.Emit(Named("a"));
		CHECK(calls == std::vector<std::string>{ "added" });
	}

	TEST_CASE("an exception passes through and the hub stays usable, also a subscription which outlives it")
	{
		EventSubscription survivor;

		{
			EventHub hub;
			int calls = 0;
			bool throws = true;

			survivor = hub.Listen("a", [&](const EndpointEvent&)
				{
					if (throws)
						throw std::runtime_error("no");

					calls++;
				});

			CHECK_THROWS_AS(hub.Emit(Named("a")), std::runtime_error);

			throws = false;
			hub.Emit(Named("a"));
			CHECK(calls == 1);
		}

		survivor.Reset();
	}

	TEST_CASE("values of events convert from what files give")
	{
		EndpointEvent event;
		event.Set("text", std::string("12"));
		event.Set("number", 2.5);
		event.Set("flag", std::string("true"));
		event.Set("word", std::string("key"));

		CHECK(event.GetInteger("text") == 12);
		CHECK(event.GetNumber("number") == 2.5);
		CHECK(event.GetInteger("number") == 2);
		CHECK(event.GetString("number") == "2.5");
		CHECK(event.GetBool("flag"));
		CHECK(event.GetString("word") == "key");
		CHECK(event.GetInteger("word", -1) == -1);
		CHECK(event.GetString("none", "x") == "x");

		event.Set("word", std::int64_t(4));
		CHECK(event.values.size() == 4);
		CHECK(event.GetInteger("word") == 4);
	}

	TEST_CASE("declared endpoints are counted, gone with their entities, and unmatched names are told")
	{
		EndpointApplication app;
		Received received;
		app.Initialize();

		const Level level = BuildLevel(app);
		const Entity copy = app.CreateEntityAt("Door", { 5.0f, 0.0f, 0.0f });
		EndpointComponent component = app.scene.GetRegistry().Get<EndpointComponent>(level.trigger);
		component.endpoints[1].isEnabled = false;
		component.endpoints.push_back({ EndpointKind::Custom, "" });
		app.scene.GetRegistry().Add<EndpointComponent>(copy, std::move(component));

		received.Listen(app.events, "cellar/door");
		received.Listen(app.events, "cellar/*");
		received.Listen(app.events, "menu/start");
		received.Listen(app.events, "attic/*");

		const std::vector<EndpointDeclaration> endpoints = app.events.GetEndpoints();
		REQUIRE(endpoints.size() == 4); // the two doors have different display names
		CHECK(endpoints[0].name == "cellar/door");
		CHECK(endpoints[0].kind == EndpointKind::TriggerEnter);
		CHECK(endpoints[0].source == "Door");
		CHECK(endpoints[0].count == 1);
		CHECK(app.events.GetUnmatched() == std::vector<std::string>{ "attic/*", "menu/start" });

		app.scene.DestroyEntity(level.trigger);
		app.scene.DestroyEntity(copy);
		CHECK(app.events.GetEndpoints().empty());
		CHECK(app.events.GetUnmatched().size() == 4);
	}

	TEST_CASE("the component is saved, loaded and edited through ComponentAccess")
	{
		EndpointApplication app;
		app.Initialize();

		const Entity entity = app.CreateEntityAt("Button", { 0.0f, 0.0f, 0.0f });
		const std::vector<std::string> addable = ComponentAccess::GetAddable(app.scene, entity);
		CHECK(std::ranges::find(addable, "Endpoints") != addable.end());

		ComponentAccess::Add(app.scene, entity, "Endpoints");
		CHECK(ComponentAccess::SetCount(app.scene, entity, "Endpoints", "endpoints", 1).empty());
		CHECK(ComponentAccess::Get(app.scene, entity, "Endpoints", "endpoints[0].isEnabled")->Get<bool>() == true);
		CHECK(ComponentAccess::Set(app.scene, entity, "Endpoints", "endpoints[0].name", DynamicValue::Make("hall/lever")).empty());
		CHECK(ComponentAccess::Set(app.scene, entity, "Endpoints", "endpoints[0].kind", DynamicValue::Make("Custom")).empty());
		// kinds of documents are no kinds of entities
		CHECK_FALSE(ComponentAccess::Set(app.scene, entity, "Endpoints", "endpoints[0].kind", DynamicValue::Make("UiClick")).empty());
		CHECK(ComponentAccess::SetCount(app.scene, entity, "Endpoints", "values", 1).empty());
		CHECK(ComponentAccess::Set(app.scene, entity, "Endpoints", "values[0].name", DynamicValue::Make("item")).empty());
		CHECK(ComponentAccess::Set(app.scene, entity, "Endpoints", "values[0].value", DynamicValue::Make("key")).empty());

		const std::vector<ComponentAccess::Field> fields = ComponentAccess::GetFields(app.scene, entity, "Endpoints");
		const auto kind = std::ranges::find(fields, "endpoints[0].kind", &ComponentAccess::Field::path);
		REQUIRE(kind != fields.end());
		CHECK(kind->enumValues.size() == 5);

		const SceneSaveResult saved = SceneFile::Save(app.scene);
		CHECK(saved.issues.empty());

		ComponentAccess::Remove(app.scene, entity, "Endpoints");
		CHECK_FALSE(app.scene.GetRegistry().Has<EndpointComponent>(entity));

		EndpointApplication other;
		const SceneLoadResult loaded = SceneFile::Load(other.scene, saved.data, { nullptr, other.physics.get() });
		CHECK(loaded.issues.empty());
		REQUIRE(loaded.entities.size() == 1);

		const EndpointComponent& component = other.scene.GetRegistry().Get<EndpointComponent>(loaded.entities[0]);
		REQUIRE(component.endpoints.size() == 1);
		CHECK(component.endpoints[0].name == "hall/lever");
		CHECK(component.endpoints[0].kind == EndpointKind::Custom);
		CHECK(component.values[0].value == "key");

		// the game emits Custom ones itself
		Received received;
		received.Listen(other.events, "hall/lever");
		other.endpoints.Emit(loaded.entities[0], EndpointKind::Custom);
		REQUIRE(received.events.size() == 1);
		CHECK(received.events[0].entity == loaded.entities[0]);
		CHECK(received.events[0].GetString("item") == "key");
	}

	TEST_CASE("a body falls through a trigger of a loaded scene, and the handler of the game works beside it")
	{
		std::vector<std::byte> data;

		{
			EndpointApplication editor;
			editor.Initialize();
			BuildLevel(editor);
			data = SceneFile::Save(editor.scene).data;
		}

		EndpointApplication app;
		Received received;
		int handled = 0;
		app.physics->SetTriggerHandler([&handled](const PhysicsTriggerEvent&) { handled++; });
		app.Initialize();

		const SceneLoadResult loaded = SceneFile::Load(app.scene, data, { nullptr, app.physics.get() });
		REQUIRE(loaded.entities.size() == 2);
		const Entity trigger = app.scene.FindEntity("Door");
		const Entity ball = app.scene.FindEntity("Ball");

		received.Listen(app.events, "cellar/*");
		app.Simulate(100);

		CHECK(received.Names() == std::vector<std::string>{ "cellar/door", "cellar/left" });
		CHECK(handled == 2);
		CHECK(received.events[0].kind == EndpointKind::TriggerEnter);
		CHECK(received.events[0].entity == trigger);
		CHECK(received.events[0].other == ball);
		CHECK(received.events[0].GetString("item") == "key");
		CHECK(received.events[0].GetInteger("count") == 3);
		CHECK(received.events[1].kind == EndpointKind::TriggerExit);
		CHECK(received.events[1].other == ball);
	}

	TEST_CASE("a world which the application replaced is connected too")
	{
		EndpointApplication app;
		Received received;
		app.initializeScene = [&]()
			{
				app.physics = PhysicsWorld::Create();
				BuildLevel(app);
			};
		received.Listen(app.events, "cellar/door");
		app.Initialize();
		app.Simulate(100);

		CHECK(received.events.size() == 1);
	}

	TEST_CASE("a destroyed trigger reports the exit, and a destroyed body leaves it")
	{
		for (const bool destroysTrigger : { true, false })
		{
			CAPTURE(destroysTrigger);

			EndpointApplication app;
			Received received;
			app.Initialize();
			const Level level = BuildLevel(app);
			app.scene.GetRegistry().Get<PhysicsComponent>(level.ball).body->SetGravityEnabled(false);
			app.scene.GetRegistry().Get<PhysicsComponent>(level.ball).body->SetPose({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });

			received.Listen(app.events, "*");
			app.Simulate(5);
			REQUIRE(received.Names() == std::vector<std::string>{ "cellar/door" });

			app.scene.DestroyEntity(destroysTrigger ? level.trigger : level.ball);
			app.Simulate(5);

			REQUIRE(received.Names() == std::vector<std::string>{ "cellar/door", "cellar/left" });
			CHECK(received.events[1].entity == level.trigger);
			CHECK(received.events[1].other == level.ball);
			CHECK(received.events[1].GetString("item") == "key");
		}
	}

	TEST_CASE("listeners and the handler of the game may destroy everything")
	{
		for (const bool byHandler : { true, false })
		{
			CAPTURE(byHandler);

			EndpointApplication app;
			Received received;
			app.Initialize();
			BuildLevel(app);

			EventSubscription clear;

			if (byHandler)
				app.physics->SetTriggerHandler([&app](const PhysicsTriggerEvent&) { app.scene.RemoveAllEntities(nullptr); });
			else
				clear = app.events.Listen("cellar/door", [&app](const EndpointEvent&) { app.scene.RemoveAllEntities(nullptr); });

			received.Listen(app.events, "*");
			app.Simulate(100);

			// what the handler removed at once has no endpoints left to tell of the entry
			CHECK(received.Names().size() == (byHandler ? 0 : 1));
		}
	}

	TEST_CASE("contacts of both bodies are emitted and the bodies are made to report them")
	{
		EndpointApplication app;
		Received received;
		app.Initialize();

		const Entity floor = app.CreateEntityAt("Floor", { 0.0f, 0.0f, 0.0f });
		const Entity crate = app.CreateEntityAt("Crate", { 0.0f, 1.0f, 0.0f });
		app.scene.AddPhysicsBody(floor, *app.physics, Box(0.5f, PhysicsMotionType::Static));
		app.scene.AddPhysicsBody(crate, *app.physics, Box(0.25f, PhysicsMotionType::Dynamic));

		EndpointComponent component;
		component.endpoints = { { EndpointKind::ContactBegin, "floor/hit" }, { EndpointKind::ContactEnd, "floor/free" } };
		app.scene.GetRegistry().Add<EndpointComponent>(floor, std::move(component));

		int handled = 0;
		app.physics->SetContactHandler([&handled](const PhysicsContactEvent&) { handled++; });
		received.Listen(app.events, "floor/*");
		app.Simulate(60);

		CHECK(app.scene.GetRegistry().Get<PhysicsComponent>(floor).description.reportsContacts);
		CHECK(received.Names() == std::vector<std::string>{ "floor/hit" });
		CHECK(handled == 1);
		CHECK(received.events[0].entity == floor);
		CHECK(received.events[0].other == crate);

		app.scene.DestroyEntity(floor);
		app.Simulate(3);

		CHECK(received.Names() == std::vector<std::string>{ "floor/hit", "floor/free" });
		CHECK(received.events[1].entity == floor);
		CHECK(received.events[1].other == crate);
	}

	TEST_CASE("a body which rests already reports its contact when an endpoint is added")
	{
		EndpointApplication app;
		Received received;
		app.Initialize();

		const Entity floor = app.CreateEntityAt("Floor", { 0.0f, 0.0f, 0.0f });
		const Entity crate = app.CreateEntityAt("Crate", { 0.0f, 0.75f, 0.0f });
		app.scene.AddPhysicsBody(floor, *app.physics, Box(0.5f, PhysicsMotionType::Static));
		app.scene.AddPhysicsBody(crate, *app.physics, Box(0.25f, PhysicsMotionType::Dynamic));
		app.Simulate(150); // asleep by now

		ComponentAccess::Add(app.scene, crate, "Endpoints");
		app.scene.GetRegistry().Get<EndpointComponent>(crate).endpoints = { { EndpointKind::ContactBegin, "crate/hit" } };
		received.Listen(app.events, "crate/hit");
		app.Simulate(5);

		CHECK(received.events.size() == 1);
	}

	TEST_CASE("buttons, inputs and forms of documents emit with their values")
	{
		Interface menu;
		menu.received.Listen(menu.events, "*");

		int clicks = 0;
		UiDocument document = menu.Load(
			"<button id=\"start\" endpoint=\"menu/start\" data-level=\"2\"><span id=\"inner\">start</span></button>"
			"<input id=\"name\" type=\"text\" endpoint=\"menu/name\"/>"
			"<input id=\"sound\" type=\"checkbox\" endpoint=\"menu/sound\"/>"
			"<input id=\"volume\" type=\"range\" min=\"0\" max=\"10\" value=\"5\" endpoint=\"menu/volume\"/>"
			"<form id=\"form\" endpoint=\"menu/login\" data-page=\"first\"><input name=\"user\" type=\"text\" value=\"ada\"/>"
			"<input name=\"keep\" type=\"checkbox\" checked/><input id=\"send\" type=\"submit\">send</input></form>"
			"<div id=\"panel\" endpoint=\"menu/panel\" endpoint-event=\"click\">panel</div>"
			"<button id=\"off\" endpoint=\"menu/off\" disabled>off</button>");

		// a handler of the game which stops the event doesn't hide it
		document.Find("start").On(UiEventType::Click, [&clicks](UiEvent& event) { clicks++; event.StopPropagation(); });
		menu.received.events.clear();

		menu.Click(document.Find("inner"));
		CHECK(clicks == 1);
		REQUIRE(menu.received.Names() == std::vector<std::string>{ "menu/start" });
		CHECK(menu.received.events[0].kind == EndpointKind::UiClick);
		CHECK(menu.received.events[0].entity.IsNull());
		CHECK(menu.received.events[0].GetInteger("level") == 2);

		menu.received.events.clear();
		menu.Click(document.Find("name"));
		CHECK(menu.received.events.empty());
		menu.input.PushTextInput(L'h');
		menu.Frame();
		REQUIRE(menu.received.Names() == std::vector<std::string>{ "menu/name" });
		CHECK(menu.received.events[0].kind == EndpointKind::UiChange);
		CHECK(menu.received.events[0].GetString("value") == "h");

		menu.received.events.clear();
		document.Find("sound").Click();
		document.Find("volume").SetValue("8");
		menu.Frame();
		REQUIRE(menu.received.Names() == std::vector<std::string>{ "menu/sound", "menu/volume" });
		CHECK(std::get<bool>(*menu.received.events[0].Find("value")));
		CHECK(std::get<double>(*menu.received.events[1].Find("value")) == 8.0);

		menu.received.events.clear();
		document.Find("send").Click();
		menu.Frame();
		REQUIRE(menu.received.Names() == std::vector<std::string>{ "menu/login" });
		CHECK(menu.received.events[0].kind == EndpointKind::UiSubmit);
		CHECK(menu.received.events[0].GetString("user") == "ada");
		CHECK(menu.received.events[0].GetBool("keep"));
		CHECK(menu.received.events[0].GetString("page") == "first");

		menu.received.events.clear();
		document.Find("panel").Click();
		document.Find("off").Click();
		menu.Frame();
		CHECK(menu.received.Names() == std::vector<std::string>{ "menu/panel" });
	}

	TEST_CASE("drop-downs, text areas and input methods change values, code which sets a text field doesn't")
	{
		Interface menu;
		menu.received.Listen(menu.events, "*");

		UiDocument document = menu.Load("<input id=\"name\" type=\"text\" endpoint=\"menu/name\"/>"
			"<select id=\"mode\" endpoint=\"menu/mode\"><option value=\"easy\" selected>easy</option><option value=\"hard\">hard</option></select>"
			"<input id=\"red\" type=\"radio\" name=\"color\" value=\"red\" checked endpoint=\"menu/color\"/>"
			"<input id=\"blue\" type=\"radio\" name=\"color\" value=\"blue\" endpoint=\"menu/color\"/>");
		menu.received.events.clear();

		document.Find("name").SetValue("Ada");
		menu.Frame();
		CHECK(menu.received.events.empty());

		document.Find("name").Focus();
		menu.Frame();
		menu.ui.CommitComposition("!");
		menu.Frame();
		REQUIRE(menu.received.Names() == std::vector<std::string>{ "menu/name" });
		CHECK(menu.received.events[0].GetString("value") == document.Find("name").GetValue());

		menu.received.events.clear();
		document.Find("mode").SetValue("hard");
		menu.Frame();
		REQUIRE(menu.received.Names() == std::vector<std::string>{ "menu/mode" });
		CHECK(menu.received.events[0].GetString("value") == "hard");

		// only the button which is chosen now
		menu.received.events.clear();
		document.Find("blue").Click();
		menu.Frame();
		REQUIRE(menu.received.Names() == std::vector<std::string>{ "menu/color" });
		CHECK(menu.received.events[0].GetString("value") == "blue");
	}

	TEST_CASE("elements which appear later emit, beside data-event-click, and listeners may change the document")
	{
		Interface menu;
		int used = 0;

		UiDataModel model = menu.ui.CreateDataModel("shop");
		model.CreateList("rows", { "name" });
		model.SetCommand("use", [&used](std::span<const UiValue>) { used++; });

		UiDocument document = menu.Load("<div id=\"rows\"><button data-for=\"row : rows\" data-attr-data-item=\"row.name\" "
			"data-event-click=\"use()\" endpoint=\"shop/buy\">{{ row.name }}</button></div><div id=\"more\"/>", "data-model=\"shop\"");

		// the template is listed while there are no rows
		CHECK(document.GetEndpoints().size() == 1);

		model.AddRow("rows", { std::string("sword") });
		model.AddRow("rows", { std::string("bow") });
		menu.Frame();
		CHECK(document.GetEndpoints().size() == 2);

		std::vector<std::string> bought;
		const EventSubscription buy = menu.events.Listen("shop/buy", [&](const EndpointEvent& event)
			{
				bought.push_back(event.GetString("item"));
				CHECK(event.values.size() == 1); // the attributes of the bindings are no values

				document.Find("more").SetContent("<button id=\"late\" endpoint=\"shop/late\">late</button>");
			});
		menu.received.Listen(menu.events, "shop/late");

		menu.Click(document.Find("rows").GetChild(1));
		CHECK(used == 1);
		CHECK(bought == std::vector<std::string>{ "bow" });

		menu.Click(document.Find("late"));
		CHECK(menu.received.Names() == std::vector<std::string>{ "shop/late" });

		// a listener may close the document
		const EventSubscription close = menu.events.Listen("shop/late", [&](const EndpointEvent&) { document.Close(); });
		menu.Click(document.Find("late"));
		CHECK_FALSE(document.IsValid());
		CHECK(menu.events.GetEndpoints().empty());
	}

	TEST_CASE("documents declare their endpoints until they are closed, and an exception of a listener passes through")
	{
		Interface menu;
		menu.received.Listen(menu.events, "menu/start");
		CHECK(menu.events.GetUnmatched() == std::vector<std::string>{ "menu/start" });

		UiDocument document = menu.Load("<button id=\"a\" endpoint=\"menu/start\">a</button><button endpoint=\"menu/start\">b</button>"
			"<input type=\"text\" endpoint=\"menu/name\"/>");

		const std::vector<UiEndpoint> listed = document.GetEndpoints();
		REQUIRE(listed.size() == 3);
		CHECK(listed[0].elementId == "a");
		CHECK(listed[2].kind == EndpointKind::UiChange);

		const std::vector<EndpointDeclaration> endpoints = menu.events.GetEndpoints();
		REQUIRE(endpoints.size() == 2);
		CHECK(endpoints[1].name == "menu/start");
		CHECK(endpoints[1].count == 2);
		CHECK(endpoints[1].source == "menu.rml");
		CHECK(menu.events.GetUnmatched().empty());

		bool throws = true;
		const EventSubscription failing = menu.events.Listen("menu/start", [&throws](const EndpointEvent&)
			{
				if (std::exchange(throws, false))
					throw std::runtime_error("no");
			});

		document.Find("a").Click();
		CHECK_THROWS_AS(menu.Frame(), std::runtime_error);
		menu.received.events.clear();
		document.Find("a").Click();
		menu.Frame();
		CHECK(menu.received.events.size() == 1);

		document.Close();
		menu.Frame();
		CHECK(menu.events.GetEndpoints().empty());
	}
}
