// editing of UI documents in the editor: the files with their history, what is done with elements and styles, and the
// preview with the picking and dragging in it
#include "EditorUiDocument.h"
#include "EditorUiEditing.h"
#include "EditorUiLayout.h"
#include "EditorUiPreview.h"
#include "EditorUiValues.h"
#include "Includes/CppIncludes.h"
#include "Ui/UiSystem.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <fstream>

namespace
{
	constexpr size_t none = UiSource::none;

	// draws nothing
	class SilentBackend : public UiRenderBackend
	{
	public:
		virtual UiGeometryHandle CreateGeometry(std::span<const UiVertex>, std::span<const int>) override { return m_next++; }
		virtual void ReleaseGeometry(UiGeometryHandle) override {}
		virtual UiTextureHandle CreateTexture(std::span<const std::byte>, unsigned int, unsigned int) override { return m_next++; }

		virtual UiTextureHandle LoadImageFile(const std::string&, unsigned int&, unsigned int&, std::string& error) override
		{
			error = "tests have no files";
			return 0;
		}

		virtual UiTextureHandle CreateEngineTexture(std::shared_ptr<IndexedTexture>) override { return 0; }
		virtual void ReleaseTexture(UiTextureHandle) override {}
		virtual void SetDrawList(const UiDrawList*) override {}

	private:
		unsigned int m_next = 1;
	};

	constexpr const char* sheet =
		"/* looks */\r\n"
		".panel { position: absolute; background-color: #161c2c; }\r\n"
		".row { height: 40dp; }\r\n"
		"#box { left: 100dp; top: 50dp; width: 200dp; height: 100dp; }\r\n";

	constexpr const char* document =
		"<rml>\r\n"
		"<head>\r\n"
		"\t<link type=\"text/rcss\" href=\"engine:base.rcss\"/>\r\n"
		"\t<link type=\"text/rcss\" href=\"look.rcss\"/>\r\n"
		"\t<style>\r\n"
		"\t\tbody { width: 100%; height: 100%; }\r\n"
		"\t\t#corner { right: 10%; bottom: 20px; width: 100dp; height: 40dp; }\r\n"
		"\t\t.row:hover { color: #ff0000; }\r\n"
		"\t</style>\r\n"
		"</head>\r\n"
		"<body data-model=\"hud\">\r\n"
		"\t<!-- a comment -->\r\n"
		"\t<div id=\"box\" class=\"panel\"></div>\r\n"
		"\t<div id=\"corner\" class=\"panel\"></div>\r\n"
		"\t<div id=\"list\">\r\n"
		"\t\t<p class=\"row\">One</p>\r\n"
		"\t\t<p class=\"row\">Two {{ count }}</p>\r\n"
		"\t\t<button class=\"row\" endpoint=\"menu/go\">Go</button>\r\n"
		"\t</div>\r\n"
		"</body>\r\n"
		"</rml>\r\n";

	std::string ReadFile(const std::filesystem::path& path)
	{
		std::ifstream stream(path, std::ios::binary);

		return std::string(std::istreambuf_iterator<char>(stream), {});
	}

	void WriteFile(const std::filesystem::path& path, const std::string& text)
	{
		std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
	}

	struct Folder
	{
		std::filesystem::path path;

		Folder()
		{
			static int count = 0;
			path = std::filesystem::temp_directory_path() / std::format("TeleiosUiEditorTests-{}-{}", GetCurrentProcessId(), count++);
			std::filesystem::remove_all(path);
			std::filesystem::create_directories(path);
		}

		~Folder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}

