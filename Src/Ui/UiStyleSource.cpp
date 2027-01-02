#include "UiStyleSource.h"
#include "UiTextTools.h"

#include <format>

namespace
{
	// reads as the library does: comments are nowhere, also not inside of quotes
	class Reader
	{
	public:
		Reader(std::string_view text, size_t position) : m_text(text), m_position(position) {}

		bool Next(char& character, size_t& place)
		{
			while (m_position < m_text.size() && m_text.substr(m_position, 2) == "/*")
			{
				const size_t end = m_text.find("*/", m_position + 2);
				m_position = end == std::string_view::npos ? m_text.size() : end + 2;
			}

			if (m_position >= m_text.size())
				return false;

			place = m_position;
			character = m_text[m_position++];

			return true;
		}

		size_t GetPosition() const { return m_position; }

	private:
		std::string_view m_text;
		size_t m_position;
	};

	// of a list of selectors, commas in parentheses don't divide
	std::vector<std::string> SplitSelectors(std::string_view list)
	{
		std::vector<std::string> result;
		std::string current;
		int depth = 0;

		const auto add = [&]()
			{
				const std::string_view trimmed = UiText::Trim(current);

				if (!trimmed.empty())
					result.emplace_back(trimmed);

				current.clear();
			};

		for (const char character : list)
		{
			if (character == '(')
				depth++;
			else if (character == ')')
				depth--;

			if (character == ',' && depth <= 0)
				add();
			else
				current += character;
		}

		add();

		return result;
	}
}

std::vector<UiStyleDeclaration> UiStyleSource::ReadDeclarations(std::string_view text, size_t begin, size_t* end)
{
	std::vector<UiStyleDeclaration> result;
	UiStyleDeclaration current;
	enum class State { Name, Value, Quote } state = State::Name;

	Reader reader(text, begin);
	char character = 0;
	char previous = 0;
	size_t place = 0;
	size_t valueEnd = 0;
	bool hasName = false;
	bool hasValue = false;

	const auto finish = [&](size_t rangeEnd, bool isTerminated)
		{
			current.name = UiText::Trim(current.name);
			current.value = UiText::Trim(current.value);

			if (!current.name.empty() && !current.value.empty())
			{
				current.valueRange.end = valueEnd;
				current.range.end = rangeEnd;
				current.isTerminated = isTerminated;
				result.push_back(current);
			}

			current = {};
			hasName = false;
			hasValue = false;
		};

	size_t stop = text.size();

	while (reader.Next(character, place))
	{
		const bool isSpace = UiText::IsSpace(character);

		if (state == State::Name)
		{
			if (character == ';')
			{
				current = {};
				hasName = false;
			}
			else if (character == '}')
			{
				stop = place;
				break;
			}
			else if (character == ':')
				state = State::Value;
			else
			{
				if (!hasName && !isSpace)
				{
					current.range.begin = place;
					hasName = true;
				}

				current.name += character;
			}
		}
		else if (state == State::Value && character == ';')
		{
			finish(place + 1, true);
			state = State::Name;
		}
		else if (character == '}')
		{
			// ends the block, also inside of quotes
			stop = place;
			break;
		}
		else
		{
			current.value += character;

			if (!isSpace)
			{
				if (!hasValue)
				{
					current.valueRange.begin = place;
					hasValue = true;
				}

				valueEnd = place + 1;
			}

			if (state == State::Value && character == '"')
				state = State::Quote;
			else if (state == State::Quote && character == '"' && previous != '\\')
				state = State::Value;
		}

		previous = character;
	}

	if (state != State::Name)
		finish(valueEnd, false);

	if (end != nullptr)
		*end = stop;

	return result;
}

void UiStyleSource::SetText(std::string text)
{
	m_text = std::move(text);
	Parse();
}

