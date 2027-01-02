// the sources of documents and style sheets which editors change, and their preview
#include "Ui/UiPreviewModel.h"
#include "Ui/UiSource.h"
#include "Ui/UiSystem.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <regex>
#include <set>
#include <string>
#include <vector>

namespace
{
	// of the repository, tests run in Build/<configuration>
	const std::filesystem::path sampleFolder = "../../Sandbox/Ui";

	std::string ReadFile(const std::filesystem::path& path)
	{
		std::ifstream stream(path, std::ios::binary);

		return std::string(std::istreambuf_iterator<char>(stream), {});
	}

	std::vector<std::filesystem::path> GetSamples(const char* extension)
	{
		std::vector<std::filesystem::path> result;

		for (const auto& entry : std::filesystem::directory_iterator(sampleFolder))
			if (entry.path().extension() == extension)
				result.push_back(entry.path());

		return result;
	}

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

	struct Fixture
	{
		UiSystem ui{ std::make_unique<SilentBackend>() };

		Fixture()
		{
			ui.SetSize(1920, 1080);
		}

		Fixture(const Fixture&) = delete;
		Fixture& operator=(const Fixture&) = delete;
		Fixture(Fixture&&) = delete;
		Fixture& operator=(Fixture&&) = delete;

		// with an image for the map of the HUD, which the sample creates in code
		UiDocument Load(const UiSource& source, const std::string& name = "memory.rml")
		{
			UiDocument document = ui.LoadDocumentFromMemory(source.GetMarkedText(), name);
			document.Show();
			ui.Update(0.016f);

			return document;
		}
	};

	Rml::Element& Native(const UiElement& element)
	{
		return *static_cast<Rml::ObserverPtr<Rml::Element>*>(element.GetNative())->get();
	}

	std::string Full(const std::filesystem::path& path)
	{
		return std::filesystem::absolute(path).lexically_normal().generic_string();
	}

	// the tree of the library below 'element' is the one of the source below 'node'
	void CompareTrees(const UiSource& source, size_t node, Rml::Element& element)
	{
		const UiSourceElement& expected = source.GetElements()[node];
		CAPTURE(source.GetPath(node));

		for (const UiSourceAttribute& attribute : expected.attributes)
		{
			// what data bindings read is theirs to change
			if (UiSource::IsBindingAttribute(attribute.name) || attribute.name == "style" || attribute.name == "class")
				continue;

			REQUIRE(element.HasAttribute(attribute.name));
			CHECK(element.GetAttribute<Rml::String>(attribute.name, "") == source.FindAttribute(node, attribute.name)->value);
		}

		// the content of a data-for is kept as text, which makes the rows
		if (source.FindAttribute(node, "data-for") != nullptr)
		{
			// with the marks, which the rows get from it
			CHECK(std::regex_replace(element.GetAttribute<Rml::String>("rmlui-inner-rml", ""), std::regex(" editor-source=\"[0-9]+\""), "")
				== source.GetRawContent(node));
			CHECK(element.GetNumChildren() == 0);
			return;
		}

		std::vector<Rml::Element*> children;

		if (Rml::ElementFormControlSelect* select = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(&element))
		{
			for (int i = 0; i < select->GetNumOptions(); i++)
				children.push_back(select->GetOption(i));
		}
		else
		{
			for (int i = 0; i < element.GetNumChildren(); i++)
				children.push_back(element.GetChild(i));
		}

		REQUIRE(children.size() == expected.children.size());

		for (size_t i = 0; i < children.size(); i++)
		{
			const UiSourceChild& child = expected.children[i];

			if (child.element == UiSource::none)
			{
				const Rml::ElementText* text = rmlui_dynamic_cast<Rml::ElementText*>(children[i]);
				REQUIRE(text != nullptr);

				// text with bindings is replaced by what they read
				if (child.text.find("{{") == std::string::npos)
					CHECK(text->GetText() == child.text);
			}
			else
			{
				REQUIRE(children[i]->GetTagName() == source.GetElements()[child.element].tag);
				CompareTrees(source, child.element, *children[i]);
			}
		}
	}

	constexpr const char* menu =
		"<rml>\r\n"
		"<head>\r\n"
		"\t<link type=\"text/rcss\" href=\"engine:base.rcss\"/>\r\n"
		"\t<style>\r\n"
		"\t\tbody { width: 100%; height: 100%; }\r\n"
		"\t\t#list { height: 60dp; overflow: hidden auto; }\r\n"
		"\t\t.row { height: 40dp; color: #ff0000; }\r\n"
		"\t</style>\r\n"
		"</head>\r\n"
		"<body>\r\n"
		"\t<!-- the menu -->\r\n"
		"\t<div id=\"window\" class=\"panel\">\r\n"
		"\t\t<h1>Title</h1>\r\n"
		"\t\t<button>Resume</button>\r\n"
		"\t\t<button>Quit</button>\r\n"
		"\t</div>\r\n"
		"</body>\r\n"
		"</rml>\r\n";

