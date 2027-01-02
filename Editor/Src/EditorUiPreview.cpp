#include "EditorUiPreview.h"

#include "Error/ErrorHandler.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>

using EditorUiEditing::StyleTarget;
using EditorUiLayout::Handle;
using EditorUiLayout::Point;

namespace
{
	constexpr size_t none = UiSource::none;

	constexpr const char* backdrop = "<rml><head><style>body { position: absolute; left: 0; top: 0; width: 100%; height: 100%; "
		"display: block; background-color: #23262e; }</style></head><body></body></rml>";

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.generic_u8string();

		return std::string(text.begin(), text.end());
	}

	std::string ToLower(std::string_view text)
	{
		std::string result(text);

		for (char& c : result)
			if (c >= 'A' && c <= 'Z')
				c = static_cast<char>(c - 'A' + 'a');

		return result;
	}

	std::string GetFileName(const std::string& path)
	{
		const size_t slash = path.find_last_of("/\\");

		return ToLower(slash == std::string::npos ? path : path.substr(slash + 1));
	}

	// without the states which the mouse and the keys give, so that all elements which a rule can apply to are found
	std::string WithoutStates(std::string_view selector)
	{
		constexpr std::string_view states[] = { ":hover", ":active", ":focus-visible", ":focus", ":checked", ":disabled", ":drag", ":selected" };

		std::string result(selector);

		for (const std::string_view state : states)
			for (size_t at = result.find(state); at != std::string::npos; at = result.find(state, at))
			{
				result.erase(at, state.size());

				// ".a > :hover" stays a selector
				if (at == 0 || result[at - 1] == ' ' || result[at - 1] == '>' || result[at - 1] == '+' || result[at - 1] == '~')
					result.insert(at, "*");
			}

		return result;
	}

	std::string Escape(std::string_view text)
	{
		std::string result;

		for (const char c : text)
		{
			if (c == '\\')
				result += "\\\\";
			else if (c == '\t')
				result += "\\t";
			else if (c == '\n')
				result += "\\n";
			else if (c != '\r')
				result += c;
		}

		return result;
	}

	std::string Unescape(std::string_view text)
	{
		std::string result;

		for (size_t i = 0; i < text.size(); i++)
		{
			if (text[i] != '\\' || i + 1 >= text.size())
				result += text[i];
			else
			{
				const char next = text[++i];
				result += next == 't' ? '\t' : next == 'n' ? '\n' : next;
			}
		}

		return result;
	}

	std::string WriteValue(const UiValue& value)
	{
		if (const bool* flag = std::get_if<bool>(&value))
			return std::string("b\t") + (*flag ? "1" : "0");

		if (const std::int64_t* integer = std::get_if<std::int64_t>(&value))
			return std::format("i\t{}", *integer);

		if (const double* number = std::get_if<double>(&value))
			return std::format("d\t{}", *number);

		return "s\t" + Escape(std::get<std::string>(value));
	}

	std::optional<UiValue> ReadValue(std::string_view type, std::string_view text)
	{
		if (type == "b")
			return UiValue(text == "1");

		if (type == "i")
		{
			std::int64_t result = 0;

			return std::from_chars(text.data(), text.data() + text.size(), result).ec == std::errc() ? std::optional(UiValue(result)) : std::nullopt;
		}

		if (type == "d")
		{
			double result = 0.0;

			return std::from_chars(text.data(), text.data() + text.size(), result).ec == std::errc() ? std::optional(UiValue(result)) : std::nullopt;
		}

		return type == "s" ? std::optional(UiValue(Unescape(text))) : std::nullopt;
	}

	std::vector<std::string_view> Split(std::string_view line)
	{
		std::vector<std::string_view> result;

		for (size_t begin = 0;;)
		{
			const size_t tab = line.find('\t', begin);
			result.push_back(line.substr(begin, tab == std::string_view::npos ? tab : tab - begin));

			if (tab == std::string_view::npos)
				return result;

			begin = tab + 1;
		}
	}

	float GetPixels(const UiElement& element, const char* property, const EditorUiValues::Scales& scales, float fallback)
	{
		const std::optional<EditorUiValues::Length> length = EditorUiValues::ParseLength(element.GetComputedStyle(property).value);

		return length ? EditorUiValues::ToPixels(*length, scales) : fallback;
	}
}