void UiStyleSource::Parse()
{
	m_rules.clear();
	m_media.clear();

	Reader reader(m_text, m_text.starts_with("\xEF\xBB\xBF") ? 3 : 0);
	std::string token;
	size_t tokenBegin = 0;
	bool hasToken = false;
	bool isAtRule = false;
	bool isInMedia = false;
	bool isInKeyframes = false;

	size_t line = 1;
	size_t counted = 0;
	const auto lineOf = [&](size_t position)
		{
			for (; counted < position; counted++)
				if (m_text[counted] == '\n')
					line++;

			return line;
		};

	char character = 0;
	size_t place = 0;

	const auto clear = [&]()
		{
			token.clear();
			hasToken = false;
		};

	// skips the block of the '{' which was read, returns where its '}' is
	const auto readBlock = [&](std::vector<UiStyleDeclaration>* declarations)
		{
			size_t end = 0;
			std::vector<UiStyleDeclaration> read = ReadDeclarations(m_text, reader.GetPosition(), &end);

			if (declarations != nullptr)
				*declarations = std::move(read);

			reader = Reader(m_text, std::min(end + 1, m_text.size()));

			return end;
		};

	while (reader.Next(character, place))
	{
		if (character == '{')
		{
			if (isAtRule)
			{
				const std::string_view identifier = UiText::Trim(std::string_view(token).substr(0, token.find(' ')));

				if (identifier == "media")
				{
					const std::string_view trimmed = UiText::Trim(token);
					m_media.push_back({ std::string(UiText::Trim(trimmed.substr(std::min<size_t>(5, trimmed.size())))), m_text.size() });
					isInMedia = true;
				}
				else if (identifier == "keyframes")
					isInKeyframes = true;
				else
					readBlock(nullptr);

				isAtRule = false;
			}
			else if (isInKeyframes)
				readBlock(nullptr);
			else
			{
				UiStyleRule rule;
				rule.selector = UiText::Trim(token);
				rule.selectors = SplitSelectors(token);
				rule.media = isInMedia ? m_media.back().query : std::string();
				rule.line = lineOf(place);
				rule.range.begin = hasToken ? tokenBegin : place;
				rule.block.begin = place + 1;
				rule.block.end = readBlock(&rule.declarations);
				rule.isClosed = rule.block.end < m_text.size();
				rule.range.end = std::min(rule.block.end + 1, m_text.size());
				m_rules.push_back(std::move(rule));
			}

			clear();
		}
		else if (character == '@' && !isInKeyframes)
		{
			isAtRule = true;
			clear();
		}
		else if (character == '}')
		{
			if (isInKeyframes)
				isInKeyframes = false;
			else if (isInMedia)
			{
				isInMedia = false;
				m_media.back().end = place;
			}

			clear();
		}
		else
		{
			if (!hasToken && !UiText::IsSpace(character))
			{
				tokenBegin = place;
				hasToken = true;
			}

			token += character;
		}
	}
}

std::string UiStyleSource::GetPath(size_t rule) const
{
	if (rule >= m_rules.size())
		return {};

	size_t occurrence = 0;

	for (size_t i = 0; i < rule; i++)
		if (m_rules[i].selector == m_rules[rule].selector && m_rules[i].media == m_rules[rule].media)
			occurrence++;

	return std::format("{}|{}|{}", occurrence, m_rules[rule].media, m_rules[rule].selector);
}

size_t UiStyleSource::FindByPath(std::string_view path) const
{
	for (size_t i = 0; i < m_rules.size(); i++)
		if (GetPath(i) == path)
			return i;

	return none;
}

size_t UiStyleSource::FindRule(std::string_view selector, size_t line) const
{
	size_t result = none;
	size_t distance = none;

	for (size_t i = 0; i < m_rules.size(); i++)
		for (const std::string& candidate : m_rules[i].selectors)
		{
			const size_t difference = m_rules[i].line > line ? m_rules[i].line - line : line - m_rules[i].line;

			if (candidate == selector && difference < distance)
			{
				result = i;
				distance = difference;
			}
		}

	return result;
}

bool UiStyleSource::IsValidName(std::string_view name)
{
	if (name.empty())
		return false;

	for (const char c : name)
		if (!UiText::IsLetter(c) && !UiText::IsDigit(c) && c != '-' && c != '_')
			return false;

	return true;
}

bool UiStyleSource::IsValidValue(std::string_view value)
{
	char quote = 0;
	char previous = 0;

	for (const char c : value)
	{
		// the library ends a block at '}' even inside of quotes, and removes comments there
		if (c == '}' || (c == '*' && previous == '/'))
			return false;

		if (quote != 0)
		{
			if (c == quote && previous != '\\')
				quote = 0;
		}
		else if (c == '"' || c == '\'')
			quote = c;
		else if (c == ';' || c == '{')
			return false;

		previous = c;
	}

	return quote == 0 && previous != '/' && !UiText::Trim(value).empty();
}

UiTextEdit UiStyleSource::Commit(std::string text)
{
	const UiTextEdit edit = UiTextEdit::Between(m_text, text);
	SetText(std::move(text));

	return edit;
}

bool UiStyleSource::Apply(const UiTextEdit& edit)
{
	if (!edit.Apply(m_text))
		return false;

	Parse();

	return true;
}

