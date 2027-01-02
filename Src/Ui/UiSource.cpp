#include "UiSource.h"
#include "UiTextTools.h"

#include <algorithm>
#include <charconv>
#include <format>

namespace
{
	void AddUtf8(std::string& result, unsigned long code)
	{
		if (code < 0x80)
			result += static_cast<char>(code);
		else if (code < 0x800)
		{
			result += static_cast<char>(0xC0 | (code >> 6));
			result += static_cast<char>(0x80 | (code & 0x3F));
		}
		else if (code < 0x10000)
		{
			result += static_cast<char>(0xE0 | (code >> 12));
			result += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
			result += static_cast<char>(0x80 | (code & 0x3F));
		}
		else if (code < 0x110000)
		{
			result += static_cast<char>(0xF0 | (code >> 18));
			result += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
			result += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
			result += static_cast<char>(0x80 | (code & 0x3F));
		}
	}

	// the entity at 'position' as the library reads it: its length, 0 if there is none
	size_t ReadEntity(std::string_view text, size_t position, std::string* result)
	{
		const std::string_view rest = text.substr(position);
		constexpr std::pair<std::string_view, char> named[] = { { "&lt;", '<' }, { "&gt;", '>' }, { "&amp;", '&' }, { "&quot;", '"' } };

		for (const auto& [entity, character] : named)
			if (rest.starts_with(entity))
			{
				if (result != nullptr)
					*result += character;

				return entity.size();
			}

		if (!rest.starts_with("&#"))
			return 0;

		const bool isHex = rest.size() > 2 && rest[2] == 'x';
		const size_t start = isHex ? 3 : 2;
		const size_t end = rest.find(';', start);

		if (end == std::string_view::npos || end == start || end - start > 8)
			return 0;

		unsigned long code = 0;
		const auto parsed = std::from_chars(rest.data() + start, rest.data() + end, code, isHex ? 16 : 10);

		if (parsed.ec != std::errc() || parsed.ptr != rest.data() + end || code == 0 || code == 0xFFFFFFFF)
			return 0;

		if (result != nullptr)
			AddUtf8(*result, code);

		return end + 1;
	}

	std::string Decode(std::string_view text)
	{
		std::string result;
		result.reserve(text.size());

		for (size_t i = 0; i < text.size();)
		{
			if (text[i] == '&')
				if (const size_t length = ReadEntity(text, i, &result); length > 0)
				{
					i += length;
					continue;
				}

			result += text[i++];
		}

		return result;
	}

	// follows {{ }} as the library does, false if it would give up
	bool FollowBrackets(bool& isInside, bool& isInString, char c, char previous)
	{
		if (isInside)
		{
			if (c == '\'')
				isInString = !isInString;

			if (!isInString)
			{
				if (c == '}' && previous == '}')
					isInside = false;
				else if ((c == '{' && previous == '{') || (previous == '}' && c != '}' && c != '\'')
					|| (previous == '/' && c == '>') || (previous == '<' && c == '/'))
					return false;
			}
		}
		else if (c == '{' && previous == '{')
			isInside = true;
		else if (c == '}' && previous == '}')
			return false;

		return true;
	}

	bool AreBracketsBalanced(std::string_view text)
	{
		bool isInside = false;
		bool isInString = false;
		char previous = 0;

		for (const char c : text)
		{
			if (!FollowBrackets(isInside, isInString, c, previous))
				return false;

			previous = c;
		}

		return !isInside;
	}

	std::string EscapeElementText(std::string_view text)
	{
		// expressions are left as they are, the library reads them before it reads entities
		const bool isBound = AreBracketsBalanced(text);

		std::string result;
		bool isInside = false;
		bool isInString = false;
		char previous = 0;

		for (size_t i = 0; i < text.size(); i++)
		{
			const char c = text[i];

			if (isBound)
				FollowBrackets(isInside, isInString, c, previous);

			previous = c;

			if (isInside)
				result += c;
			else if (c == '<')
				result += "&lt;";
			else if (c == '>')
				result += "&gt;";
			else if (c == '&' && ReadEntity(text, i, nullptr) > 0)
				result += "&amp;";
			else if (!isBound && c == '{')
				result += "&#123;";
			else if (!isBound && c == '}')
				result += "&#125;";
			else
				result += c;
		}

		return result;
	}

	// '<' and '>' stay readable, such as in data-if="a > 0"
	std::string EscapeAttribute(std::string_view value, char quote)
	{
		std::string result;

		for (size_t i = 0; i < value.size(); i++)
		{
			if (value[i] == quote)
				result += quote == '"' ? "&quot;" : "&#39;";
			else if (value[i] == '&' && ReadEntity(value, i, nullptr) > 0)
				result += "&amp;";
			else
				result += value[i];
		}

		return result;
	}

	bool IsValidAttributeName(std::string_view name)
	{
		return !name.empty() && name.find_first_of(" \t\r\n=/>\"'<{}") == std::string_view::npos;
	}

	// as BaseXMLParser of the library, with the places of what it reads
	class Parser
	{
	public:
		Parser(const std::string& text, std::vector<UiSourceElement>& elements) : m_text(text), m_elements(elements) {}
		Parser(const Parser&) = delete;
		Parser& operator=(const Parser&) = delete;
		Parser(Parser&&) = delete;
		Parser& operator=(Parser&&) = delete;