EditorUiPreview::EditorUiPreview(UiSystem& ui, std::filesystem::path settingsFolder)
	:
	m_ui(ui),
	m_settingsFolder(std::move(settingsFolder))
{
	m_models.SetCommandHandler([this](const std::string& model, const std::string& command, std::span<const UiValue>)
		{
			m_commands.push_back(model + "." + command);

			if (m_commands.size() > 16)
				m_commands.erase(m_commands.begin());
		});
}

bool EditorUiPreview::Refresh(const EditorUiDocument& document)
{
	if (!document.IsOpen())
		return false;

	const std::filesystem::path path = document.GetPath().empty() ? document.GetFolder() / document.GetName() : document.GetPath();
	const bool isOther = path != m_path;

	if (!isOther && document.GetRevision() == m_revision)
		return m_document.IsValid();

	if (isOther)
		Close();

	m_path = path;
	m_revision = document.GetRevision();

	try
	{
		// added again for each other document, the latest is searched first
		if (isOther && !document.GetFolder().empty())
			m_ui.AddFolder(ToText(document.GetFolder()));

		// what is not saved yet
		for (size_t i = 1; i < document.GetFiles().size(); i++)
		{
			const EditorUiDocument::File& file = document.GetFiles()[i];
			m_ui.SetFileContent(ToText(file.path), file.text);

			if (std::ranges::find(m_files, ToText(file.path)) == m_files.end())
				m_files.push_back(ToText(file.path));
		}

		m_models.Update(m_ui, document.GetSource());

		if (isOther)
			LoadSamples(document);

		m_modelNames.clear();

		for (const UiPreviewModelInfo& model : UiPreviewModel::Read(document.GetSource()))
			m_modelNames.push_back(model.name);

		if (m_showsBackdrop && !m_backdrop.IsValid())
		{
			m_backdrop = m_ui.LoadDocumentFromMemory(backdrop, "editor-backdrop.rml");
			m_backdrop.Show();
		}

		// by its name, as a game loads it from a folder: paths in it which are relative to the assets stay so
		m_document = m_ui.ReloadDocument(m_document, document.GetSource().GetMarkedText(), ToText(path.filename()));

		if (m_isShown)
			m_document.Show();

		return true;
	}
	catch (const ErrorHandler::Exception& exception)
	{
		m_messages.emplace_back(exception.what());
		return false;
	}
}

void EditorUiPreview::Close()
{
	if (m_document.IsValid())
		m_document.Close();

	if (m_backdrop.IsValid())
		m_backdrop.Close();

	m_document = {};
	m_backdrop = {};

	for (const std::string& file : m_files)
		m_ui.RemoveFileContent(file);

	m_files.clear();
	m_path.clear();
	m_revision = 0;
	m_modelNames.clear();
	m_commands.clear();
	m_told.clear();
	m_rules.clear();
	m_rulesRevision = 0;
}

void EditorUiPreview::SetShown(bool isShown)
{
	if (m_isShown == isShown)
		return;

	m_isShown = isShown;

	for (UiDocument* document : { &m_backdrop, &m_document })
		if (document->IsValid())
			isShown ? document->Show() : document->Hide();
}

bool EditorUiPreview::IsLoaded() const
{
	return m_document.IsValid();
}

void EditorUiPreview::SetBackdrop(bool isShown)
{
	if (m_showsBackdrop == isShown)
		return;

	m_showsBackdrop = isShown;

	if (!isShown)
	{
		if (m_backdrop.IsValid())
			m_backdrop.Close();

		m_backdrop = {};
	}
	else if (m_document.IsValid())
	{
		m_backdrop = m_ui.LoadDocumentFromMemory(backdrop, "editor-backdrop.rml");

		if (m_isShown)
		{
			m_backdrop.Show();
			m_document.PullToFront();
		}
	}
}

