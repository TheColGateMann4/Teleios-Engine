#include "System/Input.h"
#include "System/InputActions.h"
#include "Ui/UiSystem.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <doctest/doctest.h>

#include <set>
#include <string>
#include <vector>

namespace
{
	// counts what lives, and remembers the draw list
	struct Counts
	{
		std::set<UiGeometryHandle> geometries;
		std::set<UiTextureHandle> textures;
		unsigned int nextHandle = 1;
		const UiDrawList* drawList = nullptr;
	};

	class CountingBackend : public UiRenderBackend
	{
	public:
		explicit CountingBackend(Counts& counts) : m_counts(counts) {}

		virtual UiGeometryHandle CreateGeometry(std::span<const UiVertex>, std::span<const int>) override
		{
			m_counts.geometries.insert(m_counts.nextHandle);
			return m_counts.nextHandle++;
		}

		virtual void ReleaseGeometry(UiGeometryHandle geometry) override
		{
			m_counts.geometries.erase(geometry);
		}

		virtual UiTextureHandle CreateTexture(std::span<const std::byte>, unsigned int, unsigned int) override
		{
			m_counts.textures.insert(m_counts.nextHandle);
			return m_counts.nextHandle++;
		}

		virtual UiTextureHandle LoadImageFile(const std::string&, unsigned int&, unsigned int&, std::string& error) override
		{
			error = "tests have no files";
			return 0;
		}

		virtual UiTextureHandle CreateEngineTexture(std::shared_ptr<IndexedTexture>) override
		{
			return 0;
		}

		virtual void ReleaseTexture(UiTextureHandle texture) override
		{
			m_counts.textures.erase(texture);
		}

		virtual void SetDrawList(const UiDrawList* drawList) override
		{
			m_counts.drawList = drawList;
		}

	private:
		Counts& m_counts;
	};

	// a system with an input, without window and GPU
	struct Fixture
	{
		Counts counts;
		Input input;
		UiSystem ui{ std::make_unique<CountingBackend>(counts) };

		Fixture()
		{
			ui.SetSize(1920, 1080);
		}

		void Frame(float deltaTime = 0.016f)
		{
			input.SetKeyboardCaptured(false);
			input.SetMouseCaptured(false);
			ui.ProcessInput(input, true, true);
			ui.Update(deltaTime);
			input.Update();
		}

		void MoveTo(const UiElement& element)
		{
			const UiBounds bounds = element.GetBounds();
			input.SetMousePosition({ static_cast<short>(bounds.x + bounds.width * 0.5f), static_cast<short>(bounds.y + bounds.height * 0.5f) });
		}

		void Press(unsigned short key)
		{
			input.PushKeyEvent(key, Input::KeyState::Pressed);
		}

		void Release(unsigned short key)
		{
			input.PushKeyEvent(key, Input::KeyState::Released);
		}

		void Tap(unsigned short key)
		{
			Press(key);
			Frame();
			Release(key);
			Frame();
		}

		void Click(const UiElement& element)
		{
			MoveTo(element);
			Frame();
			Press(VK_LBUTTON);
			Frame();
			Release(VK_LBUTTON);
			Frame();
		}

		UiDocument Load(const std::string& body, const std::string& style = "", const std::string& bodyAttributes = "")
		{
			const std::string rml = "<rml><head><link type=\"text/rcss\" href=\"engine:base.rcss\"/><style>body { width: 100%; height: 100%; } "
				+ style + "</style></head><body " + bodyAttributes + ">" + body + "</body></rml>";

			UiDocument document = ui.LoadDocumentFromMemory(rml);
			document.Show();
			Frame();

			return document;
		}
	};

	bool HasMessage(const std::vector<UiMessage>& messages, const std::string& part)
	{
		for (const UiMessage& message : messages)
			if (message.text.find(part) != std::string::npos)
				return true;

		return false;
	}

