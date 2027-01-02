#include "EditorUiDocument.h"

#include <algorithm>
#include <format>
#include <fstream>

namespace
{
	constexpr const char* newDocument =
		"<rml>\r\n"
		"<head>\r\n"
		"\t<link type=\"text/rcss\" href=\"engine:base.rcss\"/>\r\n"
		"\t<style>\r\n"
		"\t\tbody { width: 100%; height: 100%; }\r\n"
		"\t</style>\r\n"
		"</head>\r\n"
		"<body>\r\n"
		"</body>\r\n"
		"</rml>\r\n";

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	std::filesystem::path FromText(const std::string& text)
	{
		return std::filesystem::path(std::u8string(text.begin(), text.end()));
	}

	std::optional<std::string> ReadFile(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);

		if (!file)
			return std::nullopt;

		return std::string(std::istreambuf_iterator<char>(file), {});
	}

	// into a temporary file first, so that a failed write leaves the old one
	bool WriteFile(const std::filesystem::path& path, const std::string& text, std::string& problem)
	{
		std::filesystem::path temporary = path;
		temporary += L".saving";

		std::error_code error;

		{
			std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
			file.write(text.data(), static_cast<std::streamsize>(text.size()));
			file.flush();

			if (!file)
			{
				problem = std::format("{} can't be written", ToText(path));
				file.close();
				std::filesystem::remove(temporary, error);

				return false;
			}
		}

		std::filesystem::rename(temporary, path, error);

		if (error)
		{
			problem = std::format("{} can't be replaced: {}", ToText(path), error.message());
			std::filesystem::remove(temporary, error);

			return false;
		}

		return true;
	}

	// the file of a link, nothing for those of the engine and other schemes
	std::filesystem::path Resolve(const std::string& href, const std::filesystem::path& folder)
	{
		// a colon behind more than one letter is a scheme, such as "engine:"
		if (const size_t colon = href.find(':'); href.empty() || (colon != std::string::npos && colon > 1))
			return {};

		const std::filesystem::path path = FromText(href);

		return (path.is_absolute() ? path : folder / path).lexically_normal();
	}

	bool IsSheetLink(const UiSource& source, size_t element)
	{
		if (source.GetElements()[element].tag != "link")
			return false;

		const UiSourceAttribute* type = source.FindAttribute(element, "type");
		const UiSourceAttribute* href = source.FindAttribute(element, "href");

		return href != nullptr && (type != nullptr ? type->value == "text/rcss" || type->value == "text/css" : href->value.ends_with(".rcss"));
	}
}

bool EditorUiDocument::Open(const std::filesystem::path& path, std::string& problem)
{
	std::error_code error;
	const std::filesystem::path absolute = std::filesystem::absolute(path, error).lexically_normal();
	std::optional<std::string> text = ReadFile(absolute);

	if (!text)
	{
		problem = std::format("{} can't be read", ToText(path));
		return false;
	}

	Close();
	m_folder = absolute.parent_path();
	m_files.push_back({ absolute, *text, *text, true });
	m_source.SetText(std::move(*text));
	FindSheets();
	m_revision++;

	return true;
}

void EditorUiDocument::New(const std::filesystem::path& folder)
{
	Close();
	m_folder = folder;
	m_files.push_back({ {}, newDocument, newDocument, true });
	m_source.SetText(newDocument);
	m_revision++;
}

void EditorUiDocument::Close()
{
	m_files.clear();
	m_folder.clear();
	m_source.SetText({});
	m_selection.clear();
	m_steps.clear();
	m_position = 0;
	m_isMerging = false;
	m_revision++;
}

bool EditorUiDocument::IsOpen() const
{
	return !m_files.empty();
}

const std::filesystem::path& EditorUiDocument::GetPath() const
{
	static const std::filesystem::path empty;

	return IsOpen() ? m_files[documentFile].path : empty;
}

std::filesystem::path EditorUiDocument::GetFolder() const
{
	return m_folder;
}

std::string EditorUiDocument::GetName() const
{
	return GetPath().empty() ? "Untitled.rml" : ToText(GetPath().filename());
}

const UiSource& EditorUiDocument::GetSource() const
{
	return m_source;
}

const std::vector<EditorUiDocument::File>& EditorUiDocument::GetFiles() const
{
	return m_files;
}

std::uint64_t EditorUiDocument::GetRevision() const
{
	return m_revision;
}