std::vector<UiElement> EditorUiPreview::FindElements(size_t node) const
{
	if (!m_document.IsValid() || node == none)
		return {};

	return m_document.FindBySourceNode(node);
}

UiElement EditorUiPreview::FindElement(size_t node) const
{
	const std::vector<UiElement> found = FindElements(node);

	return found.empty() ? UiElement() : found.front();
}

size_t EditorUiPreview::Pick(const UiSource& source, Point point) const
{
	if (!m_document.IsValid())
		return none;

	const UiElement element = m_document.GetElementAt(point.x, point.y);

	if (!element.IsValid())
		return source.FindBody();

	const size_t node = element.GetSourceNode();

	return node < source.GetElements().size() ? node : source.FindBody();
}

bool EditorUiPreview::IsAbsolute(size_t node) const
{
	const UiElement element = FindElement(node);

	if (!element.IsValid() || element == m_document)
		return false;

	const std::string position = element.GetComputedStyle("position").value;

	return position == "absolute" || position == "fixed";
}

UiElement EditorUiPreview::GetContainingBlock(const UiElement& element) const
{
	for (UiElement parent = element.GetParent(); parent.IsValid(); parent = parent.GetParent())
	{
		if (parent == m_document)
			break;

		if (const std::string position = parent.GetComputedStyle("position").value; position != "static")
			return parent;
	}

	return m_document;
}

EditorUiValues::Scales EditorUiPreview::GetScales(size_t node) const
{
	EditorUiValues::Scales scales;
	scales.pixelRatio = m_ui.GetPixelRatio();

	const UiElement element = FindElement(node);

	if (!element.IsValid())
		return scales;

	const UiBounds view = m_document.GetBounds();
	scales.viewWidth = view.width;
	scales.viewHeight = view.height;
	scales.basis = view.width;
	scales.fontSize = GetPixels(element, "font-size", scales, 16.0f);

	return scales;
}

std::optional<EditorUiLayout::DragStart> EditorUiPreview::ReadDragStart(size_t node) const
{
	const UiElement element = FindElement(node);

	if (!element.IsValid() || element == m_document)
		return std::nullopt;

	const UiElement containing = GetContainingBlock(element);
	const UiBox box = element.GetBox();
	const UiBox outer = containing.GetBox();

	// the padding box of the containing block
	const float x = outer.border.x + outer.borderWidth[3];
	const float y = outer.border.y + outer.borderWidth[0];
	const float width = outer.border.width - outer.borderWidth[1] - outer.borderWidth[3];
	const float height = outer.border.height - outer.borderWidth[0] - outer.borderWidth[2];

	EditorUiLayout::DragStart start;
	start.horizontal = GetScales(node);
	start.vertical = start.horizontal;
	start.horizontal.basis = width;
	start.vertical.basis = height;

	const auto read = [&element](const char* property)
		{
			return EditorUiValues::ParseLength(element.GetComputedStyle(property).value);
		};

	start.left = read("left");
	start.top = read("top");
	start.right = read("right");
	start.bottom = read("bottom");
	start.width = read("width");
	start.height = read("height");
	start.offsetX = box.border.x - box.margin[3] - x;
	start.offsetY = box.border.y - box.margin[0] - y;

	const bool isBorderBox = element.GetComputedStyle("box-sizing").value == "border-box";

	start.contentWidth = isBorderBox ? box.border.width
		: box.border.width - box.borderWidth[1] - box.borderWidth[3] - box.padding[1] - box.padding[3];
	start.contentHeight = isBorderBox ? box.border.height
		: box.border.height - box.borderWidth[0] - box.borderWidth[2] - box.padding[0] - box.padding[2];

	return start;
}