		Folder(const Folder&) = delete;
		Folder& operator=(const Folder&) = delete;
		Folder(Folder&&) = delete;
		Folder& operator=(Folder&&) = delete;
	};

	// the test document in a folder, shown as the editor does it: at 1280x720 in a window of 1920x1080
	struct Fixture
	{
		Folder folder;
		EditorUiDocument edited;
		UiSystem ui{ std::make_unique<SilentBackend>() };
		EditorUiPreview preview{ ui, folder.path / "settings" };
		EditorUiCanvas canvas;

		Fixture()
		{
			WriteFile(folder.path / "look.rcss", sheet);
			WriteFile(folder.path / "screen.rml", document);

			std::string problem;
			REQUIRE(edited.Open(folder.path / "screen.rml", problem));

			ui.SetSize(1920, 1080);
			ui.SetView(UiView{ 1280, 720, 100.0f, 50.0f, 0.5f, false });
			Update();
		}

		Fixture(const Fixture&) = delete;
		Fixture& operator=(const Fixture&) = delete;
		Fixture(Fixture&&) = delete;
		Fixture& operator=(Fixture&&) = delete;

		// as a frame of the editor: the preview follows, then the application updates the interface
		void Update()
		{
			preview.Refresh(edited);
			ui.SetSize(1920, 1080);
			ui.Update(0.016f);
		}

		size_t Find(const char* path) const
		{
			const size_t result = edited.GetSource().FindByPath(path);
			REQUIRE(result != none);

			return result;
		}

		void Drag(EditorUiLayout::Point from, EditorUiLayout::Point to)
		{
			EditorUiCanvas::Input input;
			input.point = from;
			input.isPressed = input.isDown = true;
			canvas.Update(edited, preview, input);
			Update();

			input.isPressed = false;
			input.point = to;
			canvas.Update(edited, preview, input);
			Update();

			input.isDown = false;
			canvas.Update(edited, preview, input);
			Update();
		}
	};
}