bool UiStyleSource::Revert(const UiTextEdit& edit)
{
	if (!edit.Revert(m_text))
		return false;

	Parse();

	return true;
}

std::optional<UiTextEdit> UiStyleSource::SetProperty(std::string_view path, std::string_view name, std::string_view value)
{
	const size_t index = FindByPath(path);

	if (index == none || !m_rules[index].isClosed || !IsValidName(name) || !IsValidValue(value))
		return std::nullopt;

	const UiStyleRule& rule = m_rules[index];
	std::string text = m_text;

	// the last one counts
	for (auto declaration = rule.declarations.rbegin(); declaration != rule.declarations.rend(); ++declaration)
		if (declaration->name == name)
		{
			text.replace(declaration->valueRange.begin, declaration->valueRange.end - declaration->valueRange.begin, value);

			return Commit(std::move(text));
		}

	const std::string newline = UiText::GetNewline(m_text);
	const std::string added = std::format("{}: {};", name, value);

	// behind the last thing of the block
	size_t insert = rule.block.end;

	while (insert > rule.block.begin && UiText::IsSpace(m_text[insert - 1]))
		insert--;

	const bool isOnLines = m_text.substr(rule.block.begin, rule.block.end - rule.block.begin).find('\n') != std::string::npos;

	if (isOnLines)
	{
		std::optional<std::string> indent;

		if (!rule.declarations.empty())
			indent = UiText::GetIndent(m_text, rule.declarations.back().range.begin);

		if (!indent)
			indent = UiText::GetIndent(m_text, rule.range.begin).value_or("") + "\t";

		text.insert(insert, newline + *indent + added);
	}
	else if (insert == rule.block.end)
		text.insert(insert, " " + added + " ");
	else
		text.insert(insert, " " + added);

	if (!rule.declarations.empty() && !rule.declarations.back().isTerminated)
		text.insert(rule.declarations.back().valueRange.end, ";");

	return Commit(std::move(text));
}

std::optional<UiTextEdit> UiStyleSource::RemoveProperty(std::string_view path, std::string_view name)
{
	const size_t index = FindByPath(path);

	if (index == none)
		return std::nullopt;

	const UiStyleRule& rule = m_rules[index];
	std::string text = m_text;

	for (auto declaration = rule.declarations.rbegin(); declaration != rule.declarations.rend(); ++declaration)
		if (declaration->name == name)
		{
			size_t begin = declaration->range.begin;
			const size_t end = declaration->range.end;

			if (UiText::IsAloneOnLines(text, begin, end))
				UiText::RemoveLines(text, begin, end);
			else
			{
				while (begin > rule.block.begin && (text[begin - 1] == ' ' || text[begin - 1] == '\t'))
					begin--;

				text.erase(begin, end - begin);
			}
		}

	return Commit(std::move(text));
}

std::optional<UiTextEdit> UiStyleSource::AddRule(std::string_view selector, std::string_view media)
{
	selector = UiText::Trim(selector);

	if (selector.empty() || selector.find_first_of("{}@;") != std::string_view::npos || selector.find("/*") != std::string_view::npos)
		return std::nullopt;

	const std::string newline = UiText::GetNewline(m_text);
	std::string text = m_text;

	if (media.empty())
	{
		while (!text.empty() && UiText::IsSpace(text.back()))
			text.pop_back();

		const bool hadNewline = m_text.ends_with('\n');

		if (!text.empty())
			text += newline + newline;

		text += std::format("{} {{{}}}", selector, newline);

		if (hadNewline)
			text += newline;

		return Commit(std::move(text));
	}

	for (auto block = m_media.rbegin(); block != m_media.rend(); ++block)
		if (block->query == media && block->end < m_text.size())
		{
			const std::string indent = UiText::GetIndent(m_text, block->end).value_or("");

			size_t insert = block->end;

			while (insert > 0 && UiText::IsSpace(text[insert - 1]))
				insert--;

			text.insert(insert, std::format("{0}{0}{1}\t{2} {{{0}{1}\t}}", newline, indent, selector));

			return Commit(std::move(text));
		}

	return std::nullopt;
}

std::optional<UiTextEdit> UiStyleSource::RemoveRule(std::string_view path)
{
	const size_t index = FindByPath(path);

	if (index == none || !m_rules[index].isClosed)
		return std::nullopt;

	size_t begin = m_rules[index].range.begin;
	const size_t end = m_rules[index].range.end;
	std::string text = m_text;

	if (UiText::IsAloneOnLines(text, begin, end))
		UiText::RemoveLines(text, begin, end);
	else
		text.erase(begin, end - begin);

	return Commit(std::move(text));
}