const std::vector<EditorUiPreview::RuleUse>& EditorUiPreview::GetRules(const EditorUiDocument& document, size_t node)
{
	if (m_rulesRevision == document.GetRevision() && m_rulesNode == node)
		return m_rules;

	m_rules.clear();
	m_rulesRevision = document.GetRevision();
	m_rulesNode = node;

	if (!m_document.IsValid())
		return m_rules;

	// the body is the document itself, which only a search from above finds
	const UiElement root = m_document.GetParent();
	const std::vector<EditorUiDocument::Sheet> sheets = document.GetSheets();

	for (size_t s = 0; s < sheets.size(); s++)
	{
		const UiStyleSource styles = document.GetStyles(sheets[s]);
		const size_t offset = document.GetLineOffset(sheets[s]);

		for (size_t r = 0; r < styles.GetRules().size(); r++)
		{
			const UiStyleRule& rule = styles.GetRules()[r];
			std::set<size_t> nodes;

			for (const std::string& selector : rule.selectors)
				for (const UiElement& found : root.QueryAll(WithoutStates(selector)))
					// not those of other documents, which have no marks
					if (const size_t mark = found.GetSourceNode(); mark != UiElement::noSourceNode)
						nodes.insert(mark);

			if (!nodes.contains(node))
				continue;

			RuleUse use;
			use.target = { true, s, styles.GetPath(r) };
			use.selector = rule.media.empty() ? rule.selector : std::format("@media {}: {}", rule.media, rule.selector);
			use.line = rule.line + offset;
			use.label = std::format("{}:{}", sheets[s].label, use.line);
			use.count = nodes.size();
			use.matches = true;
			m_rules.push_back(std::move(use));
		}
	}

	return m_rules;
}

std::optional<StyleTarget> EditorUiPreview::FindRule(const EditorUiDocument& document, const UiStyleValue& value) const
{
	if (value.selector.empty() || value.sheet.empty())
		return std::nullopt;

	const std::string file = GetFileName(value.sheet);
	const std::vector<EditorUiDocument::Sheet> sheets = document.GetSheets();

	std::optional<StyleTarget> result;
	size_t distance = none;

	for (size_t s = 0; s < sheets.size(); s++)
	{
		const std::filesystem::path& path = sheets[s].styleElement != none ? m_path : document.GetFiles()[sheets[s].file].path;

		if (ToLower(ToText(path.filename())) != file)
			continue;

		const UiStyleSource styles = document.GetStyles(sheets[s]);
		const size_t offset = document.GetLineOffset(sheets[s]);

		for (size_t r = 0; r < styles.GetRules().size(); r++)
			for (const std::string& selector : styles.GetRules()[r].selectors)
			{
				const size_t line = styles.GetRules()[r].line + offset;
				const size_t difference = line > value.line ? line - value.line : value.line - line;

				if (selector == value.selector && difference < distance)
				{
					result = StyleTarget{ true, s, styles.GetPath(r) };
					distance = difference;
				}
			}
	}

	return result;
}

std::vector<UiPreviewModelInfo> EditorUiPreview::GetModels() const
{
	std::vector<UiPreviewModelInfo> result = m_models.GetModels();

	// those of documents which were open before stay in the UiSystem
	std::erase_if(result, [this](const UiPreviewModelInfo& model) { return std::ranges::find(m_modelNames, model.name) == m_modelNames.end(); });

	return result;
}

void EditorUiPreview::SetValue(const std::string& model, const std::string& name, const UiValue& value)
{
	if (m_models.SetValue(model, name, value))
		SaveSamples();
}

void EditorUiPreview::SetListSize(const std::string& model, const std::string& list, size_t rows)
{
	if (m_models.SetListSize(model, list, (std::min)(rows, static_cast<size_t>(1000))))
		SaveSamples();
}

void EditorUiPreview::SetCell(const std::string& model, const std::string& list, size_t row, const std::string& column, const UiValue& value)
{
	if (m_models.SetCell(model, list, row, column, value))
		SaveSamples();
}

const std::vector<std::string>& EditorUiPreview::GetCommands() const
{
	return m_commands;
}

std::filesystem::path EditorUiPreview::GetSampleFile() const
{
	// FNV-1a of the path, the same in every build
	std::uint64_t hash = 14695981039346656037ull;

	for (const char c : ToLower(ToText(m_path)))
		hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;

	return m_settingsFolder / "ui-samples" / std::format("{}-{:016x}.txt", ToText(m_path.stem()), hash);
}

