#include "EditorUiCheck.h"

#include "EditorApplication.h"
#include "EditorUiWorkspace.h"

#include "System/Log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>

using EditorUiEditing::StyleTarget;

namespace
{
	constexpr unsigned int framesBetweenSteps = 6;
	constexpr size_t none = UiSource::none;

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	std::string ReadFile(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);

		return std::string(std::istreambuf_iterator<char>(file), {});
	}
}

EditorUiCheck::EditorUiCheck(EditorApplication& application, std::filesystem::path pictures, const std::filesystem::path& source)
	:
	m_application(application),
	m_pictures(std::move(pictures))
{
	wchar_t temporary[MAX_PATH + 1] = {};
	GetTempPathW(MAX_PATH, temporary);

	m_folder = std::filesystem::path(temporary) / std::format("TeleiosEditorUiCheck-{}", GetCurrentProcessId());

	if (m_pictures.empty())
		m_pictures = m_folder / "pictures";

	std::filesystem::create_directories(m_pictures);

	std::error_code error;
	const bool isFolder = std::filesystem::is_directory(source, error);
	const std::filesystem::path folder = isFolder ? source : source.parent_path();
	const std::filesystem::path copy = m_folder / "documents";

	std::filesystem::create_directories(copy);
	std::filesystem::copy(folder, copy, std::filesystem::copy_options::recursive, error);
	Expect(!error && !source.empty(), std::format("copied {}", ToText(folder)));

	std::vector<std::filesystem::path> documents;

	for (const auto& entry : std::filesystem::directory_iterator(copy, error))
		if (EditorUiWorkspace::IsUiFile(entry.path()) && (isFolder || entry.path().filename() == source.filename()))
			documents.push_back(entry.path());

	std::ranges::sort(documents);
	Expect(!documents.empty(), std::format("{} documents", documents.size()));

	for (const std::filesystem::path& path : documents)
		AddDocument(path);

	for (const std::filesystem::path& path : documents)
		if (path.filename() == "menu.rml" || path.filename() == "hud.rml" || documents.size() == 1)
			AddPictures(path);

	m_steps.emplace_back([this]() { Finish(); });
}

void EditorUiCheck::Print(const std::string& text) const
{
	Log::Write(LogLevel::Info, "check", text);
	std::printf("check: %s\n", text.c_str());
	std::fflush(stdout);
}

void EditorUiCheck::Expect(bool isRight, const std::string& what)
{
	if (!isRight)
		m_failed++;

	Print(std::format("{}: {}", isRight ? "ok" : "FAILED", what));
}

std::map<std::filesystem::path, std::string> EditorUiCheck::ReadFiles() const
{
	std::map<std::filesystem::path, std::string> result;

	for (const auto& entry : std::filesystem::recursive_directory_iterator(m_folder / "documents"))
		if (entry.is_regular_file())
			result[entry.path()] = ReadFile(entry.path());

	return result;
}

void EditorUiCheck::AddDocument(const std::filesystem::path& path)
{
	m_steps.emplace_back([this, path]() { Open(path); });
	m_steps.emplace_back([this]() { SaveUnchanged(); });
	m_steps.emplace_back([this]() { Edit(); });
	m_steps.emplace_back([this]() { Drag(); });
	m_steps.emplace_back([this]() { SaveAndLoad(); });
	m_steps.emplace_back([this]() { CompareLoaded(); });
	m_steps.emplace_back([this]() { UndoAll(); });
}

void EditorUiCheck::AddPictures(const std::filesystem::path& path)
{
	m_steps.emplace_back([this, path]() { Open(path); });

	// 1280x720 and 2560x1440
	for (const size_t resolution : { size_t(1), size_t(6) })
	{
		const std::string name = ToText(path.stem()) + (resolution == 1 ? "-720.png" : "-1440.png");

		m_steps.emplace_back([this, resolution]()
			{
				EditorUiWorkspace& workspace = *m_application.m_uiEditor;
				workspace.m_resolution = resolution;

				// one with handles if there is one
				const UiSource& source = workspace.m_document.GetSource();

				for (size_t i = 0; i < source.GetElements().size(); i++)
					if (EditorUiEditing::IsMovable(source, i) && workspace.m_preview.IsAbsolute(i))
					{
						workspace.m_document.Select(i);
						break;
					}
			});
		m_steps.emplace_back([this, name]() { Picture(name.c_str()); });
	}
}

