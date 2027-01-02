#include "EditorUiEditing.h"

#include <algorithm>
#include <format>

namespace
{
	constexpr size_t none = UiSource::none;

	std::string GetAttributeValue(const UiSource& source, size_t element, std::string_view name)
	{
		const UiSourceAttribute* attribute = source.FindAttribute(element, name);

		return attribute != nullptr ? attribute->value : std::string();
	}

	size_t CountElements(const UiSource& source, size_t element)
	{
		size_t count = 1;

		for (const size_t child : EditorUiEditing::GetChildren(source, element))
			count += CountElements(source, child);

		return count;
	}

	bool HasDataModel(const UiSource& source, size_t element)
	{
		for (; element != none; element = source.GetElements()[element].parent)
			if (source.FindAttribute(element, "data-model") != nullptr)
				return true;

		return false;
	}

	const char* GetMarkup(EditorUiEditing::Kind kind, bool hasDataModel)
	{
		using enum EditorUiEditing::Kind;

		switch (kind)
		{
			case Panel:
				return "<div style=\"width: 240dp; height: 160dp; background-color: #161c2cee;\"></div>";
			case Text:
				return "<p>Text</p>";
			case Button:
				return "<button>Button</button>";
			case Image:
				return "<img style=\"width: 128dp; height: 128dp;\"/>";
			case Input:
				return "<input type=\"text\"/>";
			case Checkbox:
				return "<input type=\"checkbox\"/>";
			case Slider:
				return "<input type=\"range\" min=\"0\" max=\"100\" value=\"50\"/>";
			case DropDown:
				return "<select>\n\t<option value=\"first\">First</option>\n\t<option value=\"second\">Second</option>\n</select>";
			case List:
				return hasDataModel ? "<div>\n\t<div data-for=\"item : items\">{{ item.name }}</div>\n</div>"
					: "<div>\n\t<p>First</p>\n\t<p>Second</p>\n</div>";
		}

		return "<div></div>";
	}

	// adds and selects, at the position among the children of the parent
	bool Insert(UiSource& source, std::string& selection, size_t parent, size_t index, std::string_view markup)
	{
		index = (std::min)(index, EditorUiEditing::GetChildren(source, parent).size());

		const std::string path = source.GetPath(parent);

		if (!source.AddElement(path, index, markup))
			return false;

		const std::vector<size_t> children = EditorUiEditing::GetChildren(source, source.FindByPath(path));

		if (index < children.size())
			selection = source.GetPath(children[index]);

		return true;
	}

	// a move, after which the moved one is selected
	bool MoveSelecting(UiSource& source, std::string& selection, size_t element, size_t parent, size_t index)
	{
		// elements are counted in the order of the text, and the parent keeps all before it except for the moved ones
		const size_t newParent = element < parent ? parent - CountElements(source, element) : parent;

		if (!source.MoveElement(source.GetPath(element), source.GetPath(parent), index))
			return false;

		const std::vector<size_t> children = EditorUiEditing::GetChildren(source, newParent);

		if (!children.empty())
			selection = source.GetPath(children[(std::min)(index, children.size() - 1)]);

		return true;
	}

	std::string Shorten(std::string_view text, size_t length)
	{
		std::string result;

		for (const char c : text)
		{
			const bool isSpace = c == ' ' || c == '\t' || c == '\r' || c == '\n';

			if (!isSpace)
				result += c;
			else if (!result.empty() && result.back() != ' ')
				result += ' ';
		}

		if (result.size() > length)
		{
			// not in the middle of a character of UTF-8
			while (length > 0 && (static_cast<unsigned char>(result[length]) & 0xc0) == 0x80)
				length--;

			result.resize(length);
			result += "...";
		}

		return result;
	}

	std::string ToLower(std::string_view text)
	{
		std::string result(text);

		for (char& c : result)
			if (c >= 'A' && c <= 'Z')
				c = static_cast<char>(c - 'A' + 'a');

		return result;
	}
}

const char* EditorUiEditing::GetLabel(Kind kind)
{
	constexpr const char* labels[] = { "Panel", "Text", "Button", "Image", "Input", "Checkbox", "Slider", "Drop-down", "List" };

	return labels[static_cast<size_t>(kind)];
}