void EditorUiPreview::LoadSamples(const EditorUiDocument& document)
{
	// first back to what is guessed, another document may have set a model of the same name
	for (const UiPreviewModelInfo& model : UiPreviewModel::Read(document.GetSource()))
	{
		for (const UiPreviewValue& value : model.values)
			m_models.SetValue(model.name, value.name, value.value);

		for (const UiPreviewList& list : model.lists)
		{
			m_models.SetListSize(model.name, list.name, list.rows.size());

			for (size_t row = 0; row < list.rows.size(); row++)
				for (size_t column = 0; column < list.columns.size(); column++)
					m_models.SetCell(model.name, list.name, row, list.columns[column], list.rows[row][column]);
		}
	}

	std::ifstream file(GetSampleFile(), std::ios::binary);
	std::string line;

	while (std::getline(file, line))
	{
		const std::vector<std::string_view> parts = Split(line);

		if (parts.size() == 5 && parts[0] == "value")
		{
			if (const std::optional<UiValue> value = ReadValue(parts[3], parts[4]))
				m_models.SetValue(parts[1], parts[2], *value);
		}
		else if (parts.size() == 4 && parts[0] == "list")
		{
			size_t rows = 0;

			if (std::from_chars(parts[3].data(), parts[3].data() + parts[3].size(), rows).ec == std::errc() && rows <= 1000)
				m_models.SetListSize(parts[1], parts[2], rows);
		}
		else if (parts.size() == 7 && parts[0] == "cell")
		{
			size_t row = 0;
			const std::optional<UiValue> value = ReadValue(parts[5], parts[6]);

			if (value && std::from_chars(parts[3].data(), parts[3].data() + parts[3].size(), row).ec == std::errc())
				m_models.SetCell(parts[1], parts[2], row, parts[4], *value);
		}
	}
}

void EditorUiPreview::SaveSamples() const
{
	if (m_path.empty() || m_settingsFolder.empty())
		return;

	const std::filesystem::path path = GetSampleFile();
	std::error_code error;
	std::filesystem::create_directories(path.parent_path(), error);

	std::ofstream file(path, std::ios::binary | std::ios::trunc);

	for (const UiPreviewModelInfo& model : GetModels())
	{
		for (const UiPreviewValue& value : model.values)
			file << "value\t" << model.name << '\t' << value.name << '\t' << WriteValue(value.value) << '\n';

		for (const UiPreviewList& list : model.lists)
		{
			file << "list\t" << model.name << '\t' << list.name << '\t' << list.rows.size() << '\n';

			for (size_t row = 0; row < list.rows.size(); row++)
				for (size_t column = 0; column < list.columns.size(); column++)
					file << "cell\t" << model.name << '\t' << list.name << '\t' << row << '\t' << list.columns[column] << '\t'
						<< WriteValue(list.rows[row][column]) << '\n';
		}
	}
}

std::vector<std::string> EditorUiPreview::TakeMessages()
{
	for (const UiMessage& message : m_ui.TakeMessages())
		if (message.severity != UiMessageSeverity::Info)
			m_messages.push_back(message.text);

	std::vector<std::string> result;

	// the same document says the same after each change
	for (std::string& message : std::exchange(m_messages, {}))
		if (m_told.insert(message).second)
			result.push_back(std::move(message));

	return result;
}

void EditorUiCanvas::Reset()
{
	m_state = State::Idle;
	m_place.reset();
}

bool EditorUiCanvas::IsDragging() const
{
	return m_state == State::Moving || m_state == State::Reordering;
}

const std::optional<EditorUiLayout::Place>& EditorUiCanvas::GetPlace() const
{
	return m_place;
}