	// applied and undone, the text is the one before
	void CheckEdit(UiSource& source, const std::string& before, const std::optional<UiTextEdit>& edit)
	{
		REQUIRE(edit);
		const std::string after = source.GetText();
		REQUIRE(source.Revert(*edit));
		CHECK(source.GetText() == before);
		REQUIRE(source.Apply(*edit));
		CHECK(source.GetText() == after);
	}

	std::string Replaced(std::string text, const std::string& from, const std::string& to)
	{
		const size_t position = text.find(from);
		REQUIRE(position != std::string::npos);

		return text.replace(position, from.size(), to);
	}
}

TEST_SUITE("UiSource")
{
	TEST_CASE("files of the repository come out as they went in")
	{
		const auto documents = GetSamples(".rml");
		const auto sheets = GetSamples(".rcss");
		REQUIRE(documents.size() >= 5);
		REQUIRE(sheets.size() >= 1);

		for (const auto& path : documents)
		{
			CAPTURE(path.string());
			const std::string text = ReadFile(path);
			UiSource source(text);

			CHECK(source.IsComplete());
			CHECK(source.GetText() == text);
			CHECK(source.FindBody() != UiSource::none);

			for (size_t i = 0; i < source.GetElements().size(); i++)
				CHECK(source.FindByPath(source.GetPath(i)) == i);

			// setting what is there changes nothing
			for (size_t i = 0; i < source.GetElements().size(); i++)
				for (const UiSourceAttribute& attribute : std::vector<UiSourceAttribute>(source.GetElements()[i].attributes))
					CHECK(source.SetAttribute(source.GetPath(i), attribute.name, attribute.value)->IsEmpty());

			CHECK(source.GetText() == text);
		}

		for (const auto& path : sheets)
		{
			const std::string text = ReadFile(path);
			UiStyleSource source(text);

			CHECK(source.GetText() == text);
			CHECK(source.GetRules().size() == 5);

			for (size_t i = 0; i < source.GetRules().size(); i++)
				CHECK(source.FindByPath(source.GetPath(i)) == i);
		}
	}

	TEST_CASE("the tree of the source is the one of the library")
	{
		Fixture fixture;

		std::vector<std::string> texts;

		for (const auto& path : GetSamples(".rml"))
			texts.push_back(ReadFile(path));

		// what the parser does in its own way
		texts.push_back("<rml><head></head><body><!-- a <div> --><div id='a' disabled data-x=5>one<!-- two --> three</div>"
			"<p/><DIV Class=\"x\" >&lt;&amp;&#65;&#x42; &unknown; {{ 1 < 2 }}</DIV>< span >a<![CDATA[ b > c ]]></ span ><br></br>"
			"<select><option value='1'>A</option><option>B</option></select><div data-for=\"x : y\"><p a=\">\">{{x}}</p></div></body></rml>");
		texts.push_back("\xEF\xBB\xBF<?xml version=\"1.0\"?>\n<rml><body><div><span>a</span></div></body></rml>\n<div>not read</div>");

		for (const std::string& text : texts)
		{
			CAPTURE(text.substr(0, 300));
			const UiSource source(text);
			const size_t body = source.FindBody();
			REQUIRE(body != UiSource::none);

			const UiDocument document = fixture.ui.LoadDocumentFromMemory(source.GetMarkedText(), Full(sampleFolder / "memory.rml"));
			CompareTrees(source, body, Native(document));

			// the marks lead back
			for (size_t i = 0; i < source.GetElements().size(); i++)
				if (source.GetElements()[i].parent == body && !source.FindAttribute(i, "data-for"))
				{
					const std::vector<UiElement> found = document.FindBySourceNode(i);
					REQUIRE(found.size() == 1);
					CHECK(found[0].GetSourceNode() == i);
				}
		}
	}

	TEST_CASE("changes of elements keep the rest of the file")
	{
		UiSource source(menu);
		const std::string original = menu;
		REQUIRE(source.IsComplete());

		const std::string h1 = "#window/h1[0]";
		REQUIRE(source.FindByPath(h1) != UiSource::none);
		CHECK(source.GetElementText(source.FindByPath(h1)) == "Title");

		std::optional<UiTextEdit> edit = source.SetElementText(h1, "a < b & c }} {{ d");
		CHECK(source.GetText() == Replaced(original, ">Title<", ">a &lt; b & c &#125;&#125; &#123;&#123; d<"));
		CheckEdit(source, original, edit);
		source.Revert(*edit);

		edit = source.SetElementText(h1, "{{ x > 0 }} <ok>");
		CHECK(source.GetText() == Replaced(original, ">Title<", ">{{ x > 0 }} &lt;ok&gt;<"));
		CHECK(source.GetElementText(source.FindByPath(h1)) == "{{ x > 0 }} <ok>");
		REQUIRE(source.GetBindings(source.FindByPath(h1)).size() == 1);
		CHECK(source.GetBindings(source.FindByPath(h1))[0].expression == "x > 0");
		source.Revert(*edit);

		edit = source.SetAttribute("#window", "class", "panel \"wide\"");
		CHECK(source.GetText() == Replaced(original, "class=\"panel\"", "class=\"panel &quot;wide&quot;\""));
		CHECK(source.FindAttribute(source.FindByPath("#window"), "class")->value == "panel \"wide\"");
		CheckEdit(source, original, edit);
		source.Revert(*edit);

		edit = source.SetAttribute(h1, "data-if", "a > 0");
		CHECK(source.GetText() == Replaced(original, "<h1>", "<h1 data-if=\"a > 0\">"));
		source.Revert(*edit);

		edit = source.RemoveAttribute("#window", "id");
		CHECK(source.GetText() == Replaced(original, " id=\"window\"", ""));
		source.Revert(*edit);

		edit = source.SetStyleProperty(h1, "width", "40dp");
		CHECK(source.GetText() == Replaced(original, "<h1>", "<h1 style=\"width: 40dp\">"));
		std::optional<UiTextEdit> second = source.SetStyleProperty(h1, "color", "red");
		CHECK(source.GetText() == Replaced(original, "<h1>", "<h1 style=\"width: 40dp; color: red\">"));
		source.SetStyleProperty(h1, "width", "2dp");
		CHECK(source.GetStyleProperties(source.FindByPath(h1))[0].value == "2dp");
		source.RemoveStyleProperty(h1, "width");
		CHECK(source.GetText() == Replaced(original, "<h1>", "<h1 style=\"color: red\">"));
		source.RemoveStyleProperty(h1, "color");
		CHECK(source.GetText() == original);
		CHECK_FALSE(source.SetStyleProperty(h1, "width", "1dp; color: red"));

		edit = source.AddElement("#window", 1, "<p>new</p>");
		CHECK(source.GetText() == Replaced(original, "<button>Resume", "<p>new</p>\r\n\t\t<button>Resume"));
		CheckEdit(source, original, edit);
		source.Revert(*edit);

		edit = source.AddElement("#window", 99, "<div>\n\t<p>new</p>\n</div>");
		CHECK(source.GetText() == Replaced(original, "Quit</button>", "Quit</button>\r\n\t\t<div>\r\n\t\t\t<p>new</p>\r\n\t\t</div>"));
		source.Revert(*edit);

		edit = source.AddElement(h1, 0, "<em/>");
		CHECK(source.GetText() == Replaced(original, ">Title<", ">Title<em/><"));
		source.Revert(*edit);

		edit = source.RemoveElement("#window/button[0]");
		CHECK(source.GetText() == Replaced(original, "\t\t<button>Resume</button>\r\n", ""));
		CheckEdit(source, original, edit);
		source.Revert(*edit);

		edit = source.DuplicateElement("#window/button[0]");
		CHECK(source.GetText() == Replaced(original, "<button>Resume</button>", "<button>Resume</button>\r\n\t\t<button>Resume</button>"));
		source.Revert(*edit);

		edit = source.MoveElement("#window/button[1]", "#window", 0);
		CHECK(source.GetText() == Replaced(original, "<h1>Title</h1>\r\n\t\t<button>Resume</button>\r\n\t\t<button>Quit</button>",
			"<button>Quit</button>\r\n\t\t<h1>Title</h1>\r\n\t\t<button>Resume</button>"));
		CheckEdit(source, original, edit);
		source.Revert(*edit);

		CHECK(source.MoveElement("#window/button[1]", "#window", 2)->IsEmpty());

		edit = source.MoveElement("#window/button[1]", "rml[0]/body[0]", 0);
		CHECK(source.GetText() == Replaced(Replaced(original, "\r\n\t\t<button>Quit</button>", ""), "<div id=", "<button>Quit</button>\r\n\t<div id="));
		source.Revert(*edit);

		CHECK_FALSE(source.MoveElement("#window", "#window/h1[0]", 0));
		CHECK_FALSE(source.RemoveElement("rml[0]/body[0]"));
		CHECK_FALSE(source.AddElement("#window", 0, "<p>open"));
		CHECK_FALSE(source.AddElement("#window", 0, "<p/><p/>"));
		CHECK_FALSE(source.AddElement("#window", 0, "text"));
		CHECK(source.GetText() == original);

		// into an empty element
		UiSource empty("<rml>\n<body>\n\t<div id=\"log\"/>\n</body>\n</rml>\n");
		empty.AddElement("#log", 0, "<p/>");
		CHECK(empty.GetText() == "<rml>\n<body>\n\t<div id=\"log\">\n\t\t<p/>\n\t</div>\n</body>\n</rml>\n");

		UiSource text("<rml><body><p/></body></rml>");
		text.SetElementText("rml[0]/body[0]/p[0]", "hi");
		CHECK(text.GetText() == "<rml><body><p>hi</p></body></rml>");

		UiSource commented("<rml><body><p> <!--a--> one <!--b--> two <!--c--> </p></body></rml>");
		commented.SetElementText("rml[0]/body[0]/p[0]", "new");
		CHECK(commented.GetText() == "<rml><body><p> <!--a--> new<!--b--> <!--c--> </p></body></rml>");

		// the style element
		UiSource styled(menu);
		const size_t style = styled.FindByPath("rml[0]/head[0]/style[0]");
		UiStyleSource sheet(styled.GetRawContent(style));
		REQUIRE(sheet.GetRules().size() == 3);
		sheet.SetProperty(sheet.GetPath(2), "color", "blue");
		CheckEdit(styled, original, styled.SetRawContent("rml[0]/head[0]/style[0]", sheet.GetText()));
		CHECK(styled.GetText() == Replaced(original, "#ff0000", "blue"));
		CHECK_FALSE(styled.SetRawContent("rml[0]/head[0]/style[0]", "a < / STYLE >"));
	}

	TEST_CASE("changes of style sheets keep the rest of the file")
	{
		const std::string original =
			"/* looks */\r\n"
			"@spritesheet ui { src: a.png; button: 0px 0px 8px 8px; }\r\n"
			"\r\n"
			".a, p:nth-child(2) {\r\n"
			"\twidth: 10dp; /* wide; } */\r\n"
			"\tcolor: red\r\n"
			"}\r\n"
			"@keyframes k { from { width: 1dp; } to { width: 2dp; } }\r\n"
			"@media (max-width: 800px) {\r\n"
			"\t.a { width: 5dp; }\r\n"
			"}\r\n"
			".a{}\r\n";

		UiStyleSource source(original);
		REQUIRE(source.GetRules().size() == 3);
		CHECK(source.GetRules()[0].selectors == std::vector<std::string>{ ".a", "p:nth-child(2)" });
		CHECK(source.GetRules()[0].line == 4);
		CHECK(source.GetRules()[0].declarations.size() == 2);
		CHECK(source.GetRules()[1].media == "(max-width: 800px)");
		CHECK(source.FindRule("p:nth-child(2)", 4) == 0);
		CHECK(source.FindRule(".a", 10) == 1);

		const auto check = [&](const std::optional<UiTextEdit>& edit, const std::string& expected)
			{
				REQUIRE(edit);
				CHECK(source.GetText() == expected);
				REQUIRE(source.Revert(*edit));
				CHECK(source.GetText() == original);
			};

		const std::string first = source.GetPath(0);
		check(source.SetProperty(first, "width", "12dp"), Replaced(original, "width: 10dp;", "width: 12dp;"));
		check(source.SetProperty(first, "height", "3dp"), Replaced(original, "color: red\r\n", "color: red;\r\n\theight: 3dp;\r\n"));
		check(source.SetProperty(source.GetPath(2), "height", "3dp"), Replaced(original, ".a{}", ".a{ height: 3dp; }"));
		check(source.SetProperty(source.GetPath(1), "height", "3dp"), Replaced(original, "5dp; }", "5dp; height: 3dp; }"));
		check(source.RemoveProperty(first, "color"), Replaced(original, "\tcolor: red\r\n", ""));
		check(source.RemoveRule(source.GetPath(1)), Replaced(original, "\t.a { width: 5dp; }\r\n", ""));
		check(source.AddRule("#new"), original + "\r\n#new {\r\n}\r\n");
		check(source.AddRule("#new", "(max-width: 800px)"), Replaced(original, "5dp; }\r\n", "5dp; }\r\n\r\n\t#new {\r\n\t}\r\n"));

		CHECK_FALSE(source.SetProperty(first, "width", "1dp; height: 2dp"));
		CHECK_FALSE(source.SetProperty(first, "width", "a /* b"));
		CHECK_FALSE(source.SetProperty(first, "width", "\"}\""));
		CHECK_FALSE(source.AddRule("a { }"));
		CHECK(source.GetText() == original);
	}

	TEST_CASE("random changes and their undo give the same bytes")
	{
		std::vector<std::string> texts{ menu };

		for (const auto& path : GetSamples(".rml"))
			texts.push_back(ReadFile(path));

		std::mt19937 random(1234);
		const auto pick = [&random](size_t count) { return static_cast<size_t>(random() % count); };
		size_t done = 0;

		for (int run = 0; run < 60; run++)
		{
			const std::string& original = texts[run % texts.size()];
			UiSource source(original);
			std::vector<UiTextEdit> edits;

			for (int step = 0; step < 40; step++)
			{
				const size_t count = source.GetElements().size();
				const std::string path = source.GetPath(pick(count));
				const std::string other = source.GetPath(pick(count));
				std::optional<UiTextEdit> edit;

				switch (pick(10))
				{
				case 0: edit = source.SetAttribute(path, "class", "c" + std::to_string(pick(5)) + " \"&<>"); break;
				case 1: edit = source.RemoveAttribute(path, pick(2) ? "id" : "class"); break;
				case 2: edit = source.SetElementText(path, pick(2) ? "text {{ a }} <&" : ""); break;
				case 3: edit = source.SetStyleProperty(path, pick(2) ? "width" : "color", "12dp"); break;
				case 4: edit = source.RemoveStyleProperty(path, pick(2) ? "width" : "color"); break;
				case 5: edit = source.AddElement(path, pick(4), pick(2) ? "<p>added</p>" : "<div>\n\t<br/>\n</div>"); break;
				case 6: edit = source.RemoveElement(path); break;
				case 7: edit = source.MoveElement(path, other, pick(4)); break;
				case 8: edit = source.DuplicateElement(path); break;
				case 9: edit = source.SetEndpoint(path, pick(2) ? "menu/x" : "", pick(2) ? "click" : ""); break;
				}

				if (edit)
				{
					edits.push_back(*edit);
					CAPTURE(source.GetText());
					REQUIRE(source.IsComplete());
				}

				if (source.GetElements().size() > 200)
					break;
			}

			done += edits.size();
			const std::string changed = source.GetText();

			for (auto edit = edits.rbegin(); edit != edits.rend(); ++edit)
				REQUIRE(source.Revert(*edit));

			CHECK(source.GetText() == original);

			for (const UiTextEdit& edit : edits)
				REQUIRE(source.Apply(edit));

			CHECK(source.GetText() == changed);
		}

		CHECK(done > 1000);
	}

	TEST_CASE("damaged and cut off files")
	{
		std::vector<std::string> texts{ menu };

		for (const auto& path : GetSamples(".rml"))
			texts.push_back(ReadFile(path));

		for (const auto& path : GetSamples(".rcss"))
			texts.push_back(ReadFile(path));

		const auto use = [](const std::string& text)
			{
				UiSource source(text);
				REQUIRE(source.GetText() == text);
				source.GetMarkedText();
				source.GetEndpointWarnings();
				UiPreviewModel::Read(source);

				const size_t count = source.GetElements().size();

				if (count > 0)
				{
					const std::string path = source.GetPath(count - 1);
					source.SetAttribute(path, "a", "b");
					source.SetElementText(path, "t");
					source.AddElement(path, 0, "<p/>");
					source.DuplicateElement(path);
					source.MoveElement(path, source.GetPath(0), 0);
					source.RemoveElement(path);
				}

				UiStyleSource sheet(text);

				if (!sheet.GetRules().empty())
				{
					const std::string path = sheet.GetPath(sheet.GetRules().size() - 1);
					sheet.SetProperty(path, "width", "1dp");
					sheet.RemoveProperty(path, "width");
					sheet.AddRule("p");
					sheet.RemoveRule(path);
				}
			};

		std::mt19937 random(99);
		const std::string pieces[] = { "<", ">", "/", "\"", "'", "{{", "}}", "<!--", "-->", "<![CDATA[", "<style>", "</style>", "&", "=",
			"{", "}", "/*", "@media", " " };

		for (const std::string& text : texts)
		{
			for (size_t length = 0; length <= text.size(); length += 7)
				use(text.substr(0, length));

			for (int i = 0; i < 150; i++)
			{
				std::string damaged = text;

				for (int change = 0; change < 4; change++)
				{
					const size_t position = random() % (damaged.size() + 1);

					if (random() % 2)
						damaged.insert(position, pieces[random() % std::size(pieces)]);
					else
						damaged.erase(position, random() % 20);
				}

				use(damaged);
			}
		}

		std::string deep;

		for (int i = 0; i < 5000; i++)
			deep += "<div>";

		CHECK_FALSE(UiSource(deep).IsComplete());
		UiPreviewModel::Read(UiSource(deep));
	}

	TEST_CASE("damaged files load in the library or are refused")
	{
		Fixture fixture;
		UiPreviewModel preview;
		UiDocument document;
		std::mt19937 random(7);
		const std::string pieces[] = { "<", ">", "/", "\"", "{{", "}}", "<!--", "<![CDATA[", "<style>", "&", "=", "{", "}" };
		const std::string name = Full(sampleFolder / "memory.rml");
		size_t loaded = 0;

		const auto load = [&](const std::string& text)
			{
				const UiSource source(text);
				preview.Update(fixture.ui, source);

				try
				{
					document = fixture.ui.ReloadDocument(document, source.GetMarkedText(), name);
					loaded++;
				}
				// the previous one stays
				catch (const std::exception&)
				{
				}

				fixture.ui.Update(0.016f);
			};

		for (const auto& path : GetSamples(".rml"))
		{
			const std::string text = ReadFile(path);

			for (size_t length = 0; length <= text.size(); length += 97)
				load(text.substr(0, length));

			for (int i = 0; i < 20; i++)
			{
				std::string damaged = text;

				for (int change = 0; change < 3; change++)
				{
					const size_t position = random() % (damaged.size() + 1);

					if (random() % 2)
						damaged.insert(position, pieces[random() % std::size(pieces)]);
					else
						damaged.erase(position, random() % 20);
				}

				load(damaged);
			}
		}

		CHECK(loaded > 100);
		fixture.ui.TakeMessages();
	}

	TEST_CASE("the element at a point, its place in the source and its style")
	{
		Fixture fixture;
		const UiSource source(
			"<rml><head><link type=\"text/rcss\" href=\"engine:base.rcss\"/>\n"
			"<style>\n"
			"body { width: 100%; height: 100%; pointer-events: none; color: #00ff00; }\n"
			"#a { position: absolute; left: 100px; top: 100px; width: 200px; height: 100px; }\n"
			".row, .other { display: block; height: 30px; }\n"
			"#b { position: absolute; left: 150px; top: 120px; width: 50px; height: 50px; z-index: 2; }\n"
			"</style></head><body data-model=\"m\">\n"
			"<div id=\"b\"></div>\n"
			"<div id=\"a\" style=\"width: 210px\"><div class=\"row\" data-for=\"item : items\"><span>{{ item.name }}</span></div></div>\n"
			"</body></rml>\n");

		UiPreviewModel preview;
		preview.Update(fixture.ui, source);

		const UiDocument document = fixture.Load(source);
		const size_t a = source.FindByPath("#a");
		const size_t b = source.FindByPath("#b");
		const size_t row = source.GetElements()[a].children[0].element;
		const size_t span = source.GetElements()[row].children[0].element;

		// on top by its z-index, though it comes first
		CHECK(document.GetElementAt(160.0f, 130.0f).GetSourceNode() == b);
		CHECK(document.GetElementAt(300.0f, 195.0f).GetSourceNode() == a);
		CHECK_FALSE(document.GetElementAt(900.0f, 900.0f));

		// rows lead to their template
		CHECK(document.FindBySourceNode(row).size() == UiPreviewModel::sampleRows);
		CHECK(document.FindBySourceNode(span).size() == UiPreviewModel::sampleRows);
		CHECK(document.GetElementAt(105.0f, 105.0f).GetSourceNode() == span);
		CHECK(document.FindBySourceNode(span)[0].GetContent() == "name 1");

		const UiElement element = document.Find("a");
		UiStyleValue value = element.GetComputedStyle("width");
		CHECK(value.origin == UiStyleOrigin::Inline);
		CHECK(value.value == "210px");

		value = element.GetComputedStyle("height");
		CHECK(value.origin == UiStyleOrigin::Rule);
		CHECK(value.selector == "#a");
		CHECK(value.line == 4);

		// the rule is found in the source
		const UiStyleSource sheet(source.GetRawContent(source.FindByPath("rml[0]/head[0]/style[0]")));
		const size_t styleLine = 2;
		CHECK(sheet.GetRules()[sheet.FindRule(value.selector, value.line - styleLine + 1)].selector == "#a");

		value = element.GetComputedStyle("color");
		CHECK(value.origin == UiStyleOrigin::Inherited);
		CHECK(value.selector == "body");

		CHECK(element.GetComputedStyle("opacity").origin == UiStyleOrigin::Default);
		CHECK(element.GetComputedStyle("no-such-property").value.empty());
	}

	TEST_CASE("sample data for documents without their game")
	{
		const UiSource hud(ReadFile(sampleFolder / "hud.rml"));
		const std::vector<UiPreviewModelInfo> models = UiPreviewModel::Read(hud);
		REQUIRE(models.size() == 1);
		CHECK(models[0].name == "hud");
		REQUIRE(models[0].lists.size() == 1);
		CHECK(models[0].lists[0].name == "messages");
		CHECK(models[0].lists[0].columns == std::vector<std::string>{ "text" });

		std::set<std::string> names;

		for (const UiPreviewValue& value : models[0].values)
			names.insert(value.name);

		CHECK(names == std::set<std::string>{ "name", "health", "time", "ammo", "crosshair", "color" });

		const std::vector<UiPreviewModelInfo> menuModels = UiPreviewModel::Read(UiSource(ReadFile(sampleFolder / "menu.rml")));
		REQUIRE(menuModels.size() == 1);
		CHECK(menuModels[0].commands.size() == 6);

		for (const UiPreviewValue& value : menuModels[0].values)
		{
			if (value.name == "scale")
				CHECK(std::get<double>(value.value) == doctest::Approx(0.9));
			if (value.name == "crosshair")
				CHECK(std::get<bool>(value.value));
			if (value.name == "color")
				CHECK(std::get<std::string>(value.value) == "#ffffff");
		}

		Fixture fixture;
		UiPreviewModel preview;
		std::vector<std::string> called;
		preview.SetCommandHandler([&called](const std::string& model, const std::string& command, std::span<const UiValue>)
			{
				called.push_back(model + "." + command);
			});

		fixture.ui.TakeMessages();

		for (const auto& path : GetSamples(".rml"))
		{
			CAPTURE(path.string());
			const UiSource source(ReadFile(path));
			preview.Update(fixture.ui, source);
			UiDocument document = fixture.Load(source, Full(path));

			for (const UiMessage& message : fixture.ui.TakeMessages())
				if (message.severity != UiMessageSeverity::Info)
					// images are the business of the backend of the tests, and of the sample which makes its map
					CHECK_MESSAGE((message.text.find("brickwall") != std::string::npos || message.text.find("image:map") != std::string::npos),
						message.text);

			if (path.filename() == "menu.rml")
			{
				document.Query("button").Click();
				CHECK(called == std::vector<std::string>{ "menu.resume" });
			}

			document.Close();
		}

		CHECK(preview.SetValue("hud", "name", std::string("Ann")));
		CHECK(preview.SetListSize("hud", "messages", 5));
		CHECK(preview.SetCell("hud", "messages", 4, "text", std::string("last")));
		CHECK_FALSE(preview.SetValue("hud", "nothing", true));

		// later changes only add
		UiSource changed(ReadFile(sampleFolder / "hud.rml"));
		changed.SetElementText("#ammo/div[1]", "{{ name }}");
		changed.AddElement("#log", 99, "<p data-for=\"message : messages\">{{ message.color }} {{ armour }}</p>");
		preview.Update(fixture.ui, changed);

		const UiDocument document = fixture.Load(changed, Full(sampleFolder / "hud.rml"));
		CHECK(document.Find("ammo").GetChild(1).GetContent() == "Ann");

		for (const UiPreviewModelInfo& model : preview.GetModels())
			if (model.name == "hud")
			{
				CHECK(model.lists[0].columns == std::vector<std::string>{ "text", "color" });
				CHECK(model.lists[0].rows.size() == 5);
				CHECK(std::get<std::string>(model.lists[0].rows[4][0]) == "last");
			}
	}

	TEST_CASE("reloading keeps what is scrolled, focused and shown")
	{
		Fixture fixture;
		UiSource source(Replaced(menu, "<h1>Title</h1>", "<div id=\"list\"><div class=\"row\">1</div><div class=\"row\">2</div>"
			"<div class=\"row\">3</div><div class=\"row\">4</div></div>"));

		UiDocument document = fixture.ui.ReloadDocument({}, source.GetMarkedText());
		document.Show(true);
		fixture.ui.Update(0.016f);

		document.Find("list").SetScrollTop(50.0f);
		document.Query("button").Focus();
		const float scroll = document.Find("list").GetScrollTop();
		CHECK(scroll > 0.0f);

		source.AddElement("#window", 0, "<h2>above</h2>");
		UiDocument reloaded = fixture.ui.ReloadDocument(document, source.GetMarkedText());

		CHECK_FALSE(document.IsValid());
		CHECK(reloaded.IsShown());
		CHECK(reloaded.IsModal());
		CHECK(reloaded.Find("list").GetScrollTop() == scroll);
		CHECK(reloaded.Query("h2").IsValid());
		CHECK(Native(reloaded).GetContext()->GetFocusElement() == &Native(reloaded.Query("button")));

		reloaded.Hide();
		reloaded = fixture.ui.ReloadDocument(reloaded, source.GetMarkedText());
		CHECK_FALSE(reloaded.IsShown());

		// a style sheet which is not saved
		const std::string path = Full(sampleFolder / "ui.rcss");
		const UiSource linked("<rml><head><link type=\"text/rcss\" href=\"ui.rcss\"/></head><body><p class=\"hint\">a</p></body></rml>");
		const std::string name = Full(sampleFolder / "memory.rml");

		UiDocument styled = fixture.ui.ReloadDocument({}, linked.GetMarkedText(), name);
		CHECK(styled.Query("p").GetComputedStyle("font-size").value == "16dp");

		UiStyleSource sheet(ReadFile(path));
		sheet.SetProperty("0||.hint", "font-size", "33dp");
		fixture.ui.SetFileContent(path, sheet.GetText());
		styled = fixture.ui.ReloadDocument(styled, linked.GetMarkedText(), name);
		CHECK(styled.Query("p").GetComputedStyle("font-size").value == "33dp");

		fixture.ui.RemoveFileContent(path);
		styled = fixture.ui.ReloadDocument(styled, linked.GetMarkedText(), name);
		CHECK(styled.Query("p").GetComputedStyle("font-size").value == "16dp");
	}

	TEST_CASE("time of a reload of the documents of the sample")
	{
		Fixture fixture;
		UiPreviewModel preview;

		for (const auto& path : GetSamples(".rml"))
		{
			const std::string text = ReadFile(path);
			const std::string name = Full(path);
			preview.Update(fixture.ui, UiSource(text));
			UiDocument document = fixture.ui.ReloadDocument({}, UiSource(text).GetMarkedText(), name);
			document.Show();
			fixture.ui.Update(0.016f);

			constexpr int count = 30;
			const auto start = std::chrono::steady_clock::now();

			for (int i = 0; i < count; i++)
			{
				const UiSource source(text);
				preview.Update(fixture.ui, source);
				document = fixture.ui.ReloadDocument(document, source.GetMarkedText(), name);
				fixture.ui.Update(0.016f);
			}

			const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / count;
			MESSAGE(std::format("{}: {:.2f} ms", path.filename().string(), milliseconds));
			CHECK(document.IsValid());
			document.Close();
		}
	}

	TEST_CASE("endpoints of a source")
	{
		UiSource source(
			"<rml><body><form endpoint=\"f\"><input type=\"text\" endpoint=\"t\"/><input type=\"submit\" endpoint=\"s\"/></form>"
			"<button id=\"drop\" endpoint=\"menu/drop\" data-count=\"1\" data-if=\"x\">Drop</button><select endpoint=\"c\"/>"
			"<p endpoint=\"p\" endpoint-event=\"change\"/></body></rml>");

		const std::vector<UiSourceEndpoint> endpoints = source.GetEndpoints();
		REQUIRE(endpoints.size() == 6);
		CHECK(endpoints[3].values == std::vector<std::pair<std::string, std::string>>{ { "count", "1" } });
		CHECK(source.GetEndpointWarnings().empty());

		// as the system sees them
		Fixture fixture;
		const UiDocument document = fixture.ui.LoadDocumentFromMemory(source.GetMarkedText());
		const std::vector<UiEndpoint> loaded = document.GetEndpoints();
		REQUIRE(loaded.size() == endpoints.size());

		for (size_t i = 0; i < loaded.size(); i++)
		{
			CHECK(loaded[i].name == endpoints[i].name);
			CHECK(loaded[i].kind == endpoints[i].kind);
		}

		const std::string before = source.GetText();
		std::optional<UiTextEdit> edit = source.SetEndpoint("#drop", "f", "click");
		CheckEdit(source, before, edit);
		CHECK(source.FindAttribute(source.FindByPath("#drop"), "endpoint-event")->value == "click");
		CHECK(source.GetEndpointWarnings().size() == 1);

		CHECK(source.SetEndpointValue("#drop", "item", "sword"));
		CHECK(source.GetEndpoints()[3].values.size() == 2);
		CHECK_FALSE(source.SetEndpointValue("#drop", "if", "x"));
		CHECK_FALSE(source.SetEndpoint("#drop", "a", "nothing"));

		source.SetEndpoint("#drop", "");
		CHECK(source.GetEndpoints().size() == 5);
		CHECK(source.FindAttribute(source.FindByPath("#drop"), "endpoint-event") == nullptr);
	}
}