std::vector<size_t> EditorUiEditing::GetChildren(const UiSource& source, size_t element)
{
	std::vector<size_t> result;

	if (element < source.GetElements().size())
		for (const UiSourceChild& child : source.GetElements()[element].children)
			if (child.element != none)
				result.push_back(child.element);

	return result;
}

bool EditorUiEditing::IsMovable(const UiSource& source, size_t element)
{
	const size_t body = source.FindBody();

	if (element >= source.GetElements().size() || element == body)
		return false;

	for (size_t parent = source.GetElements()[element].parent; parent != none; parent = source.GetElements()[parent].parent)
		if (parent == body)
			return source.GetElements()[element].isClosed;

	return false;
}

bool EditorUiEditing::IsContainer(const UiSource& source, size_t element)
{
	if (element >= source.GetElements().size() || !source.GetElements()[element].isClosed)
		return false;

	const std::string& tag = source.GetElements()[element].tag;

	return tag == "body" || tag == "div" || tag == "form" || !GetChildren(source, element).empty();
}

bool EditorUiEditing::Add(EditorUiDocument& document, size_t target, Kind kind)
{
	return document.Change([&](UiSource& source, std::string& selection)
		{
			if (target >= source.GetElements().size())
				target = source.FindBody();

			if (target == none)
				return false;

			size_t parent = target;
			size_t index = static_cast<size_t>(-1);

			if (!IsContainer(source, target))
			{
				parent = source.GetElements()[target].parent;

				if (parent == none)
					return false;

				const std::vector<size_t> children = GetChildren(source, parent);
				index = static_cast<size_t>(std::ranges::find(children, target) - children.begin()) + 1;
			}

			return Insert(source, selection, parent, index, GetMarkup(kind, HasDataModel(source, parent)));
		});
}

bool EditorUiEditing::Remove(EditorUiDocument& document, size_t element)
{
	return document.Change([&](UiSource& source, std::string& selection)
		{
			if (!IsMovable(source, element) || !source.RemoveElement(source.GetPath(element)))
				return false;

			selection.clear();

			return true;
		});
}

bool EditorUiEditing::Duplicate(EditorUiDocument& document, size_t element)
{
	return document.Change([&](UiSource& source, std::string& selection)
		{
			if (!IsMovable(source, element))
				return false;

			// the copy is behind everything of the original
			const size_t copy = element + CountElements(source, element);

			if (!source.DuplicateElement(source.GetPath(element)))
				return false;

			selection = source.GetPath(copy);

			return true;
		});
}

bool EditorUiEditing::Wrap(EditorUiDocument& document, size_t element)
{
	return document.Change([&](UiSource& source, std::string& selection)
		{
			if (!IsMovable(source, element))
				return false;

			const size_t parent = source.GetElements()[element].parent;
			const std::vector<size_t> children = GetChildren(source, parent);
			const size_t index = static_cast<size_t>(std::ranges::find(children, element) - children.begin());

			if (!Insert(source, selection, parent, index, "<div></div>"))
				return false;

			const size_t wrapper = source.FindByPath(selection);

			if (wrapper == none || !source.MoveElement(source.GetPath(wrapper + 1), selection, 0))
				return false;

			selection = source.GetPath(wrapper);

			return true;
		});
}

bool EditorUiEditing::Move(EditorUiDocument& document, size_t element, size_t parent, size_t index)
{
	return document.Change([&](UiSource& source, std::string& selection)
		{
			return IsMovable(source, element) && parent < source.GetElements().size() && MoveSelecting(source, selection, element, parent, index);
		});
}

bool EditorUiEditing::SetText(EditorUiDocument& document, size_t element, std::string_view text)
{
	return document.Change([&](UiSource& source, std::string&)
		{
			return element < source.GetElements().size() && source.SetElementText(source.GetPath(element), text).has_value();
		});
}