		// false if something is damaged
		bool Read()
		{
			if (m_text.starts_with("\xEF\xBB\xBF"))
				m_position = 3;

			if (Peek("<?"))
			{
				std::string skipped;
				Find(">", skipped);
			}

			bool isStopped = false;

			for (;;)
			{
				// fails at the end of the text too, what follows the last tag is dropped
				if (!Find("<", m_data, true))
				{
					isStopped = m_position < m_text.size();
					break;
				}

				const size_t tag = m_position - 1;

				if (Peek("!--"))
				{
					std::string comment;

					if (!Find("-->", comment))
					{
						isStopped = true;
						break;
					}
				}
				else if (Peek("![CDATA["))
				{
					const size_t begin = m_position;
					std::string content;
					Find("]]>", content);
					AddData(content, begin);
				}
				else if (Peek("/"))
				{
					if (!ReadCloseTag(tag))
					{
						isStopped = true;
						break;
					}

					if (m_open.empty())
						break;
				}
				else if (!ReadOpenTag(tag))
				{
					isStopped = true;
					break;
				}
			}

			const bool isOpen = !m_open.empty();

			for (const size_t element : m_open)
			{
				m_elements[element].content.end = m_text.size();
				m_elements[element].range.end = m_text.size();
			}

			return !isStopped && !isOpen && !m_isDamaged;
		}

	private:
		// of a run of text, which comments don't divide
		void AddData(std::string_view data, size_t begin)
		{
			if (data.empty())
				return;

			if (m_data.empty())
				m_dataRange.begin = begin;

			m_data += data;
			m_dataRange.end = begin + data.size();
		}

		void SendData()
		{
			if (!m_open.empty() && !std::ranges::all_of(m_data, UiText::IsSpace))
				m_elements[m_open.back()].children.push_back({ UiSource::none, Decode(m_data), m_dataRange });

			m_data.clear();
		}

		bool ReadOpenTag(size_t tag)
		{
			SendData();

			std::string name;

			if (!FindWord(name, "/>"))
				return false;

			UiSourceElement element;
			element.tag = UiText::ToLower(name);
			element.range.begin = tag;
			element.startTag.begin = tag;

			bool isOpened = false;
			bool isTemplate = false;

			if (Peek(">"))
				isOpened = true;
			else if (Peek("/") && Peek(">"))
				element.isSelfClosing = true;
			else
			{
				if (!ReadAttributes(element.attributes, isTemplate))
					return false;

				if (Peek(">"))
					isOpened = true;
				else if (Peek("/") && Peek(">"))
					element.isSelfClosing = true;
				else
					return false;
			}

			element.startTag.end = m_position;
			element.content = { m_position, m_position };
			element.range.end = m_position;
			element.isClosed = !isOpened;

			const size_t index = m_elements.size();

			if (!m_open.empty())
			{
				const UiSourceElement& parent = m_elements[m_open.back()];
				element.parent = m_open.back();
				element.isInTemplate = parent.isInTemplate || std::ranges::any_of(parent.attributes, [](const UiSourceAttribute& a) { return a.name == "data-for"; });
				m_elements[element.parent].children.push_back({ index, {}, {} });
			}

			const std::string lower = element.tag;
			m_elements.push_back(std::move(element));

			if (!isOpened)
				return true;

			m_open.push_back(index);

			if (lower == "script" || lower == "style")
				return ReadRawContent(lower);

			return true;
		}

		// everything up to the closing tag of 'tag'
		bool ReadRawContent(const std::string& tag)
		{
			const size_t begin = m_position;

			for (;;)
			{
				std::string skipped;

				if (!Find("<", skipped))
					return false;

				const size_t close = m_position - 1;

				if (!Peek("/", false))
					continue;

				std::string name;

				if (!Find(">", name))
					continue;

				const size_t slash = name.find('/');

				if (UiText::ToLower(UiText::Trim(std::string_view(name).substr(slash == std::string::npos ? 0 : slash + 1))) != tag)
					continue;

				CloseElement(close);
				AddData({}, begin);

				return true;
			}
		}

		void CloseElement(size_t tag)
		{
			UiSourceElement& element = m_elements[m_open.back()];
			element.content.end = tag;
			element.range.end = m_position;
			element.isClosed = true;
			m_open.pop_back();
		}

		bool ReadCloseTag(size_t tag)
		{
			if (m_open.empty())
				return false;

			SendData();

			std::string name;

			if (!Find(">", name))
				return false;

			if (UiText::ToLower(UiText::Trim(name)) != m_elements[m_open.back()].tag)
				m_isDamaged = true;

			CloseElement(tag);

			return true;
		}