	std::vector<std::string> GetLines(const UiElement& element)
	{
		Rml::Element* native = static_cast<Rml::ObserverPtr<Rml::Element>*>(element.GetNative())->get();
		Rml::ElementText* text = rmlui_dynamic_cast<Rml::ElementText*>(native->GetFirstChild());

		std::vector<std::string> result;

		if (text)
			for (const auto& line : text->GetLines())
				result.push_back(line.text);

		return result;
	}
}

TEST_SUITE("Ui")
{
	TEST_CASE("layout follows the size of the output and the scale")
	{
		Fixture fixture;
		const UiDocument document = fixture.Load("<div id=\"box\"/>", "#box { width: 100dp; height: 50dp; }");
		const UiElement box = document.Find("box");

		CHECK(box.GetBounds().width == doctest::Approx(100.0f));
		CHECK(box.GetBounds().height == doctest::Approx(50.0f));

		fixture.ui.SetSize(2560, 1440);
		fixture.Frame();
		CHECK(fixture.ui.GetPixelRatio() == doctest::Approx(4.0f / 3.0f));
		CHECK(box.GetBounds().width == doctest::Approx(100.0f * 4.0f / 3.0f).epsilon(0.01));

		fixture.ui.SetScale(1.5f);
		fixture.Frame();
		CHECK(box.GetBounds().width == doctest::Approx(200.0f).epsilon(0.01));

		CHECK(fixture.counts.drawList != nullptr);
		CHECK(fixture.counts.drawList->width == 2560);
	}

	TEST_CASE("clicks, changes and the keys of a menu")
	{
		Fixture fixture;
		int clicks = 0;
		int backs = 0;
		std::string value;

		UiDocument document = fixture.Load(
			"<button id=\"first\">first</button><button id=\"second\">second</button><input id=\"text\" type=\"text\"/>",
			"button, input { display: block; }");

		document.Find("first").On(UiEventType::Click, [&clicks](UiEvent&) { clicks++; });
		document.Find("second").On(UiEventType::Click, [&clicks](UiEvent&) { clicks += 10; });
		document.Find("text").On(UiEventType::Change, [&value](UiEvent& event) { value = event.value; });
		document.SetBackHandler([&backs]() { backs++; });

		fixture.Click(document.Find("first"));
		CHECK(clicks == 1);

		// a document which isn't modal leaves the keys to the game
		fixture.Press('A');
		fixture.Frame();
		CHECK_FALSE(fixture.input.IsKeyConsumed('A'));
		fixture.Release('A');
		fixture.Frame();

		document.Show(true);
		fixture.Frame();
		CHECK(fixture.ui.HasModalDocument());
		CHECK(fixture.ui.IsWantingMouse());
		CHECK(fixture.ui.IsWantingKeyboard());

		document.Find("first").Focus();
		fixture.Tap(VK_DOWN);
		fixture.Tap(VK_RETURN);
		CHECK(clicks == 11);

		fixture.Press('A');
		fixture.Frame();
		CHECK(fixture.input.IsKeyConsumed('A'));
		fixture.Release('A');
		fixture.Frame();

		fixture.Click(document.Find("text"));
		CHECK(fixture.ui.IsTextInputActive());
		fixture.input.PushTextInput(L'h');
		fixture.input.PushTextInput(L'i');
		fixture.Frame();
		CHECK(value == "hi");

		// the composition of an input method replaces itself
		fixture.ui.StartComposition();
		fixture.ui.SetComposition("に", 1);
		fixture.ui.SetComposition("にほ", 2);
		fixture.ui.CommitComposition("日本");
		fixture.Frame();
		CHECK(document.Find("text").GetValue() == "hi日本");

		// escape first leaves the menu through its handler
		fixture.Tap(VK_ESCAPE);
		CHECK(backs == 1);
	}

	TEST_CASE("pads navigate modal documents")
	{
		Fixture fixture;
		int clicks = 0;

		UiDocument document = fixture.Load("<button id=\"first\">first</button><button id=\"second\">second</button>", "button { display: block; }");
		document.Find("second").On(UiEventType::Click, [&clicks](UiEvent&) { clicks++; });
		document.Show(true);
		document.Find("first").Focus();
		fixture.Frame();

		GamepadReading reading;
		reading.isConnected = true;

		const auto send = [&](std::initializer_list<GamepadButton> buttons)
			{
				reading.buttons = {};

				for (const GamepadButton button : buttons)
					reading.buttons[static_cast<size_t>(button)] = true;

				fixture.input.SetGamepadReading(0, reading);
				fixture.Frame();
			};

		send({ GamepadButton::Down });
		send({});
		send({ GamepadButton::A });
		CHECK(clicks == 1);
		CHECK(fixture.input.IsGamepadCaptured());
		CHECK(fixture.input.IsGamepadButtonConsumed(GamepadButton::A));
	}

	TEST_CASE("data models, lists and commands")
	{
		Fixture fixture;

		UiDataModel model = fixture.ui.CreateDataModel("test");
		model.SetString("title", "a <b> title");
		model.SetInteger("health", 10);
		model.CreateList("rows", { "name", "count" });

		int64_t used = 0;
		model.SetCommand("use", [&used](std::span<const UiValue> arguments) { used = std::get<std::int64_t>(arguments[0]); });

		UiDocument document = fixture.Load("<p id=\"title\">{{ title }}</p><p id=\"health\">{{ health }}</p>"
			"<div id=\"rows\"><button data-for=\"row : rows\" data-event-click=\"use(row.count)\">{{ row.name }}</button></div>",
			"button { display: block; }", "data-model=\"test\"");

		CHECK(GetLines(document.Find("health")) == std::vector<std::string>{ "10" });

		model.SetInteger("health", 25);
		model.AddRow("rows", { std::string("sword"), std::int64_t(1) });
		model.AddRow("rows", { std::string("bow"), std::int64_t(7) });
		fixture.Frame();

		CHECK(GetLines(document.Find("health")) == std::vector<std::string>{ "25" });
		CHECK(model.GetListSize("rows") == 2);

		// the template of data-for stays as a hidden element behind the rows
		const UiElement rows = document.Find("rows");
		CHECK(rows.GetChildCount() >= 2);

		fixture.Click(rows.GetChild(1));
		CHECK(used == 7);

		model.SetCell("rows", 1, "name", std::string("crossbow"));
		fixture.Frame();
		CHECK(std::get<std::string>(model.GetCell("rows", 1, "name")) == "crossbow");
		CHECK(GetLines(rows.GetChild(1)) == std::vector<std::string>{ "crossbow" });

		model.RemoveRow("rows", 0);
		fixture.Frame();
		CHECK(GetLines(rows.GetChild(0)) == std::vector<std::string>{ "crossbow" });
	}

	TEST_CASE("text is not read as markup")
	{
		Fixture fixture;
		const UiDocument document = fixture.Load("<p id=\"text\">a</p>");
		UiElement text = document.Find("text");

		text.SetText("1 < 2 & <b>");
		fixture.Frame();

		CHECK(GetLines(text) == std::vector<std::string>{ "1 < 2 & <b>" });
		CHECK(text.GetChildCount() == 1);
	}

	TEST_CASE("drag and drop")
	{
		Fixture fixture;
		std::string dropped;
		int started = 0;

		UiDocument document = fixture.Load("<div id=\"item\"/><div id=\"slot\"/>",
			"div { width: 60dp; height: 60dp; } #item { drag: clone; } #slot { margin-top: 100dp; }");

		document.Find("item").On(UiEventType::DragStart, [&started](UiEvent&) { started++; });
		document.Find("slot").On(UiEventType::Drop, [&dropped](UiEvent& event) { dropped = event.dragged.GetId(); });

		fixture.MoveTo(document.Find("item"));
		fixture.Frame();
		fixture.Press(VK_LBUTTON);
		fixture.Frame();
		fixture.MoveTo(document.Find("slot"));
		fixture.Frame();
		fixture.Frame();
		CHECK(fixture.ui.IsWantingMouse());
		fixture.Release(VK_LBUTTON);
		fixture.Frame();

		CHECK(started == 1);
		CHECK(dropped == "item");
	}

	TEST_CASE("Japanese lines break between characters, Korean ones at spaces")
	{
		Fixture fixture;
		const UiDocument document = fixture.Load(
			"<p id=\"japanese\">あいうえお。かきくけこ、「さしすせそ」たちつてと。なにぬねの</p>"
			"<p id=\"korean\">가나다라마바사아자차카타파하가나다라마바사아자차카타파하</p>"
			"<p id=\"words\">unbreakableunbreakableunbreakableunbreakable</p>",
			"p { width: 130dp; }");

		const std::vector<std::string> lines = GetLines(document.Find("japanese"));
		CHECK(lines.size() > 3);

		for (const std::string& line : lines)
		{
			CHECK_FALSE(line.starts_with("。"));
			CHECK_FALSE(line.starts_with("、"));
			CHECK_FALSE(line.starts_with("」"));
			CHECK_FALSE(line.ends_with("「"));
		}

		CHECK(GetLines(document.Find("korean")).size() == 1);
		CHECK(GetLines(document.Find("words")).size() == 1);
	}

	TEST_CASE("only the visible rows of a long list are elements")
	{
		Fixture fixture;
		const UiDocument document = fixture.Load("<div id=\"rows\"/>", "#rows { height: 400dp; overflow: hidden auto; }");

		const std::shared_ptr<UiVirtualList> list = fixture.ui.CreateVirtualList(document.Find("rows"), 40.0f,
			[](UiElement) {}, [](UiElement row, size_t index) { row.SetText(std::to_string(index)); });

		list->SetCount(1000);
		fixture.Frame();
		fixture.Frame();

		CHECK(list->GetRowCount() >= 10);
		CHECK(list->GetRowCount() < 20);

		list->ScrollTo(500);
		fixture.Frame();
		fixture.Frame();

		bool isFound = false;
		const UiElement spacer = document.Find("rows").GetChild(0);

		for (int i = 0; i < spacer.GetChildCount(); i++)
			isFound |= list->GetIndex(spacer.GetChild(i)) == 500;

		CHECK(isFound);
	}

	TEST_CASE("errors of documents name the file and the line")
	{
		Fixture fixture;
		fixture.ui.TakeMessages();

		fixture.Load("<div id=\"a\"/>", "\n\n#a { width: nonsense; }");
		const std::vector<UiMessage> messages = fixture.ui.TakeMessages();

		CHECK(HasMessage(messages, "memory.rml"));
		CHECK_THROWS(fixture.ui.LoadDocument("no_such_document.rml"));
	}

	TEST_CASE("nothing stays after many documents and systems")
	{
		Fixture fixture;
		const std::vector<std::byte> pixels(16 * 16 * 4, std::byte(255));

		for (int i = 0; i < 100; i++)
		{
			fixture.ui.CreateImage("image", pixels, 16, 16);
			UiDocument document = fixture.Load("<img src=\"image:image\"/><p>text " + std::to_string(i) + "</p>");
			document.Close();
			fixture.Frame();
		}

		fixture.ui.RemoveImage("image");
		fixture.Frame();

		CHECK(fixture.counts.geometries.size() < 8);
		CHECK(fixture.counts.textures.size() < 8);

		for (int i = 0; i < 10; i++)
		{
			Counts counts;

			{
				UiSystem ui(std::make_unique<CountingBackend>(counts));
				UiDocument document = ui.LoadDocumentFromMemory("<rml><head/><body style=\"font-family: ui; font-size: 20px\">text</body></rml>");
				document.Show();
				ui.Update(0.016f);
				CHECK_FALSE(counts.geometries.empty());
			}

			CHECK(counts.geometries.empty());
			CHECK(counts.textures.empty());
		}
	}
}