void EditorUiCheck::Update()
{
	// what was changed is laid out and drawn
	if (++m_waitedFrames < framesBetweenSteps || m_step >= m_steps.size())
		return;

	m_waitedFrames = 0;
	m_steps[m_step++]();
}

void EditorUiCheck::Open(const std::filesystem::path& path)
{
	m_original = ReadFiles();
	m_application.m_uiEditor->Load(path);
	Print("document " + ToText(path.filename()));
}

void EditorUiCheck::SaveUnchanged()
{
	EditorUiWorkspace& workspace = *m_application.m_uiEditor;
	EditorUiDocument& document = workspace.m_document;

	Expect(workspace.m_preview.IsLoaded(), "shown");
	Expect(!document.IsModified() && document.GetChangedOnDisk().empty(), "unchanged after opening");

	const std::filesystem::path path = document.GetPath();
	const std::filesystem::path other = path.parent_path() / (path.stem().wstring() + L"-copy.rml");
	std::string problem;

	Expect(document.SaveAs(other, problem) && ReadFile(other) == m_original[path], "saved unchanged with the same bytes " + problem);

	std::error_code error;
	std::filesystem::remove(other, error);
	document.Open(path, problem);
}

void EditorUiCheck::Edit()
{
	EditorUiWorkspace& workspace = *m_application.m_uiEditor;
	EditorUiDocument& document = workspace.m_document;

	// a text, then a class of the same element
	size_t element = none;

	for (size_t i = 0; i < document.GetSource().GetElements().size() && element == none; i++)
		if (const UiSource& source = document.GetSource(); EditorUiEditing::IsMovable(source, i)
			&& EditorUiEditing::GetChildren(source, i).empty() && !source.GetElementText(i).empty() && source.GetBindings(i).empty()
			&& source.GetElements()[i].tag != "option")
			element = i;

	if (element != none)
	{
		Expect(EditorUiEditing::SetText(document, element, "Checked text"), "changed a text");
		Expect(EditorUiEditing::SetClass(document, element, "checked-class", true), "added a class");
	}
	else
	{
		for (size_t i = 0; i < document.GetSource().GetElements().size() && element == none; i++)
			if (EditorUiEditing::IsMovable(document.GetSource(), i))
				element = i;

		Expect(element != none && EditorUiEditing::SetClass(document, element, "checked-class", true), "added a class");
	}

	// a style of a rule, of the first element which one applies to
	workspace.m_preview.Refresh(document);

	bool isStyled = false;

	for (size_t i = 0; i < document.GetSource().GetElements().size() && !isStyled; i++)
		if (EditorUiEditing::IsMovable(document.GetSource(), i))
		{
			const std::vector<EditorUiPreview::RuleUse> rules = workspace.m_preview.GetRules(document, i);

			if (!rules.empty())
				isStyled = EditorUiEditing::SetStyle(document, i, rules.front().target, "color", "#123456");
		}

	Expect(isStyled, "changed a style of a rule");
}

void EditorUiCheck::Drag()
{
	EditorUiWorkspace& workspace = *m_application.m_uiEditor;
	EditorUiDocument& document = workspace.m_document;
	EditorUiPreview& preview = workspace.m_preview;

	for (size_t i = 0; i < document.GetSource().GetElements().size(); i++)
	{
		if (!EditorUiEditing::IsMovable(document.GetSource(), i) || !preview.IsAbsolute(i))
			continue;

		const UiElement element = preview.FindElement(i);
		const UiBounds before = element.GetBounds();

		if (before.width < 8.0f || before.height < 8.0f)
			continue;

		// where it is on top: another panel may cover it, and a press there is for that one
		std::optional<EditorUiLayout::Point> free;

		for (int step = 0; step < 64 && !free; step++)
		{
			const EditorUiLayout::Point point = { before.x + before.width * (static_cast<float>(step % 8) + 0.5f) / 8.0f,
				before.y + before.height * (static_cast<float>(step / 8) + 0.5f) / 8.0f };

			for (size_t node = preview.Pick(document.GetSource(), point); node != none && !free; node = document.GetSource().GetElements()[node].parent)
				if (node == i)
					free = point;
		}

		if (!free)
			continue;

		document.Select(i);

		// with made up mouse input through the code of the real one: a press on it and a release beside it
		EditorUiCanvas::Input input;
		input.point = *free;
		input.isPressed = input.isDown = true;
		workspace.m_canvas.Update(document, preview, input);

		input.isPressed = false;
		input.point.x += 40.0f;
		input.point.y -= 24.0f;
		workspace.m_canvas.Update(document, preview, input);

		input.isDown = false;
		workspace.m_canvas.Update(document, preview, input);
		preview.Refresh(document);

		const UiElement moved = preview.FindElement(document.GetSelected());
		const UiBounds after = moved.IsValid() ? moved.GetBounds() : before;

		Expect(std::abs(after.x - before.x - 40.0f) < 4.0f && std::abs(after.y - before.y + 24.0f) < 4.0f,
			std::format("dragged an element by {:.0f} and {:.0f} pixels, wanted 40 and -24", after.x - before.x, after.y - before.y));

		return;
	}

	Print("no element with position: absolute to drag");
}