		bool ReadAttributes(std::vector<UiSourceAttribute>& attributes, bool& isTemplate)
		{
			for (;;)
			{
				UiSourceAttribute attribute;

				if (!FindWord(attribute.name, "=/>"))
					return false;

				// the word started where its first character is
				const size_t nameEnd = m_position;
				size_t end = nameEnd;

				while (end > 0 && UiText::IsSpace(m_text[end - 1]))
					end--;

				attribute.range = { end - attribute.name.size(), end };
				attribute.valueRange = { end, end };

				if (Peek("="))
				{
					std::string value;

					if (Peek("\"") || Peek("'"))
					{
						attribute.quote = m_text[m_position - 1];
						attribute.valueRange.begin = m_position;

						const char quote[] = { attribute.quote, 0 };

						if (!Find(quote, value))
							return false;

						attribute.valueRange.end = m_position - 1;
					}
					else
					{
						while (m_position < m_text.size() && UiText::IsSpace(m_text[m_position]))
							m_position++;

						attribute.valueRange.begin = m_position;

						if (!FindWord(value, "/>"))
							return false;

						attribute.valueRange.end = attribute.valueRange.begin + value.size();
					}

					attribute.value = Decode(value);
					attribute.hasValue = true;
					attribute.range.end = attribute.valueRange.end + (attribute.quote != 0 ? 1 : 0);
				}

				if (attribute.name == "data-for")
					isTemplate = true;

				attributes.push_back(std::move(attribute));

				if (Peek("/", false) || Peek(">", false))
					return true;
			}
		}

		bool FindWord(std::string& word, std::string_view terminators)
		{
			while (m_position < m_text.size())
			{
				const char c = m_text[m_position];

				if (UiText::IsSpace(c))
				{
					if (!word.empty())
						return true;

					m_position++;
					continue;
				}

				if (terminators.find(c) != std::string_view::npos)
					return !word.empty();

				word += c;
				m_position++;
			}

			return false;
		}

		// what is before 'string' goes into 'data', which is consumed
		bool Find(const char* string, std::string& data, bool isMindingBrackets = false)
		{
			bool isInside = false;
			bool isInString = false;
			char previous = 0;

			while (m_position < m_text.size())
			{
				const char c = m_text[m_position];

				if (isMindingBrackets && !FollowBrackets(isInside, isInString, c, previous))
				{
					m_isDamaged = true;
					return false;
				}

				if (c == string[0] && !isInside && Peek(string))
					return true;

				if (&data == &m_data)
					AddData(std::string_view(&m_text[m_position], 1), m_position);
				else
					data += c;

				previous = c;
				m_position++;
			}

			return false;
		}

		// white space before it is skipped
		bool Peek(const char* string, bool isConsuming = true)
		{
			size_t position = m_position;

			for (int i = 0; string[i] != 0;)
			{
				if (position >= m_text.size())
					return false;

				const char c = m_text[position];

				if (i == 0 && UiText::IsSpace(c))
				{
					position++;
					continue;
				}

				if (c != string[i])
					return false;

				i++;
				position++;
			}

			if (isConsuming)
				m_position = position;

			return true;
		}

	private:
		const std::string& m_text;
		std::vector<UiSourceElement>& m_elements;
		std::vector<size_t> m_open;
		std::string m_data;
		UiTextRange m_dataRange;
		size_t m_position = 0;
		bool m_isDamaged = false;
	};

	// changes the start of each line from 'from' to 'to'
	std::string Reindent(std::string_view markup, std::string_view from, std::string_view to)
	{
		std::string result;
		size_t position = 0;

		while (position < markup.size())
		{
			size_t end = markup.find('\n', position);
			end = end == std::string_view::npos ? markup.size() : end + 1;

			std::string_view line = markup.substr(position, end - position);

			if (position > 0 && line.starts_with(from) && !UiText::Trim(line).empty())
			{
				result += to;
				line.remove_prefix(from.size());
			}

			result += line;
			position = end;
		}

		return result;
	}
}

void UiSource::SetText(std::string text)
{
	m_text = std::move(text);
	Parse();
}

void UiSource::Parse()
{
	m_elements.clear();

	Parser parser(m_text, m_elements);
	m_isComplete = parser.Read();
}

size_t UiSource::FindBody() const
{
	for (size_t i = 0; i < m_elements.size(); i++)
		if (m_elements[i].tag == "body")
			return i;

	return none;
}

const UiSourceAttribute* UiSource::FindAttribute(size_t element, std::string_view name) const
{
	if (element >= m_elements.size())
		return nullptr;

	// the last one of a name counts
	const std::vector<UiSourceAttribute>& attributes = m_elements[element].attributes;

	for (auto attribute = attributes.rbegin(); attribute != attributes.rend(); ++attribute)
		if (attribute->name == name)
			return &*attribute;

	return nullptr;
}

std::vector<size_t> UiSource::GetElementChildren(size_t element) const
{
	std::vector<size_t> result;

	for (const UiSourceChild& child : m_elements[element].children)
		if (child.element != none)
			result.push_back(child.element);

	return result;
}

std::string UiSource::GetPath(size_t element) const
{
	if (element >= m_elements.size())
		return {};

	std::string path;

	for (size_t current = element; current != none; current = m_elements[current].parent)
	{
		const UiSourceAttribute* id = FindAttribute(current, "id");

		if (id != nullptr && !id->value.empty() && id->value.find('/') == std::string::npos)
		{
			size_t count = 0;

			for (size_t i = 0; i < m_elements.size() && count < 2; i++)
				if (const UiSourceAttribute* other = FindAttribute(i, "id"); other != nullptr && other->value == id->value)
					count++;

			if (count == 1)
				return "#" + id->value + (path.empty() ? "" : "/" + path);
		}

		size_t number = 0;

		if (m_elements[current].parent != none)
			for (const size_t sibling : GetElementChildren(m_elements[current].parent))
			{
				if (sibling == current)
					break;

				if (m_elements[sibling].tag == m_elements[current].tag)
					number++;
			}

		const std::string step = std::format("{}[{}]", m_elements[current].tag, number);
		path = path.empty() ? step : step + "/" + path;
	}

	return path;
}

