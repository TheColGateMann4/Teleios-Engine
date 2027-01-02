#pragma once
#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

// changes of source files of the interface are changes of their text, so that the rest of a file stays as it was

struct UiTextRange
{
	size_t begin = 0;
	size_t end = 0;
};

// one replacement, which can be applied in both directions. Empty if nothing changed
struct UiTextEdit
{
	size_t offset = 0;
	std::string before;
	std::string after;

	bool IsEmpty() const { return before.empty() && after.empty(); }

	// false, and the text stays, if the text at the place is not the old one
	bool Apply(std::string& text) const { return Replace(text, before, after); }
	bool Revert(std::string& text) const { return Replace(text, after, before); }

	// the smallest replacement which makes 'after' of 'before'
	static UiTextEdit Between(std::string_view before, std::string_view after)
	{
		const size_t shorter = std::min(before.size(), after.size());
		size_t start = 0;

		while (start < shorter && before[start] == after[start])
			start++;

		size_t end = 0;

		while (end < shorter - start && before[before.size() - end - 1] == after[after.size() - end - 1])
			end++;

		if (start == before.size() && start == after.size())
			return {};

		return { start, std::string(before.substr(start, before.size() - start - end)), std::string(after.substr(start, after.size() - start - end)) };
	}

private:
	bool Replace(std::string& text, const std::string& from, const std::string& to) const
	{
		if (offset > text.size() || text.compare(offset, from.size(), from) != 0)
			return false;

		text.replace(offset, from.size(), to);

		return true;
	}
};