TEST_SUITE("EditorUi")
{
	TEST_CASE("lengths and colours are read and written")
	{
		using namespace EditorUiValues;

		REQUIRE(ParseLength(" 12.5dp "));
		CHECK(ParseLength("12.5dp")->value == doctest::Approx(12.5f));
		CHECK(ParseLength("50%")->unit == "%");
		CHECK(ParseLength("-4px")->value == doctest::Approx(-4.0f));
		CHECK(ParseLength("0")->unit.empty());
		CHECK_FALSE(ParseLength("auto"));
		CHECK_FALSE(ParseLength("1dp 2dp"));
		CHECK(Format({ 12.0f, "dp" }) == "12dp");
		CHECK(Format({ 33.333f, "%" }) == "33.33%");

		const Scales scales{ 2.0f, 500.0f, 1000.0f, 800.0f, 20.0f };
		CHECK(ToPixels({ 10.0f, "dp" }, scales) == doctest::Approx(20.0f));
		CHECK(ToPixels({ 10.0f, "%" }, scales) == doctest::Approx(50.0f));
		CHECK(ToPixels({ 10.0f, "vh" }, scales) == doctest::Approx(80.0f));
		CHECK(ToPixels({ 2.0f, "em" }, scales) == doctest::Approx(40.0f));
		CHECK(Format(FromPixels(21.0f, "dp", scales)) == "11dp");
		CHECK(Format(FromPixels(21.0f, "dp", scales, 8.0f)) == "8dp");
		CHECK(Format(FromPixels(12.0f, "%", scales)) == "2.4%");

		CHECK(FormatColor(*ParseColor("#f00")) == "#ff0000");
		CHECK(FormatColor(*ParseColor("#11223344")) == "#11223344");
		CHECK(FormatColor(*ParseColor("rgba(255, 0, 16, 128)")) == "#ff001080");
		CHECK_FALSE(ParseColor("#12345"));
		CHECK_FALSE(ParseColor("nothing"));
	}

	TEST_CASE("the picture keeps the size of the game and is scaled into the middle")
	{
		const UiBounds area{ 200.0f, 20.0f, 960.0f, 600.0f };
		const UiView view = EditorUiLayout::Fit(area, { "", 1920, 1080 }, 0.0f);

		CHECK(view.width == 1920);
		CHECK(view.scale == doctest::Approx(0.5f));
		CHECK(view.x == doctest::Approx(200.0f));
		CHECK(view.y == doctest::Approx(50.0f));
		CHECK(EditorUiLayout::ToLayout(view, { 680.0f, 320.0f }).x == doctest::Approx(960.0f));

		// never larger than the output itself, and free takes the middle as it is
		CHECK(EditorUiLayout::Fit(area, { "", 320, 200 }, 0.0f).scale == doctest::Approx(1.0f));
		CHECK(EditorUiLayout::Fit(area, { "", 0, 0 }, 16.0f).width == 960);
	}

	TEST_CASE("a drag writes the properties which an element has, in their units")
	{
		using EditorUiLayout::Handle;

		EditorUiLayout::DragStart start;
		start.horizontal = { 1.0f, 1000.0f, 1280.0f, 720.0f, 16.0f };
		start.vertical = { 1.0f, 500.0f, 1280.0f, 720.0f, 16.0f };
		start.left = EditorUiValues::Length{ 10.0f, "%" };
		start.bottom = EditorUiValues::Length{ 24.0f, "dp" };
		start.contentWidth = 100.0f;
		start.contentHeight = 50.0f;

		const auto find = [](const std::vector<EditorUiLayout::Write>& writes, std::string_view property) -> std::string
			{
				for (const EditorUiLayout::Write& write : writes)
					if (write.property == property)
						return write.value;

				return "-";
			};

		auto writes = EditorUiLayout::Drag(start, Handle::Move, 50.0f, 10.0f, 1.0f);
		CHECK(find(writes, "left") == "15%");
		CHECK(find(writes, "bottom") == "14dp");
		CHECK(writes.size() == 2);

		// the right side of one which is placed by its left grows, the left side moves with it
		writes = EditorUiLayout::Drag(start, Handle::Right, 20.0f, 0.0f, 1.0f);
		CHECK(find(writes, "width") == "120dp");
		CHECK(writes.size() == 1);

		writes = EditorUiLayout::Drag(start, Handle::Left, 20.0f, 0.0f, 1.0f);
		CHECK(find(writes, "width") == "80dp");
		CHECK(find(writes, "left") == "12%");

		// placed by the bottom: dragging the bottom edge down moves the anchor
		writes = EditorUiLayout::Drag(start, Handle::Bottom, 0.0f, 10.0f, 1.0f);
		CHECK(find(writes, "height") == "60dp");
		CHECK(find(writes, "bottom") == "14dp");

		// never less than nothing
		CHECK(find(EditorUiLayout::Drag(start, Handle::Right, -500.0f, 0.0f, 1.0f), "width") == "0dp");

		// stretched between both sides
		start.right = EditorUiValues::Length{ 100.0f, "dp" };
		writes = EditorUiLayout::Drag(start, Handle::Move, 10.0f, 0.0f, 1.0f);
		CHECK(find(writes, "left") == "11%");
		CHECK(find(writes, "right") == "90dp");
		writes = EditorUiLayout::Drag(start, Handle::Right, 10.0f, 0.0f, 1.0f);
		CHECK(find(writes, "right") == "90dp");
		CHECK(writes.size() == 1);
	}

	TEST_CASE("an element which is dragged among others goes before or behind them")
	{
		const std::vector<UiBounds> column = { { 0, 0, 100, 20 }, { 0, 20, 100, 20 } };
		const UiBounds parent{ 0, 0, 100, 100 };

		CHECK(EditorUiLayout::FindPlace(column, parent, { 50, 5 }, false).index == 0);
		CHECK(EditorUiLayout::FindPlace(column, parent, { 50, 25 }, false).index == 1);
		CHECK(EditorUiLayout::FindPlace(column, parent, { 50, 90 }, false).index == 2);
		CHECK(EditorUiLayout::FindPlace(column, parent, { 50, 90 }, false).from.y == doctest::Approx(40.0f));

		const std::vector<UiBounds> row = { { 0, 0, 20, 20 }, { 20, 0, 20, 20 } };
		CHECK(EditorUiLayout::FindPlace(row, parent, { 15, 10 }, true).index == 1);
		CHECK(EditorUiLayout::FindPlace(row, parent, { 5, 30 }, true).index == 2);
		CHECK(EditorUiLayout::FindPlace({}, parent, { 5, 30 }, false).index == 0);
	}

	TEST_CASE("a document and its sheets are changed, undone and saved with the bytes of before")
	{
		Folder folder;
		WriteFile(folder.path / "look.rcss", sheet);
		WriteFile(folder.path / "screen.rml", document);

		EditorUiDocument edited;
		std::string problem;
		CHECK_FALSE(edited.Open(folder.path / "missing.rml", problem));
		REQUIRE(edited.Open(folder.path / "screen.rml", problem));

		const std::vector<EditorUiDocument::Sheet> sheets = edited.GetSheets();
		REQUIRE(sheets.size() == 2);
		CHECK(sheets[0].label == "look.rcss");
		CHECK(sheets[1].label == "<style>");
		CHECK(edited.GetLineOffset(sheets[1]) == 4);
		CHECK_FALSE(edited.IsModified());

		const size_t one = edited.GetSource().FindByPath("rml[0]/body[0]/div[2]/p[0]");
		REQUIRE(one != none);
		CHECK(EditorUiEditing::SetText(edited, one, "First"));
		CHECK(edited.ChangeStyles(sheets[0], [](UiStyleSource& styles)
			{
				return styles.SetProperty(styles.GetPath(1), "height", "50dp").has_value();
			}));

		CHECK(edited.IsModified());
		CHECK(edited.GetModifiedFiles().size() == 2);

		// nothing of the disk until it is saved
		CHECK(ReadFile(folder.path / "screen.rml") == document);

		edited.Undo();
		edited.Undo();
		CHECK_FALSE(edited.IsModified());
		CHECK_FALSE(edited.CanUndo());
		edited.Redo();
		edited.Redo();
		REQUIRE(edited.Save(problem));
		CHECK(ReadFile(folder.path / "screen.rml").find("First") != std::string::npos);
		CHECK(ReadFile(folder.path / "screen.rml").find("<!-- a comment -->") != std::string::npos);
		CHECK(ReadFile(folder.path / "look.rcss").find(".row { height: 50dp; }") != std::string::npos);
		CHECK_FALSE(std::filesystem::exists(folder.path / "screen.rml.saving"));

		edited.Undo();
		edited.Undo();
		REQUIRE(edited.Save(problem));
		CHECK(ReadFile(folder.path / "screen.rml") == document);
		CHECK(ReadFile(folder.path / "look.rcss") == sheet);

		SUBCASE("changes with one key are one step, also over two files")
		{
			for (const char* value : { "1dp", "2dp", "3dp" })
			{
				CHECK(EditorUiEditing::SetStyle(edited, one, {}, "left", value, 7));
				CHECK(EditorUiEditing::SetStyle(edited, one, { true, 0, edited.GetStyles(sheets[0]).GetPath(1) }, "top", value, 7));
			}

			edited.Undo();
			CHECK_FALSE(edited.IsModified());
			edited.Redo();
			CHECK(edited.GetFiles()[1].text.find("top: 3dp") != std::string::npos);
			edited.Discard();
			CHECK_FALSE(edited.CanRedo());
			CHECK_FALSE(edited.IsModified());
		}

		SUBCASE("a file which someone else wrote is seen")
		{
			CHECK(edited.GetChangedOnDisk().empty());
			WriteFile(folder.path / "look.rcss", "p { }");
			REQUIRE(edited.GetChangedOnDisk().size() == 1);
			CHECK(edited.GetChangedOnDisk().front().filename() == "look.rcss");
			REQUIRE(edited.Reload(problem));
			CHECK(edited.GetChangedOnDisk().empty());
			CHECK_FALSE(edited.CanUndo());
		}

		SUBCASE("saved into another folder the links lead to the same sheets")
		{
			std::filesystem::create_directories(folder.path / "other");
			REQUIRE(edited.SaveAs(folder.path / "other" / "copy.rml", problem));
			CHECK(ReadFile(folder.path / "other" / "copy.rml").find("href=\"../look.rcss\"") != std::string::npos);
			CHECK(edited.GetSheets().size() == 2);
			CHECK(ReadFile(folder.path / "screen.rml") == document);
		}

		SUBCASE("a new document comes from a template and has no file")
		{
			edited.New(folder.path);
			CHECK(edited.GetPath().empty());
			CHECK_FALSE(edited.IsModified());
			CHECK(edited.GetSource().FindBody() != none);
			CHECK_FALSE(edited.Save(problem));
			CHECK(EditorUiEditing::Add(edited, none, EditorUiEditing::Kind::Button));
			REQUIRE(edited.SaveAs(folder.path / "new.rml", problem));
			CHECK(ReadFile(folder.path / "new.rml").find("<button>Button</button>") != std::string::npos);
		}
	}

	TEST_CASE("elements are added, moved, wrapped and removed, and the changed one is selected")
	{
		using namespace EditorUiEditing;

		EditorUiDocument edited;
		edited.New({});
		const std::string empty = edited.GetSource().GetText();

		const auto selected = [&edited]() { return edited.GetSource().GetElements()[edited.GetSelected()].tag; };
		const auto body = [&edited]() { return edited.GetSource().FindBody(); };

		REQUIRE(Add(edited, none, Kind::Panel));
		CHECK(selected() == "div");
		// into the panel
		REQUIRE(Add(edited, edited.GetSelected(), Kind::Text));
		CHECK(selected() == "p");
		// behind the text, which is no container
		REQUIRE(Add(edited, edited.GetSelected(), Kind::Button));
		CHECK(selected() == "button");
		CHECK(GetChildren(edited.GetSource(), GetChildren(edited.GetSource(), body()).front()).size() == 2);

		REQUIRE(Duplicate(edited, edited.GetSelected()));
		CHECK(selected() == "button");
		REQUIRE(Wrap(edited, edited.GetSelected()));
		CHECK(selected() == "div");
		CHECK(GetChildren(edited.GetSource(), edited.GetSelected()).size() == 1);

		// the wrapper out of the panel, in front of it
		REQUIRE(Move(edited, edited.GetSelected(), body(), 0));
		CHECK(GetChildren(edited.GetSource(), body()).size() == 2);
		CHECK(edited.GetSelected() == GetChildren(edited.GetSource(), body()).front());

		// and back into a panel which follows it
		REQUIRE(Move(edited, edited.GetSelected(), GetChildren(edited.GetSource(), body()).back(), 0));
		CHECK(GetChildren(edited.GetSource(), body()).size() == 1);
		CHECK(selected() == "div");

		REQUIRE(Remove(edited, edited.GetSelected()));
		CHECK(edited.GetSelected() == none);
		CHECK_FALSE(Remove(edited, body()));

		while (edited.CanUndo())
			edited.Undo();

		CHECK(edited.GetSource().GetText() == empty);
	}

	TEST_CASE("ids, classes, endpoints and styles are changed, with warnings and rows")
	{
		using namespace EditorUiEditing;

		Folder folder;
		WriteFile(folder.path / "look.rcss", sheet);
		WriteFile(folder.path / "screen.rml", document);

		EditorUiDocument edited;
		std::string problem;
		REQUIRE(edited.Open(folder.path / "screen.rml", problem));

		const auto find = [&edited](const char* path) { return edited.GetSource().FindByPath(path); };

		CHECK(GetSheetClasses(edited) == std::set<std::string>{ "panel", "row" });
		edited.Select(find("#box"));
		CHECK(SetAttribute(edited, find("#box"), "id", "crate"));
		CHECK(edited.GetSelected() == find("#crate"));
		CHECK(SetClass(edited, find("#crate"), "wide", true));
		CHECK_FALSE(SetClass(edited, find("#crate"), "wide", true));
		CHECK(GetClasses(edited.GetSource(), find("#crate")) == std::vector<std::string>{ "panel", "wide" });
		CHECK(SetClass(edited, find("#crate"), "wide", false));

		CHECK(SetAttribute(edited, find("#crate"), "id", "corner"));
		const std::vector<std::string> warnings = GetWarnings(edited.GetSource(), edited.GetSelected());
		REQUIRE_FALSE(warnings.empty());
		CHECK(warnings.front().find("used 2 times") != std::string::npos);
		edited.Undo();

		const size_t bound = find("rml[0]/body[0]/div[2]/p[1]");
		CHECK(GetWarnings(edited.GetSource(), bound).front().find("{{") != std::string::npos);

		const char* button = "rml[0]/body[0]/div[2]/button[0]";
		CHECK(SetEndpoint(edited, find(button), "menu/start", "click"));
		CHECK(EditorUiEditing::ToggleEndpointEvent(edited.GetSource(), find(button), "hover") == "click hover");
		CHECK(EditorUiEditing::ToggleEndpointEvent(edited.GetSource(), find(button), "click").empty());
		CHECK(SetEndpointValue(edited, find(button), "count", "3"));
		REQUIRE(edited.GetSource().GetEndpoints().size() == 1);
		CHECK(edited.GetSource().GetEndpoints().front().name == "menu/start");
		CHECK(edited.GetSource().GetEndpoints().front().values.front().second == "3");

		CHECK(SetStyle(edited, find(button), {}, "width", "20dp"));
		CHECK(SetStyle(edited, find(button), {}, "width", ""));
		CHECK(edited.GetSource().FindAttribute(find(button), "style") == nullptr);

		const std::optional<StyleTarget> rule = AddRule(edited, 0, ".added");
		REQUIRE(rule);
		CHECK(SetStyle(edited, find(button), *rule, "color", "#ffffff"));
		CHECK(edited.GetFiles()[1].text.find(".added {") != std::string::npos);

		const std::vector<Row> rows = GetRows(edited.GetSource(), "");
		REQUIRE(rows.size() == 7);
		CHECK(rows[0].label == "body");
		CHECK(rows[4].label == "p .row  \"One\"");
		CHECK(rows[4].depth == 2);
		// what matches and what is around it
		CHECK(GetRows(edited.GetSource(), "two").size() == 3);
		// a collapsed branch keeps its row, and a search looks into it
		const std::set<std::string> collapsed = { edited.GetSource().GetPath(find("#list")) };
		CHECK(GetRows(edited.GetSource(), "", collapsed).size() == 4);
		CHECK(GetRows(edited.GetSource(), "two", collapsed).size() == 3);
	}

	TEST_CASE("the preview is laid out for the size of the view and picks elements")
	{
		Fixture fixture;

		const UiElement body = fixture.preview.FindElement(fixture.edited.GetSource().FindBody());
		REQUIRE(body.IsValid());
		CHECK(body.GetBounds().width == doctest::Approx(1280.0f));
		CHECK(fixture.ui.GetPixelRatio() == doctest::Approx(720.0f / 1080.0f));

		const UiRect area = fixture.ui.GetDrawList().area;
		CHECK(area.left == 100);
		CHECK(area.top == 50);
		CHECK(area.right == 740);
		CHECK(area.bottom == 410);

		const size_t box = fixture.Find("#box");
		const UiBounds bounds = fixture.preview.FindElement(box).GetBounds();
		CHECK(bounds.x == doctest::Approx(100.0f * 2.0f / 3.0f).epsilon(0.02));
		CHECK(fixture.preview.Pick(fixture.edited.GetSource(), { bounds.x + 5.0f, bounds.y + 5.0f }) == box);
		CHECK(fixture.preview.Pick(fixture.edited.GetSource(), { 1270.0f, 400.0f }) == fixture.edited.GetSource().FindBody());
		CHECK(fixture.preview.IsAbsolute(box));

		// the size of the window comes back without the view
		fixture.ui.SetView(std::nullopt);
		fixture.ui.Update(0.016f);
		CHECK(body.GetBounds().width == doctest::Approx(1920.0f));
		CHECK(fixture.ui.GetDrawList().area.right == 0);
	}

	TEST_CASE("the rules of an element, how many use them, and the one which gave a value")
	{
		Fixture fixture;
		const size_t row = fixture.Find("rml[0]/body[0]/div[2]/p[0]");

		const std::vector<EditorUiPreview::RuleUse> rules = fixture.preview.GetRules(fixture.edited, row);
		REQUIRE(rules.size() == 2);
		CHECK(rules[0].selector == ".row");
		CHECK(rules[0].count == 3);
		CHECK(rules[0].label == "look.rcss:3");
		// also what applies only while the mouse is on it
		CHECK(rules[1].selector == ".row:hover");
		CHECK(rules[1].label == "<style>:8");

		const auto check = [&fixture](size_t element, const char* property, size_t sheetIndex, const char* selector)
			{
				const UiStyleValue value = fixture.preview.FindElement(element).GetComputedStyle(property);
				CAPTURE(value.sheet);
				CAPTURE(value.line);
				CAPTURE(value.selector);
				REQUIRE(value.origin == UiStyleOrigin::Rule);

				const std::optional<EditorUiEditing::StyleTarget> rule = fixture.preview.FindRule(fixture.edited, value);
				REQUIRE(rule);
				CHECK(rule->sheet == sheetIndex);

				const UiStyleSource styles = fixture.edited.GetStyles(fixture.edited.GetSheets()[rule->sheet]);
				CHECK(styles.GetRules()[styles.FindByPath(rule->rule)].selector == selector);
			};

		check(row, "height", 0, ".row");
		check(fixture.Find("#corner"), "right", 1, "#corner");
		check(fixture.edited.GetSource().FindBody(), "width", 1, "body");
	}

	TEST_CASE("a drag moves and resizes what is absolute, and reorders the rest")
	{
		Fixture fixture;
		SUBCASE("moved: written to the rule which only this element uses")
		{
			const UiBounds before = fixture.preview.FindElement(fixture.Find("#box")).GetBounds();
			const EditorUiLayout::Point from{ before.x + before.width * 0.5f, before.y + before.height * 0.5f };

			fixture.Drag(from, { from.x + 40.0f, from.y + 20.0f });

			CHECK(fixture.edited.GetFiles()[1].text.find("#box { left: 160dp; top: 80dp; width: 200dp; height: 100dp; }") != std::string::npos);
			CHECK(fixture.edited.GetFiles()[0].text == document);
			CHECK(fixture.preview.FindElement(fixture.Find("#box")).GetBounds().x == doctest::Approx(before.x + 40.0f).epsilon(0.02));

			// one step
			fixture.edited.Undo();
			CHECK_FALSE(fixture.edited.IsModified());
		}

		SUBCASE("resized at a corner")
		{
			const size_t box = fixture.Find("#box");
			fixture.edited.Select(box);
			const UiBounds before = fixture.preview.FindElement(box).GetBounds();

			fixture.Drag({ before.x + before.width, before.y + before.height }, { before.x + before.width + 20.0f, before.y + before.height + 10.0f });

			CHECK(fixture.edited.GetFiles()[1].text.find("width: 230dp; height: 115dp;") != std::string::npos);
		}

		SUBCASE("placed by its right and bottom: those change, in their units")
		{
			const size_t corner = fixture.Find("#corner");
			const UiBounds before = fixture.preview.FindElement(corner).GetBounds();
			const EditorUiLayout::Point from{ before.x + 5.0f, before.y + 5.0f };

			fixture.Drag(from, { from.x - 128.0f, from.y - 20.0f });

			const std::string text = fixture.edited.GetSource().GetText();
			CHECK(text.find("#corner { right: 20%; bottom: 40px; width: 100dp; height: 40dp; }") != std::string::npos);
		}

		SUBCASE("a drag which is cancelled leaves no step")
		{
			const UiBounds before = fixture.preview.FindElement(fixture.Find("#box")).GetBounds();

			EditorUiCanvas::Input input;
			input.point = { before.x + 10.0f, before.y + 10.0f };
			input.isPressed = input.isDown = true;
			fixture.canvas.Update(fixture.edited, fixture.preview, input);

			input.isPressed = false;
			input.point.x += 50.0f;
			fixture.canvas.Update(fixture.edited, fixture.preview, input);
			CHECK(fixture.edited.IsModified());

			input.isCancelled = true;
			fixture.canvas.Update(fixture.edited, fixture.preview, input);
			CHECK_FALSE(fixture.edited.IsModified());
			CHECK_FALSE(fixture.edited.CanUndo());
		}

		SUBCASE("a click into the selected one selects what is there")
		{
			const size_t list = fixture.Find("#list");
			fixture.edited.Select(list);
			const UiBounds first = fixture.preview.FindElement(fixture.Find("rml[0]/body[0]/div[2]/p[0]")).GetBounds();

			fixture.Drag({ first.x + 5.0f, first.y + 5.0f }, { first.x + 5.0f, first.y + 5.0f });

			CHECK(fixture.edited.GetSelected() == fixture.Find("rml[0]/body[0]/div[2]/p[0]"));
			CHECK_FALSE(fixture.edited.CanUndo());
		}

		SUBCASE("arrows move by one unit")
		{
			fixture.edited.Select(fixture.Find("#box"));
			CHECK(fixture.canvas.Nudge(fixture.edited, fixture.preview, 1.0f, 0.0f, 1.0f));
			CHECK(fixture.edited.GetFiles()[1].text.find("left: 101dp") != std::string::npos);
		}

		SUBCASE("others change their place among their neighbours")
		{
			const UiBounds first = fixture.preview.FindElement(fixture.Find("rml[0]/body[0]/div[2]/p[0]")).GetBounds();
			const UiBounds second = fixture.preview.FindElement(fixture.Find("rml[0]/body[0]/div[2]/p[1]")).GetBounds();

			fixture.Drag({ first.x + 5.0f, first.y + first.height * 0.5f }, { first.x + 5.0f, second.y + second.height * 0.8f });

			const std::string text = fixture.edited.GetSource().GetText();
			CHECK(text.find("Two {{ count }}") < text.find(">One<"));
			CHECK(text.find(">One<") < text.find(">Go<"));
		}
	}

	TEST_CASE("sample values are kept for each document and not in it")
	{
		Fixture fixture;

		std::vector<UiPreviewModelInfo> models = fixture.preview.GetModels();
		REQUIRE(models.size() == 1);
		CHECK(models[0].name == "hud");

		fixture.preview.SetValue("hud", "count", UiValue(std::string("seven")));
		CHECK_FALSE(fixture.edited.IsModified());

		// a later run of the editor: one preview for each UiSystem
		UiSystem later{ std::make_unique<SilentBackend>() };
		EditorUiPreview again{ later, fixture.folder.path / "settings" };
		later.SetSize(1280, 720);
		fixture.preview.Close();
		REQUIRE(again.Refresh(fixture.edited));

		models = again.GetModels();
		REQUIRE(models.size() == 1);
		REQUIRE(models[0].values.size() == 1);
		CHECK(std::get<std::string>(models[0].values[0].value) == "seven");
	}

	TEST_CASE("each sample document opens, saves with the same bytes, and shows after changes")
	{
		// of the repository, tests run in Build/<configuration>
		const std::filesystem::path samples = "../../Sandbox/Ui";

		Folder folder;
		std::filesystem::copy(samples, folder.path, std::filesystem::copy_options::recursive);

		UiSystem ui{ std::make_unique<SilentBackend>() };
		EditorUiPreview preview{ ui, folder.path / "settings" };
		ui.SetSize(1920, 1080);

		size_t count = 0;

		for (const auto& entry : std::filesystem::directory_iterator(samples))
		{
			if (entry.path().extension() != ".rml")
				continue;

			CAPTURE(entry.path().string());
			count++;

			EditorUiDocument edited;
			std::string problem;
			REQUIRE(edited.Open(folder.path / entry.path().filename(), problem));
			REQUIRE(preview.Refresh(edited));
			ui.Update(0.016f);

			CHECK(edited.GetChangedOnDisk().empty());
			REQUIRE(edited.Save(problem));
			CHECK(ReadFile(edited.GetPath()) == ReadFile(entry.path()));

			const size_t body = edited.GetSource().FindBody();
			REQUIRE(EditorUiEditing::Add(edited, body, EditorUiEditing::Kind::Text));
			REQUIRE(preview.Refresh(edited));
			ui.Update(0.016f);
			CHECK(preview.FindElement(edited.GetSelected()).IsValid());

			edited.Undo();
			CHECK_FALSE(edited.IsModified());
		}

		CHECK(count >= 5);
	}
}