bool EditorUiEditing::SetAttribute(EditorUiDocument& document, size_t element, std::string_view name, std::string_view value)
{
	return document.Change([&](UiSource& source, std::string& selection)
		{
			if (element >= source.GetElements().size())
				return false;

			const std::string path = source.GetPath(element);
			const bool isSet = !value.empty() ? source.SetAttribute(path, name, value).has_value() : source.RemoveAttribute(path, name).has_value();

			// a new id changes the path
			if (isSet && selection == path)
				selection = source.GetPath(element);

			return isSet;
		});
}

std::vector<std::string> EditorUiEditing::GetClasses(const UiSource& source, size_t element)
{
	const std::string value = GetAttributeValue(source, element, "class");
	std::vector<std::string> result;

	for (size_t begin = value.find_first_not_of(" \t\r\n"); begin != std::string::npos; begin = value.find_first_not_of(" \t\r\n", begin))
	{
		const size_t end = (std::min)(value.find_first_of(" \t\r\n", begin), value.size());
		result.push_back(value.substr(begin, end - begin));
		begin = end;
	}

	return result;
}

bool EditorUiEditing::SetClass(EditorUiDocument& document, size_t element, std::string_view name, bool isSet)
{
	std::vector<std::string> classes = GetClasses(document.GetSource(), element);
	const auto found = std::ranges::find(classes, name);

	if (name.empty() || name.find_first_of(" \t\r\n") != std::string_view::npos || (found != classes.end()) == isSet)
		return false;

	if (isSet)
		classes.emplace_back(name);
	else
		classes.erase(found);

	std::string value;

	for (const std::string& entry : classes)
		value += (value.empty() ? "" : " ") + entry;

	return SetAttribute(document, element, "class", value);
}

std::set<std::string> EditorUiEditing::GetSheetClasses(const EditorUiDocument& document)
{
	std::set<std::string> result;

	for (const EditorUiDocument::Sheet& sheet : document.GetSheets())
	{
		const UiStyleSource styles = document.GetStyles(sheet);

		for (const UiStyleRule& rule : styles.GetRules())
		{
			const std::string& selector = rule.selector;

			for (size_t i = selector.find('.'); i != std::string::npos; i = selector.find('.', i + 1))
			{
				size_t end = i + 1;

				while (end < selector.size() && (isalnum(static_cast<unsigned char>(selector[end])) || selector[end] == '-' || selector[end] == '_'))
					end++;

				if (end > i + 1 && !isdigit(static_cast<unsigned char>(selector[i + 1])))
					result.insert(selector.substr(i + 1, end - i - 1));
			}
		}
	}

	return result;
}

bool EditorUiEditing::SetEndpoint(EditorUiDocument& document, size_t element, std::string_view name, std::string_view event)
{
	return document.Change([&](UiSource& source, std::string&)
		{
			return element < source.GetElements().size() && source.SetEndpoint(source.GetPath(element), name, event).has_value();
		});
}

std::string EditorUiEditing::ToggleEndpointEvent(const UiSource& source, size_t element, std::string_view event)
{
	if (element >= source.GetElements().size())
		return {};

	const UiSourceAttribute* type = source.FindAttribute(element, "type");
	const UiSourceAttribute* events = source.FindAttribute(element, "endpoint-event");
	const std::vector<EndpointKind> kinds = UiSource::GetEndpointKinds(source.GetElements()[element].tag,
		type != nullptr ? std::string_view(type->value) : std::string_view(), events != nullptr ? &events->value : nullptr);

	std::string result;

	// in one order, whatever was checked first
	for (const UiEndpointEvent& known : UiSource::GetEndpointEvents())
		if (std::ranges::contains(kinds, known.kind) != (event == known.name))
			result += (result.empty() ? "" : " ") + std::string(known.name);

	return result;
}

bool EditorUiEditing::SetEndpointValue(EditorUiDocument& document, size_t element, std::string_view key, std::string_view value)
{
	return document.Change([&](UiSource& source, std::string&)
		{
			if (element >= source.GetElements().size())
				return false;

			const std::string path = source.GetPath(element);

			if (value.empty())
				return source.RemoveAttribute(path, "data-" + std::string(key)).has_value();

			return source.SetEndpointValue(path, key, value).has_value();
		});
}