std::string EditorUiCheck::Describe(const UiElement& element) const
{
	std::string result = element.GetTagName();

	if (result == "#text")
		return result;

	const UiBounds bounds = element.GetBounds();
	result += std::format(" {:.0f},{:.0f},{:.0f},{:.0f}", bounds.x, bounds.y, bounds.width, bounds.height);

	for (const char* property : { "display", "position", "color", "background-color", "width", "left", "top", "font-size" })
		result += " " + element.GetComputedStyle(property).value;

	result += " {";

	for (int i = 0; i < element.GetChildCount(); i++)
		result += Describe(element.GetChild(i)) + "\n";

	return result + "}";
}

void EditorUiCheck::SaveAndLoad()
{
	EditorUiDocument& document = m_application.m_uiEditor->m_document;
	std::string problem;

	Expect(document.Save(problem) && !document.IsModified(), "saved " + problem);

	// as a game reads them, without what stands in for the files
	for (size_t i = 1; i < document.GetFiles().size(); i++)
		m_application.ui.RemoveFileContent(ToText(document.GetFiles()[i].path));

	m_loaded = m_application.ui.ReloadDocument({}, ReadFile(document.GetPath()), ToText(document.GetPath().filename()));
	m_loaded.Show();
}

void EditorUiCheck::CompareLoaded()
{
	EditorUiPreview& preview = m_application.m_uiEditor->m_preview;
	const UiElement body = preview.FindElement(m_application.m_uiEditor->m_document.GetSource().FindBody());

	if (body.IsValid() && m_loaded.IsValid())
	{
		const std::string shown = Describe(body);
		const std::string loaded = Describe(m_loaded);

		Expect(shown == loaded, std::format("the saved files load as what is shown ({} and {} characters)", shown.size(), loaded.size()));
		m_loaded.Close();
	}
	else
		Expect(false, "the saved document loads");
}

void EditorUiCheck::UndoAll()
{
	EditorUiDocument& document = m_application.m_uiEditor->m_document;
	unsigned int steps = 0;
	std::string problem;

	for (; document.CanUndo(); steps++)
		document.Undo();

	Expect(document.Save(problem), std::format("undid {} steps and saved {}", steps, problem));

	bool isSame = true;

	for (const auto& [path, bytes] : ReadFiles())
		if (m_original[path] != bytes)
		{
			isSame = false;
			Print("differs: " + ToText(path));
		}

	Expect(isSame && ReadFiles().size() == m_original.size(), "all files have the bytes of before");
}

void EditorUiCheck::Picture(const char* name)
{
	const EditorUiWorkspace& workspace = *m_application.m_uiEditor;

	Expect(m_application.ui.GetPixelRatio() * 1080.0f - static_cast<float>(workspace.m_view.height) < 1.0f,
		std::format("{}: laid out for {}x{}, shown at {:.0f}%", name, workspace.m_view.width, workspace.m_view.height, workspace.m_view.scale * 100.0f));

	m_application.graphics.RequestScreenshot(m_pictures / name);
}

void EditorUiCheck::Finish()
{
	Print(m_failed == 0 ? "PASSED" : std::format("FAILED, {} checks", m_failed));
	Print("pictures in " + ToText(m_pictures));

	std::error_code error;

	// the files of a failed check are kept to compare them
	if (m_failed == 0)
		std::filesystem::remove_all(m_folder / "documents", error);
	else
		Print("files in " + ToText(m_folder));

	m_application.RequestExit(m_failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
}