size_t EditorUiDocument::FindFile(const std::filesystem::path& path) const
{
	for (size_t i = 0; i < m_files.size(); i++)
		if (_wcsicmp(m_files[i].path.c_str(), path.c_str()) == 0)
			return i;

	return none;
}

void EditorUiDocument::FindSheets()
{
	for (size_t i = 1; i < m_files.size(); i++)
		m_files[i].isLinked = false;

	for (size_t i = 0; i < m_source.GetElements().size(); i++)
	{
		if (!IsSheetLink(m_source, i))
			continue;

		const std::filesystem::path path = Resolve(m_source.FindAttribute(i, "href")->value, m_folder);

		if (path.empty())
			continue;

		if (const size_t file = FindFile(path); file != none)
			m_files[file].isLinked = true;
		else if (const std::optional<std::string> text = ReadFile(path))
			m_files.push_back({ path, *text, *text, true });
	}
}

std::vector<EditorUiDocument::Sheet> EditorUiDocument::GetSheets() const
{
	std::vector<Sheet> result;
	std::vector<Sheet> inlined;
	size_t styleCount = 0;

	for (size_t i = 0; i < m_source.GetElements().size(); i++)
	{
		if (IsSheetLink(m_source, i))
		{
			const size_t file = FindFile(Resolve(m_source.FindAttribute(i, "href")->value, m_folder));

			if (file != none && file != documentFile)
				result.push_back({ file, none, ToText(m_files[file].path.filename()) });
		}
		else if (const UiSourceElement& element = m_source.GetElements()[i];
			element.tag == "style" && element.isClosed && !element.isSelfClosing)
		{
			styleCount++;
			inlined.push_back({ documentFile, i, styleCount == 1 ? "<style>" : std::format("<style> {}", styleCount) });
		}
	}

	result.insert(result.end(), inlined.begin(), inlined.end());

	return result;
}

UiStyleSource EditorUiDocument::GetStyles(const Sheet& sheet) const
{
	if (sheet.styleElement != none)
		return UiStyleSource(m_source.GetRawContent(sheet.styleElement));

	return UiStyleSource(sheet.file < m_files.size() ? m_files[sheet.file].text : std::string());
}

size_t EditorUiDocument::GetLineOffset(const Sheet& sheet) const
{
	if (sheet.styleElement == none || sheet.styleElement >= m_source.GetElements().size())
		return 0;

	const std::string& text = m_source.GetText();
	const size_t begin = m_source.GetElements()[sheet.styleElement].content.begin;

	return static_cast<size_t>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(begin), '\n'));
}

size_t EditorUiDocument::GetSelected() const
{
	return m_selection.empty() ? none : m_source.FindByPath(m_selection);
}

void EditorUiDocument::Select(size_t element)
{
	m_selection = element < m_source.GetElements().size() ? m_source.GetPath(element) : std::string();
	m_isMerging = false;
}

bool EditorUiDocument::Change(const std::function<bool(UiSource& source, std::string& selection)>& change, std::uint64_t mergeKey)
{
	if (!IsOpen())
		return false;

	UiSource source = m_source;
	std::string selection = m_selection;

	if (!change(source, selection))
		return false;

	return Commit(documentFile, source.GetText(), std::move(selection), mergeKey);
}

bool EditorUiDocument::ChangeStyles(const Sheet& sheet, const std::function<bool(UiStyleSource& styles)>& change, std::uint64_t mergeKey)
{
	UiStyleSource styles = GetStyles(sheet);

	if (!change(styles))
		return false;

	if (sheet.styleElement != none)
		return Change([&](UiSource& source, std::string&)
			{
				return source.SetRawContent(source.GetPath(sheet.styleElement), styles.GetText()).has_value();
			}, mergeKey);

	return sheet.file < m_files.size() && Commit(sheet.file, styles.GetText(), m_selection, mergeKey);
}

bool EditorUiDocument::Commit(size_t file, std::string text, std::string selection, std::uint64_t mergeKey)
{
	const bool isMerge = mergeKey != 0 && m_isMerging && m_position > 0 && m_position == m_steps.size() && m_steps.back().mergeKey == mergeKey;

	if (text == m_files[file].text)
	{
		m_selection = std::move(selection);
		return true;
	}

	if (!isMerge)
	{
		m_steps.resize(m_position);
		m_steps.push_back({ {}, m_selection, {}, mergeKey });

		if (m_steps.size() > maxSteps)
			m_steps.erase(m_steps.begin());

		m_position = m_steps.size();
	}

	Step& step = m_steps.back();
	step.after = selection;

	const auto found = std::ranges::find(step.edits, file, &std::pair<size_t, UiTextEdit>::first);
	std::string base = m_files[file].text;

	if (found != step.edits.end())
	{
		found->second.Revert(base);
		found->second = UiTextEdit::Between(base, text);
	}
	else
		step.edits.emplace_back(file, UiTextEdit::Between(base, text));

	m_isMerging = mergeKey != 0;
	m_selection = std::move(selection);
	SetText(file, text);

	return true;
}