size_t UiSource::FindByPath(std::string_view path) const
{
	size_t current = none;
	bool isFirst = true;

	while (!path.empty())
	{
		const size_t slash = path.find('/');
		const std::string_view step = path.substr(0, slash);
		path = slash == std::string_view::npos ? std::string_view() : path.substr(slash + 1);

		size_t found = none;

		if (isFirst && step.starts_with('#'))
		{
			for (size_t i = 0; i < m_elements.size(); i++)
				if (const UiSourceAttribute* id = FindAttribute(i, "id"); id != nullptr && id->value == step.substr(1))
				{
					// an id which more than one element has names none
					if (found != none)
						return none;

					found = i;
				}
		}
		else
		{
			const size_t bracket = step.rfind('[');

			if (bracket == std::string_view::npos || !step.ends_with(']'))
				return none;

			size_t number = 0;
			std::from_chars(step.data() + bracket + 1, step.data() + step.size() - 1, number);

			const std::string_view tag = step.substr(0, bracket);
			std::vector<size_t> candidates;

			if (!isFirst)
				candidates = GetElementChildren(current);
			else if (!m_elements.empty())
			{
				for (size_t i = 0; i < m_elements.size(); i++)
					if (m_elements[i].parent == none)
						candidates.push_back(i);
			}

			for (const size_t candidate : candidates)
				if (m_elements[candidate].tag == tag && number-- == 0)
				{
					found = candidate;
					break;
				}
		}

		if (found == none)
			return none;

		current = found;
		isFirst = false;
	}

	return current;
}

std::string UiSource::GetRawContent(size_t element) const
{
	if (element >= m_elements.size())
		return {};

	const UiTextRange content = m_elements[element].content;

	return m_text.substr(content.begin, content.end - content.begin);
}

std::string UiSource::GetElementText(size_t element) const
{
	std::string result;

	if (element < m_elements.size())
		for (const UiSourceChild& child : m_elements[element].children)
			result += child.text;

	return result;
}

std::vector<UiStyleDeclaration> UiSource::GetStyleProperties(size_t element) const
{
	const UiSourceAttribute* style = FindAttribute(element, "style");

	return style != nullptr ? UiStyleSource::ReadDeclarations(style->value) : std::vector<UiStyleDeclaration>();
}

bool UiSource::IsBindingAttribute(std::string_view name)
{
	constexpr std::string_view bindings[] = { "alias", "attr", "attrif", "checked", "class", "event", "for", "if", "model", "rml", "style",
		"text", "value", "visible" };

	if (!name.starts_with("data-"))
		return false;

	const std::string_view rest = name.substr(5);

	return std::ranges::find(bindings, rest.substr(0, rest.find('-'))) != std::end(bindings);
}

std::vector<UiBinding> UiSource::GetBindings(size_t element) const
{
	std::vector<UiBinding> result;

	if (element >= m_elements.size())
		return result;

	const auto addExpressions = [&result](const std::string& attribute, std::string_view text)
		{
			bool isInside = false;
			bool isInString = false;
			char previous = 0;
			size_t begin = 0;

			for (size_t i = 0; i < text.size(); i++)
			{
				const bool wasInside = isInside;

				if (!FollowBrackets(isInside, isInString, text[i], previous))
					return;

				if (!wasInside && isInside)
					begin = i + 1;
				else if (wasInside && !isInside)
					result.push_back({ attribute, std::string(UiText::Trim(text.substr(begin, i - 1 - begin))) });

				previous = text[i];
			}
		};

	for (const UiSourceAttribute& attribute : m_elements[element].attributes)
	{
		// the model only says which one the expressions read
		if (IsBindingAttribute(attribute.name) && attribute.name != "data-model")
			result.push_back({ attribute.name, attribute.value });
	}

	for (const UiSourceChild& child : m_elements[element].children)
		if (child.element == none)
			addExpressions({}, child.text);

	return result;
}

std::string UiSource::GetMarkedText() const
{
	std::string result;
	size_t copied = m_text.starts_with("\xEF\xBB\xBF") ? 3 : 0;

	// elements are in the order of the text
	for (size_t i = 0; i < m_elements.size(); i++)
	{
		size_t place = m_elements[i].startTag.begin + 1;

		// behind the name of the tag
		while (place < m_text.size() && UiText::IsSpace(m_text[place]))
			place++;

		place += m_elements[i].tag.size();

		result.append(m_text, copied, place - copied);
		result += std::format(" {}=\"{}\"", markerAttribute, i);
		copied = place;

		// "<a/>" and "<a>" have nothing between the name and what follows
		if (copied < m_text.size() && !UiText::IsSpace(m_text[copied]) && m_text[copied] != '/' && m_text[copied] != '>')
			result += ' ';
	}

	result.append(m_text, copied, std::string::npos);

	return result;
}

std::span<const UiEndpointEvent> UiSource::GetEndpointEvents()
{
	static constexpr UiEndpointEvent events[] =
	{
		{ "click", EndpointKind::UiClick, false },
		{ "change", EndpointKind::UiChange, false },
		{ "submit", EndpointKind::UiSubmit, false },
		{ "hover", EndpointKind::UiHoverStart, false },
		{ "leave", EndpointKind::UiHoverEnd, false },
		{ "focus", EndpointKind::UiFocus, false },
		{ "blur", EndpointKind::UiBlur, false },
		{ "show", EndpointKind::UiShow, true },
		{ "hide", EndpointKind::UiHide, true }
	};

	return events;
}