bool EditorUiEditing::SetStyle(EditorUiDocument& document, size_t element, const StyleTarget& target, std::string_view property,
	std::string_view value, std::uint64_t mergeKey)
{
	if (target.isRule)
	{
		const std::vector<EditorUiDocument::Sheet> sheets = document.GetSheets();

		return target.sheet < sheets.size() && document.ChangeStyles(sheets[target.sheet], [&](UiStyleSource& styles)
			{
				return value.empty() ? styles.RemoveProperty(target.rule, property).has_value()
					: styles.SetProperty(target.rule, property, value).has_value();
			}, mergeKey);
	}

	return document.Change([&](UiSource& source, std::string&)
		{
			if (element >= source.GetElements().size())
				return false;

			const std::string path = source.GetPath(element);

			return value.empty() ? source.RemoveStyleProperty(path, property).has_value()
				: source.SetStyleProperty(path, property, value).has_value();
		}, mergeKey);
}

std::optional<EditorUiEditing::StyleTarget> EditorUiEditing::AddRule(EditorUiDocument& document, size_t sheet, std::string_view selector)
{
	const std::vector<EditorUiDocument::Sheet> sheets = document.GetSheets();

	if (sheet >= sheets.size())
		return std::nullopt;

	StyleTarget result{ true, sheet, {} };

	const bool isAdded = document.ChangeStyles(sheets[sheet], [&](UiStyleSource& styles)
		{
			if (!styles.AddRule(selector) || styles.GetRules().empty())
				return false;

			result.rule = styles.GetPath(styles.GetRules().size() - 1);

			return true;
		});

	return isAdded ? std::optional(result) : std::nullopt;
}

std::vector<std::string> EditorUiEditing::GetWarnings(const UiSource& source, size_t element)
{
	std::vector<std::string> result;

	if (element >= source.GetElements().size())
		return result;

	if (const std::string id = GetAttributeValue(source, element, "id"); !id.empty())
	{
		size_t count = 0;

		for (size_t i = 0; i < source.GetElements().size(); i++)
			if (GetAttributeValue(source, i, "id") == id)
				count++;

		if (count > 1)
			result.push_back(std::format("The id \"{}\" is used {} times", id, count));

		result.emplace_back("The game may find this element by its id: changing it breaks that");
	}

	for (const UiBinding& binding : source.GetBindings(element))
		if (binding.attribute.empty())
		{
			result.emplace_back("The game fills this text ({{ }}): changing it takes the value away");
			break;
		}

	const std::string path = source.GetPath(element) + ":";

	for (const std::string& warning : source.GetEndpointWarnings())
		if (warning.starts_with(path))
			result.push_back(warning);

	return result;
}

std::vector<EditorUiEditing::Row> EditorUiEditing::GetRows(const UiSource& source, std::string_view search, const std::set<std::string>& collapsed)
{
	std::vector<Row> result;
	const size_t body = source.FindBody();

	if (body == none)
		return result;

	const std::string wanted = ToLower(search);

	// false if neither it nor anything in it matches
	const auto visit = [&](const auto& self, size_t element, size_t depth) -> bool
		{
			const UiSourceElement& target = source.GetElements()[element];
			std::string label = target.tag;

			if (const std::string id = GetAttributeValue(source, element, "id"); !id.empty())
				label += " #" + id;

			for (const std::string& name : GetClasses(source, element))
				label += " ." + name;

			if (target.tag != "style" && target.tag != "script")
				if (const std::string text = Shorten(source.GetElementText(element), 24); !text.empty() && text != " ")
					label += "  \"" + text + "\"";

			const std::vector<size_t> children = GetChildren(source, element);
			const bool isMatch = wanted.empty() || ToLower(label).find(wanted) != std::string::npos;
			const size_t row = result.size();

			result.push_back({ element, depth, std::move(label), !children.empty() });

			bool isNeeded = isMatch;

			// deeper files are damaged ones
			if (depth < 200 && (!wanted.empty() || collapsed.empty() || !collapsed.contains(source.GetPath(element))))
				for (const size_t child : children)
					isNeeded |= self(self, child, depth + 1);

			if (!isNeeded)
				result.resize(row);

			return isNeeded;
		};

	visit(visit, body, 0);

	return result;
}
