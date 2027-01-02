#pragma once
// only for the files which read and change source files of the interface
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace UiText
{
	// as the library takes it
	inline bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
	inline bool IsLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
	inline bool IsDigit(char c) { return c >= '0' && c <= '9'; }

	inline std::string_view Trim(std::string_view text)
	{
		while (!text.empty() && IsSpace(text.front()))
			text.remove_prefix(1);

		while (!text.empty() && IsSpace(text.back()))
			text.remove_suffix(1);

		return text;
	}

	inline std::string ToLower(std::string_view text)
	{
		std::string result(text);

		for (char& c : result)
			if (c >= 'A' && c <= 'Z')
				c = static_cast<char>(c - 'A' + 'a');

		return result;
	}

	inline const char* GetNewline(std::string_view text)
	{
		return text.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";
	}

	// the white space before 'position' on its line, nothing if something else is there
	inline std::optional<std::string> GetIndent(std::string_view text, size_t position)
	{
		size_t begin = position;

		while (begin > 0 && (text[begin - 1] == ' ' || text[begin - 1] == '\t'))
			begin--;

		if (begin > 0 && text[begin - 1] != '\n' && !(begin == 3 && text.starts_with("\xEF\xBB\xBF")))
			return std::nullopt;

		return std::string(text.substr(begin, position - begin));
	}

	// nothing but white space shares the first and the last line of the range
	inline bool IsAloneOnLines(std::string_view text, size_t begin, size_t end)
	{
		while (end < text.size() && (text[end] == ' ' || text[end] == '\t' || text[end] == '\r'))
			end++;

		return GetIndent(text, begin).has_value() && (end >= text.size() || text[end] == '\n');
	}

	// of a range which is alone on its lines
	inline void RemoveLines(std::string& text, size_t begin, size_t end)
	{
		while (begin > 0 && (text[begin - 1] == ' ' || text[begin - 1] == '\t'))
			begin--;

		const size_t newline = text.find('\n', end);

		if (newline != std::string::npos)
			end = newline + 1;
		else
		{
			// the last line has no newline behind it, the one before it goes
			end = text.size();

			if (begin > 0 && text[begin - 1] == '\n')
				begin--;

			if (begin > 0 && text[begin - 1] == '\r')
				begin--;
		}

		text.erase(begin, end - begin);
	}
}