std::vector<std::string_view> UiSource::SplitEndpointEvents(std::string_view events)
{
	std::vector<std::string_view> result;

	for (size_t start = 0; start < events.size();)
	{
		size_t end = start;

		while (end < events.size() && !UiText::IsSpace(events[end]))
			end++;

		if (end > start)
			result.push_back(events.substr(start, end - start));

		start = end + 1;
	}

	return result;
}

std::vector<EndpointKind> UiSource::GetEndpointKinds(std::string_view tag, std::string_view type, const std::string* events)
{
	std::vector<EndpointKind> result;

	if (events != nullptr)
	{
		for (const std::string_view name : SplitEndpointEvents(*events))
			for (const UiEndpointEvent& event : GetEndpointEvents())
				if (name == event.name && (!event.isOfDocument || tag == "body") && !std::ranges::contains(result, event.kind))
					result.push_back(event.kind);

		return result;
	}

	const bool isButton = tag == "input" && (type == "button" || type == "submit");

	if (tag == "form")
		result.push_back(EndpointKind::UiSubmit);
	else if ((tag == "input" && !isButton) || tag == "select" || tag == "textarea")
		result.push_back(EndpointKind::UiChange);
	else
		result.push_back(EndpointKind::UiClick);

	return result;
}

std::vector<UiSourceEndpoint> UiSource::GetEndpoints() const
{
	std::vector<UiSourceEndpoint> result;

	for (size_t i = 0; i < m_elements.size(); i++)
	{
		const UiSourceAttribute* name = FindAttribute(i, "endpoint");

		if (name == nullptr || name->value.empty())
			continue;

		const UiSourceElement& element = m_elements[i];
		const UiSourceAttribute* type = FindAttribute(i, "type");
		const UiSourceAttribute* events = FindAttribute(i, "endpoint-event");

		std::vector<std::pair<std::string, std::string>> values;

		for (const UiSourceAttribute& attribute : element.attributes)
			if (attribute.name.size() > 5 && attribute.name.starts_with("data-") && !IsBindingAttribute(attribute.name))
				values.emplace_back(attribute.name.substr(5), attribute.value);

		for (const EndpointKind kind : GetEndpointKinds(element.tag, type != nullptr ? std::string_view(type->value) : std::string_view(),
			events != nullptr ? &events->value : nullptr))
			result.push_back({ name->value, kind, i, values });
	}

	return result;
}

std::vector<std::string> UiSource::GetEndpointWarnings() const
{
	std::vector<std::string> result;

	for (size_t i = 0; i < m_elements.size(); i++)
		if (const UiSourceAttribute* events = FindAttribute(i, "endpoint-event"))
		{
			const std::vector<std::string_view> names = SplitEndpointEvents(events->value);

			if (names.empty())
				result.push_back(std::format("{}: endpoint-event names no event", GetPath(i)));

			for (const std::string_view name : names)
			{
				const auto known = GetEndpointEvents();
				const auto found = std::ranges::find_if(known, [name](const UiEndpointEvent& event) { return name == event.name; });

				if (found == known.end())
					result.push_back(std::format("{}: endpoint-event has \"{}\", which is no event", GetPath(i), name));
				else if (found->isOfDocument && m_elements[i].tag != "body")
					result.push_back(std::format("{}: endpoint-event \"{}\" is only of <body>", GetPath(i), name));
			}
		}

	// the kinds of each element with a name, in the order of the text
	std::vector<std::pair<const UiSourceEndpoint*, std::vector<EndpointKind>>> elements;
	const std::vector<UiSourceEndpoint> endpoints = GetEndpoints();

	for (const UiSourceEndpoint& endpoint : endpoints)
		if (elements.empty() || elements.back().first->element != endpoint.element)
			elements.push_back({ &endpoint, { endpoint.kind } });
		else
			elements.back().second.push_back(endpoint.kind);

	for (size_t i = 0; i < elements.size(); i++)
		for (size_t j = 0; j < i; j++)
		{
			const auto& [endpoint, kinds] = elements[i];
			const auto& [other, otherKinds] = elements[j];

			if (other->name == endpoint->name && std::ranges::find_first_of(kinds, otherKinds) == kinds.end())
			{
				result.push_back(std::format("{}: the endpoint \"{}\" is of another kind at {}", GetPath(endpoint->element),
					endpoint->name, GetPath(other->element)));
				break;
			}
		}

	return result;
}

UiTextEdit UiSource::Commit(std::string text)
{
	const UiTextEdit edit = UiTextEdit::Between(m_text, text);
	SetText(std::move(text));

	return edit;
}

bool UiSource::Apply(const UiTextEdit& edit)
{
	if (!edit.Apply(m_text))
		return false;

	Parse();

	return true;
}

bool UiSource::Revert(const UiTextEdit& edit)
{
	if (!edit.Revert(m_text))
		return false;

	Parse();

	return true;
}