void EditorUiDocument::SetText(size_t file, const std::string& text)
{
	m_files[file].text = text;

	if (file == documentFile)
	{
		m_source.SetText(text);
		FindSheets();
	}

	m_revision++;
}

bool EditorUiDocument::CanUndo() const
{
	return m_position > 0;
}

bool EditorUiDocument::CanRedo() const
{
	return m_position < m_steps.size();
}

void EditorUiDocument::Undo()
{
	if (!CanUndo())
		return;

	const Step& step = m_steps[--m_position];

	for (const auto& [file, edit] : step.edits)
	{
		std::string text = m_files[file].text;

		if (edit.Revert(text))
			SetText(file, text);
	}

	m_selection = step.before;
	m_isMerging = false;
}

void EditorUiDocument::Redo()
{
	if (!CanRedo())
		return;

	const Step& step = m_steps[m_position++];

	for (const auto& [file, edit] : step.edits)
	{
		std::string text = m_files[file].text;

		if (edit.Apply(text))
			SetText(file, text);
	}

	m_selection = step.after;
	m_isMerging = false;
}

void EditorUiDocument::Discard()
{
	if (!CanUndo())
		return;

	Undo();
	m_steps.resize(m_position);
}

bool EditorUiDocument::IsModified() const
{
	return !GetModifiedFiles().empty();
}

std::vector<std::filesystem::path> EditorUiDocument::GetModifiedFiles() const
{
	std::vector<std::filesystem::path> result;

	// also sheets which are no longer linked, their changes would be lost
	for (size_t i = 0; i < m_files.size(); i++)
		if (m_files[i].text != m_files[i].saved)
			result.push_back(m_files[i].path.empty() ? std::filesystem::path(GetName()) : m_files[i].path);

	return result;
}

std::vector<std::filesystem::path> EditorUiDocument::GetChangedOnDisk() const
{
	std::vector<std::filesystem::path> result;

	for (const File& file : m_files)
		if (!file.path.empty())
			if (ReadFile(file.path) != std::optional<std::string>(file.saved))
				result.push_back(file.path);

	return result;
}

bool EditorUiDocument::Save(std::string& problem)
{
	if (GetPath().empty())
	{
		problem = "The document has no file yet";
		return false;
	}

	// sheets first: a document which is saved never refers to what is not there
	for (size_t i = m_files.size(); i-- > 0;)
	{
		File& file = m_files[i];

		if (file.text == file.saved)
			continue;

		if (!WriteFile(file.path, file.text, problem))
			return false;

		file.saved = file.text;
	}

	m_isMerging = false;

	return true;
}

bool EditorUiDocument::SaveAs(const std::filesystem::path& path, std::string& problem)
{
	if (!IsOpen())
		return false;

	std::error_code error;
	const std::filesystem::path absolute = std::filesystem::absolute(path, error).lexically_normal();
	const std::filesystem::path folder = absolute.parent_path();

	if (_wcsicmp(absolute.c_str(), GetPath().c_str()) == 0)
		return Save(problem);

	// links which lead to the same files from the new place
	Change([&](UiSource& source, std::string&)
		{
			for (size_t i = 0; i < source.GetElements().size(); i++)
			{
				if (!IsSheetLink(source, i))
					continue;

				const std::filesystem::path sheet = Resolve(source.FindAttribute(i, "href")->value, m_folder);

				if (sheet.empty() || m_folder.empty())
					continue;

				const std::filesystem::path relative = sheet.lexically_relative(folder);
				const std::u8string href = (relative.empty() ? sheet : relative).generic_u8string();

				source.SetAttribute(source.GetPath(i), "href", std::string(href.begin(), href.end()));
			}

			return true;
		});

	m_folder = folder;
	m_files[documentFile].path = absolute;
	// there is nothing of it at the new place
	m_files[documentFile].saved.clear();

	return Save(problem);
}

bool EditorUiDocument::Reload(std::string& problem)
{
	const std::filesystem::path path = GetPath();

	return !path.empty() && Open(path, problem);
}