std::vector<EditorUiCanvas::Target> EditorUiCanvas::FindTargets(const EditorUiDocument& document, EditorUiPreview& preview, size_t node) const
{
	std::vector<Target> result;
	const UiElement element = preview.FindElement(node);

	for (const char* property : { "left", "top", "right", "bottom", "width", "height" })
	{
		Target target{ property, {} };

		if (element.IsValid())
		{
			const UiStyleValue value = element.GetComputedStyle(property);

			if (value.origin == UiStyleOrigin::Rule)
				if (const std::optional<StyleTarget> rule = preview.FindRule(document, value))
					for (const EditorUiPreview::RuleUse& use : preview.GetRules(document, node))
						if (use.count == 1 && use.target.sheet == rule->sheet && use.target.rule == rule->rule)
							target.target = *rule;
		}

		result.push_back(std::move(target));
	}

	return result;
}

bool EditorUiCanvas::Apply(EditorUiDocument& document, size_t node, const std::vector<Target>& targets,
	const std::vector<EditorUiLayout::Write>& writes, std::uint64_t mergeKey) const
{
	const std::string element = document.GetSource().GetPath(node);
	bool isChanged = false;

	// all into the style attribute or one rule share a file, and with it the merge key
	for (const EditorUiLayout::Write& write : writes)
		for (const Target& target : targets)
			if (target.property == write.property)
				isChanged |= EditorUiEditing::SetStyle(document, document.GetSource().FindByPath(element), target.target, write.property, write.value, mergeKey);

	return isChanged;
}

void EditorUiCanvas::FindPlace(const EditorUiDocument& document, const EditorUiPreview& preview, Point point)
{
	m_place.reset();

	const UiSource& source = document.GetSource();
	const size_t element = source.FindByPath(m_element);
	size_t over = preview.Pick(source, point);

	if (element == none || over == none)
		return;

	// not into itself
	for (size_t current = over; current != none; current = source.GetElements()[current].parent)
		if (current == element)
		{
			over = element;
			break;
		}

	const auto getBounds = [&preview](size_t node) -> std::optional<UiBounds>
		{
			const UiElement found = preview.FindElement(node);

			return found.IsValid() ? std::optional(found.GetBounds()) : std::nullopt;
		};

	// into a container, else beside what is there
	size_t parent = over;

	if (over == element || !EditorUiEditing::IsContainer(source, over))
		parent = source.GetElements()[over].parent;

	const std::optional<UiBounds> bounds = parent != none ? getBounds(parent) : std::nullopt;

	if (!bounds)
		return;

	std::vector<UiBounds> boxes;
	std::vector<size_t> indices; // of the boxes among the children without the dragged one
	size_t index = 0;

	for (const size_t child : EditorUiEditing::GetChildren(source, parent))
	{
		if (child == element)
			continue;

		if (const std::optional<UiBounds> box = getBounds(child); box && !preview.IsAbsolute(child))
		{
			boxes.push_back(*box);
			indices.push_back(index);
		}

		index++;
	}

	const UiElement container = preview.FindElement(parent);
	const std::string display = container.GetComputedStyle("display").value;
	bool isRow = display == "flex" && !container.GetComputedStyle("flex-direction").value.starts_with("column");

	// boxes which stand beside each other, such as inline ones
	if (!isRow && boxes.size() > 1 && std::abs(boxes[0].y - boxes[1].y) < boxes[0].height * 0.5f)
		isRow = true;

	EditorUiLayout::Place place = EditorUiLayout::FindPlace(boxes, *bounds, point, isRow);
	place.index = place.index < indices.size() ? indices[place.index] : index;

	m_parent = parent;
	m_place = place;
}