std::string UiSource::WithAttribute(size_t element, std::string_view name, std::string_view value) const
{
	std::string text = m_text;

	if (const UiSourceAttribute* attribute = FindAttribute(element, name))
	{
		if (attribute->value == value && attribute->hasValue)
			return text;

		if (attribute->quote != 0)
			text.replace(attribute->valueRange.begin, attribute->valueRange.end - attribute->valueRange.begin, EscapeAttribute(value, attribute->quote));
		else
			text.replace(attribute->range.begin, attribute->range.end - attribute->range.begin,
				std::format("{}=\"{}\"", name, EscapeAttribute(value, '"')));

		return text;
	}

	const UiSourceElement& target = m_elements[element];
	std::string separator = " ";
	size_t place = target.startTag.begin + 1;

	if (target.attributes.empty())
	{
		while (UiText::IsSpace(text[place]))
			place++;

		place += target.tag.size();
	}
	else
	{
		const UiSourceAttribute& last = target.attributes.back();
		place = last.range.end;

		// one on each line, as the others
		size_t begin = last.range.begin;

		while (begin > 0 && UiText::IsSpace(text[begin - 1]))
			begin--;

		const std::string_view before = std::string_view(m_text).substr(begin, last.range.begin - begin);

		if (before.find('\n') != std::string_view::npos)
			separator = before;
	}

	text.insert(place, std::format("{}{}=\"{}\"", separator, name, EscapeAttribute(value, '"')));

	return text;
}

std::string UiSource::WithoutAttribute(size_t element, std::string_view name) const
{
	std::string text = m_text;
	const std::vector<UiSourceAttribute>& attributes = m_elements[element].attributes;

	// from the back, so that the places before stay
	for (auto attribute = attributes.rbegin(); attribute != attributes.rend(); ++attribute)
	{
		if (attribute->name != name)
			continue;

		size_t begin = attribute->range.begin;

		while (begin > 0 && UiText::IsSpace(text[begin - 1]))
			begin--;

		const size_t end = attribute->range.end;
		// what follows must not grow together with what is before
		const bool needsSpace = end < text.size() && !UiText::IsSpace(text[end]) && text[end] != '/' && text[end] != '>';

		text.replace(begin, end - begin, needsSpace ? " " : "");
	}

	return text;
}

std::optional<UiTextEdit> UiSource::SetAttribute(std::string_view path, std::string_view name, std::string_view value)
{
	const size_t element = FindByPath(path);

	if (element == none || !IsValidAttributeName(name))
		return std::nullopt;

	return Commit(WithAttribute(element, name, value));
}

std::optional<UiTextEdit> UiSource::RemoveAttribute(std::string_view path, std::string_view name)
{
	const size_t element = FindByPath(path);

	if (element == none)
		return std::nullopt;

	return Commit(WithoutAttribute(element, name));
}

std::optional<UiTextEdit> UiSource::SetElementText(std::string_view path, std::string_view text)
{
	const size_t element = FindByPath(path);

	if (element == none)
		return std::nullopt;

	const UiSourceElement& target = m_elements[element];

	if (!target.isClosed || target.tag == "style" || target.tag == "script" || !GetElementChildren(element).empty())
		return std::nullopt;

	// the library reads no entities in a text area
	if (target.tag == "textarea" && text.find('<') != std::string_view::npos)
		return std::nullopt;

	const std::string escaped = target.tag == "textarea" ? std::string(text) : EscapeElementText(text);
	std::string result = m_text;

	if (target.isSelfClosing)
	{
		if (!escaped.empty())
		{
			size_t slash = m_text.rfind('/', target.startTag.end - 1);

			while (UiText::IsSpace(m_text[slash - 1]))
				slash--;

			result.replace(slash, target.startTag.end - slash, std::format(">{}</{}>", escaped, target.tag));
		}
	}
	else if (GetElementText(element) != text)
	{
		// comments and the white space around the text stay
		size_t begin = target.content.begin;
		size_t end = target.content.end;

		const auto view = std::string_view(m_text);

		for (;;)
		{
			while (begin < end && UiText::IsSpace(view[begin]))
				begin++;

			const size_t close = view.substr(begin, end - begin).starts_with("<!--") ? view.find("-->", begin + 4) : std::string_view::npos;

			if (close == std::string_view::npos || close + 3 > end)
				break;

			begin = close + 3;
		}

		for (;;)
		{
			while (end > begin && UiText::IsSpace(view[end - 1]))
				end--;

			const size_t open = view.substr(begin, end - begin).ends_with("-->") ? view.rfind("<!--", end - 3) : std::string_view::npos;

			if (open == std::string_view::npos || open < begin)
				break;

			end = open;
		}

		// those between parts of the text come behind it
		std::string comments;

		for (size_t open = view.find("<!--", begin); open != std::string_view::npos && open < end; open = view.find("<!--", open + 4))
		{
			const size_t close = view.find("-->", open + 4);

			if (close == std::string_view::npos || close + 3 > end)
				break;

			comments += view.substr(open, close + 3 - open);
		}

		result.replace(begin, end - begin, escaped + comments);
	}

	return Commit(std::move(result));
}