void EditorUiCanvas::Update(EditorUiDocument& document, EditorUiPreview& preview, const Input& input)
{
	const UiSource& source = document.GetSource();

	if (input.isCancelled && m_state != State::Idle)
	{
		// one step, which is there if something was written
		if (m_state == State::Moving && document.GetRevision() != m_revision)
			document.Discard();

		Reset();
		return;
	}

	if (m_state == State::Idle)
	{
		if (!input.isPressed)
			return;

		m_start = input.point;
		m_handle = Handle::None;
		m_clicked.clear();

		const size_t selected = document.GetSelected();

		// the handles of the selected one come before what is under them
		if (selected != none && preview.IsAbsolute(selected))
		{
			const Handle handle = EditorUiLayout::FindHandle(preview.FindElement(selected).GetBounds(), input.point, input.handleRadius);

			if (handle != Handle::None && handle != Handle::Move)
				m_handle = handle;
		}

		if (m_handle == Handle::None)
		{
			size_t node = preview.Pick(source, input.point);
			const size_t clicked = node;

			// a drag of the selected one moves it, also where its children are
			if (selected != none && selected != source.FindBody())
				if (const UiElement element = preview.FindElement(selected); element.IsValid() && EditorUiLayout::IsInside(element.GetBounds(), input.point))
					for (size_t current = node; current != none; current = source.GetElements()[current].parent)
						if (current == selected && preview.IsAbsolute(selected))
							node = selected;

			document.Select(node);
			m_clicked = clicked < source.GetElements().size() ? source.GetPath(clicked) : std::string();
			m_handle = Handle::Move;
		}

		const size_t node = document.GetSelected();

		if (node == none || !EditorUiEditing::IsMovable(source, node))
			return;

		m_element = source.GetPath(node);
		m_state = State::Pressed;

		return;
	}

	const float dx = input.point.x - m_start.x;
	const float dy = input.point.y - m_start.y;

	if (m_state == State::Pressed)
	{
		if (!input.isDown)
		{
			// a click into the selected one, on something of it
			if (!m_clicked.empty())
				document.Select(source.FindByPath(m_clicked));

			Reset();
			return;
		}

		if (std::abs(dx) < input.dragThreshold && std::abs(dy) < input.dragThreshold)
			return;

		const size_t node = source.FindByPath(m_element);

		if (node != none && preview.IsAbsolute(node))
		{
			const std::optional<EditorUiLayout::DragStart> start = preview.ReadDragStart(node);

			if (!start)
			{
				Reset();
				return;
			}

			m_drag = *start;
			m_targets = FindTargets(document, preview, node);
			m_revision = document.GetRevision();
			m_written = m_revision;
			m_mergeKey++;
			m_state = State::Moving;
		}
		else
			m_state = State::Reordering;
	}

	const size_t node = source.FindByPath(m_element);

	if (node == none)
	{
		Reset();
		return;
	}

	if (m_state == State::Moving)
	{
		const std::vector<EditorUiLayout::Write> writes = EditorUiLayout::Drag(m_drag, m_handle, dx, dy, input.step);

		Apply(document, node, m_targets, writes, m_mergeKey);
	}
	else if (input.isDown)
		FindPlace(document, preview, input.point);

	if (!input.isDown)
	{
		if (m_state == State::Reordering && m_place)
			EditorUiEditing::Move(document, node, m_parent, m_place->index);

		Reset();
	}
}

bool EditorUiCanvas::Nudge(EditorUiDocument& document, EditorUiPreview& preview, float dx, float dy, float step)
{
	const size_t node = document.GetSelected();

	if (node == none || !preview.IsAbsolute(node))
		return false;

	const std::optional<EditorUiLayout::DragStart> start = preview.ReadDragStart(node);

	if (!start)
		return false;

	// one unit of the property, which is not one pixel of the layout
	const auto getStep = [step](const std::optional<EditorUiValues::Length>& length, const EditorUiValues::Scales& scales)
		{
			const EditorUiValues::Length unit{ 1.0f, length ? length->unit : "dp" };
			const float fine = unit.unit == "%" || unit.unit == "vw" || unit.unit == "vh" || unit.unit == "em" ? 0.1f : 1.0f;

			return EditorUiValues::ToPixels(unit, scales) * fine * step;
		};

	const float x = dx * getStep(start->left ? start->left : start->right, start->horizontal);
	const float y = dy * getStep(start->top ? start->top : start->bottom, start->vertical);

	return Apply(document, node, FindTargets(document, preview, node), EditorUiLayout::Drag(*start, Handle::Move, x, y, 1.0f), ++m_mergeKey);
}