std::optional<UiTextEdit> UiSource::SetRawContent(std::string_view path, std::string_view content)
{
	const size_t element = FindByPath(path);

	if (element == none)
		return std::nullopt;

	const UiSourceElement& target = m_elements[element];

	if (!target.isClosed || target.isSelfClosing || (target.tag != "style" && target.tag != "script"))
		return std::nullopt;

	// would end the element
	for (size_t open = content.find('<'); open != std::string_view::npos; open = content.find('<', open + 1))
	{
		size_t i = open + 1;

		while (i < content.size() && UiText::IsSpace(content[i]))
			i++;

		if (i < content.size() && content[i] == '/')
		{
			i++;

			while (i < content.size() && UiText::IsSpace(content[i]))
				i++;

			if (UiText::ToLower(content.substr(i, target.tag.size())) == target.tag)
				return std::nullopt;
		}
	}

	std::string text = m_text;
	text.replace(target.content.begin, target.content.end - target.content.begin, content);

	return Commit(std::move(text));
}

std::optional<UiTextEdit> UiSource::SetStyleProperty(std::string_view path, std::string_view name, std::string_view value)
{
	const size_t element = FindByPath(path);

	if (element == none || !UiStyleSource::IsValidName(name) || !UiStyleSource::IsValidValue(value))
		return std::nullopt;

	const UiSourceAttribute* attribute = FindAttribute(element, "style");
	std::string style = attribute != nullptr ? attribute->value : std::string();
	const std::vector<UiStyleDeclaration> declarations = UiStyleSource::ReadDeclarations(style);

	const auto found = std::find_if(declarations.rbegin(), declarations.rend(), [name](const UiStyleDeclaration& d) { return d.name == name; });

	if (found != declarations.rend())
		style.replace(found->valueRange.begin, found->valueRange.end - found->valueRange.begin, value);
	else
	{
		while (!style.empty() && UiText::IsSpace(style.back()))
			style.pop_back();

		const bool isTerminated = style.ends_with(';');

		if (!style.empty())
			style += isTerminated ? " " : "; ";

		style += std::format("{}: {}{}", name, value, isTerminated ? ";" : "");
	}

	return Commit(WithAttribute(element, "style", style));
}

std::optional<UiTextEdit> UiSource::RemoveStyleProperty(std::string_view path, std::string_view name)
{
	const size_t element = FindByPath(path);

	if (element == none)
		return std::nullopt;

	const UiSourceAttribute* attribute = FindAttribute(element, "style");

	if (attribute == nullptr)
		return UiTextEdit();

	std::string style = attribute->value;
	const std::vector<UiStyleDeclaration> declarations = UiStyleSource::ReadDeclarations(style);

	for (auto declaration = declarations.rbegin(); declaration != declarations.rend(); ++declaration)
		if (declaration->name == name)
		{
			size_t begin = declaration->range.begin;
			size_t end = declaration->range.end;

			while (end < style.size() && UiText::IsSpace(style[end]))
				end++;

			if (end >= style.size())
				while (begin > 0 && UiText::IsSpace(style[begin - 1]))
					begin--;

			style.erase(begin, end - begin);
		}

	if (style == attribute->value)
		return UiTextEdit();

	return Commit(UiText::Trim(style).empty() ? WithoutAttribute(element, "style") : WithAttribute(element, "style", style));
}

std::string UiSource::GetIndentUnit() const
{
	for (const UiSourceElement& element : m_elements)
	{
		if (element.parent == none)
			continue;

		const std::optional<std::string> indent = UiText::GetIndent(m_text, element.range.begin);
		const std::optional<std::string> outer = UiText::GetIndent(m_text, m_elements[element.parent].range.begin);

		if (indent && outer && indent->size() > outer->size() && indent->starts_with(*outer))
			return indent->substr(outer->size());
	}

	return "\t";
}

bool UiSource::CanHaveElements(size_t element) const
{
	const UiSourceElement& target = m_elements[element];

	return target.isClosed && target.tag != "style" && target.tag != "script" && target.tag != "textarea"
		&& target.tag != "head" && target.tag != "rml";
}

size_t UiSource::FindMovable(std::string_view path) const
{
	const size_t element = FindByPath(path);

	if (element == none || m_elements[element].parent == none || !m_elements[element].isClosed)
		return none;

	const std::string& tag = m_elements[element].tag;

	return tag == "body" || tag == "head" || tag == "rml" ? none : element;
}

std::string UiSource::CutMarkup(size_t element) const
{
	const UiTextRange range = m_elements[element].range;
	const std::string markup = m_text.substr(range.begin, range.end - range.begin);
	const std::optional<std::string> indent = UiText::GetIndent(m_text, range.begin);

	// the white space of a text area is part of its value
	if (!indent || indent->empty() || markup.find("<textarea") != std::string::npos)
		return markup;

	return Reindent(markup, *indent, "");
}

std::string UiSource::WithElement(size_t parent, size_t index, std::string markup) const
{
	const UiSourceElement& target = m_elements[parent];
	const std::vector<size_t> children = GetElementChildren(parent);
	const std::string newline = UiText::GetNewline(m_text);
	const bool keepsLines = markup.find("<textarea") != std::string::npos;

	const auto indented = [&](const std::string& indent) { return keepsLines ? markup : Reindent(markup, "", indent); };

	std::string text = m_text;

	if (!children.empty())
	{
		const bool isBefore = index < children.size();
		const UiTextRange sibling = m_elements[isBefore ? children[index] : children.back()].range;
		const std::optional<std::string> indent = UiText::GetIndent(m_text, sibling.begin);

		if (!indent)
			text.insert(isBefore ? sibling.begin : sibling.end, markup);
		else if (isBefore)
			text.insert(sibling.begin, indented(*indent) + newline + *indent);
		else
			text.insert(sibling.end, newline + *indent + indented(*indent));

		return text;
	}

	const std::optional<std::string> indent = UiText::GetIndent(m_text, target.range.begin);
	const std::string inner = indent ? *indent + GetIndentUnit() : std::string();
	const std::string lines = indent ? newline + inner + indented(inner) + newline + *indent : markup;

	if (target.isSelfClosing)
	{
		size_t slash = m_text.rfind('/', target.startTag.end - 1);

		while (UiText::IsSpace(m_text[slash - 1]))
			slash--;

		text.replace(slash, target.startTag.end - slash, std::format(">{}</{}>", lines, target.tag));
	}
	else if (UiText::Trim(GetRawContent(parent)).empty())
		text.replace(target.content.begin, target.content.end - target.content.begin, lines);
	else
		text.insert(target.content.end, markup);

	return text;
}

std::optional<UiTextEdit> UiSource::AddElement(std::string_view parentPath, size_t index, std::string_view markup)
{
	const size_t parent = FindByPath(parentPath);

	if (parent == none || !CanHaveElements(parent))
		return std::nullopt;

	markup = UiText::Trim(markup);

	// one element, which leaves what is around it as it is
	const UiSource check("<rml>" + std::string(markup) + "</rml>");

	if (!check.IsComplete() || check.m_elements.empty() || check.m_elements[0].children.size() != 1
		|| check.m_elements[0].children[0].element == none || check.m_elements[0].content.end - check.m_elements[0].content.begin != markup.size())
		return std::nullopt;

	// with the line ends of the file
	std::string lines;

	for (const char c : markup)
	{
		if (c == '\n')
			lines += UiText::GetNewline(m_text);
		else if (c != '\r')
			lines += c;
	}

	return Commit(WithElement(parent, index, std::move(lines)));
}

std::optional<UiTextEdit> UiSource::RemoveElement(std::string_view path)
{
	const size_t element = FindMovable(path);

	if (element == none)
		return std::nullopt;

	const UiTextRange range = m_elements[element].range;
	std::string text = m_text;

	if (UiText::IsAloneOnLines(text, range.begin, range.end))
		UiText::RemoveLines(text, range.begin, range.end);
	else
		text.erase(range.begin, range.end - range.begin);

	return Commit(std::move(text));
}

std::optional<UiTextEdit> UiSource::MoveElement(std::string_view path, std::string_view parentPath, size_t index)
{
	const size_t element = FindMovable(path);
	const size_t parent = FindByPath(parentPath);

	if (element == none || parent == none || !CanHaveElements(parent))
		return std::nullopt;

	// not into itself
	for (size_t current = parent; current != none; current = m_elements[current].parent)
		if (current == element)
			return std::nullopt;

	// at the place where it is, the text stays as it is
	if (parent == m_elements[element].parent)
	{
		const std::vector<size_t> children = GetElementChildren(parent);
		const size_t current = static_cast<size_t>(std::find(children.begin(), children.end(), element) - children.begin());

		if (std::min(index, children.size() - 1) == current)
			return UiTextEdit();
	}

	const std::string markup = CutMarkup(element);
	const size_t parentBegin = m_elements[parent].range.begin;

	UiSource result(m_text);

	if (!result.RemoveElement(path))
		return std::nullopt;

	const size_t removed = m_text.size() - result.m_text.size();
	const size_t newBegin = parentBegin > m_elements[element].range.begin ? parentBegin - removed : parentBegin;

	for (size_t i = 0; i < result.m_elements.size(); i++)
		if (result.m_elements[i].range.begin == newBegin)
			return Commit(result.WithElement(i, index, markup));

	return std::nullopt;
}

std::optional<UiTextEdit> UiSource::DuplicateElement(std::string_view path)
{
	const size_t element = FindMovable(path);

	if (element == none)
		return std::nullopt;

	const size_t parent = m_elements[element].parent;
	const std::vector<size_t> children = GetElementChildren(parent);
	const size_t index = static_cast<size_t>(std::find(children.begin(), children.end(), element) - children.begin());

	return Commit(WithElement(parent, index + 1, CutMarkup(element)));
}

std::optional<UiTextEdit> UiSource::SetEndpoint(std::string_view path, std::string_view name, std::string_view event)
{
	const size_t element = FindByPath(path);

	if (element == none)
		return std::nullopt;

	for (const std::string_view word : SplitEndpointEvents(event))
		if (std::ranges::none_of(GetEndpointEvents(), [word](const UiEndpointEvent& known) { return word == known.name; }))
			return std::nullopt;

	// both attributes in one edit
	UiSource result(m_text);

	const auto change = [&result, element](std::string_view attribute, std::string_view value)
		{
			result.SetText(value.empty() ? result.WithoutAttribute(element, attribute) : result.WithAttribute(element, attribute, value));
		};

	change("endpoint", name);
	change("endpoint-event", name.empty() ? std::string_view() : event);

	return Commit(std::move(result.m_text));
}

std::optional<UiTextEdit> UiSource::SetEndpointValue(std::string_view path, std::string_view key, std::string_view value)
{
	const std::string name = "data-" + std::string(key);

	if (key.empty() || IsBindingAttribute(name))
		return std::nullopt;

	return SetAttribute(path, name, value);
}
