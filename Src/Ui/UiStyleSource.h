#pragma once
#include "UiTextEdit.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct UiStyleDeclaration
{
	std::string name;
	std::string value; // without comments
	UiTextRange range; // from the name to the ';', or to the end of the value without one
	UiTextRange valueRange;
	bool isTerminated = false; // by a ';'
};

struct UiStyleRule
{
	std::string selector; // all of them as written, such as "a, b:hover"
	std::vector<std::string> selectors;
	std::string media; // of the @media block around it, such as "(max-width: 800px)"
	size_t line = 1; // of its '{', as messages and UiElement::GetComputedStyle count
	UiTextRange range; // from the selector to the '}'
	UiTextRange block; // between the braces
	std::vector<UiStyleDeclaration> declarations;
	bool isClosed = false;
};

// the text of a style sheet (.rcss, or the content of a <style> element) with the places of its rules, read as the
// library reads it. Rules are changed in the text, so comments, spritesheets and other @ blocks stay
class UiStyleSource
{
public:
	static constexpr size_t none = static_cast<size_t>(-1);

public:
	UiStyleSource() = default;
	explicit UiStyleSource(std::string text) { SetText(std::move(text)); }

	void SetText(std::string text);
	const std::string& GetText() const { return m_text; }

public: // rules
	// style rules in the order of the text, also those in @media blocks
	const std::vector<UiStyleRule>& GetRules() const { return m_rules; }

	// names a rule by its media query, selector and which of those with the same it is, so that it stays
	// the same while other rules are added and changed
	std::string GetPath(size_t rule) const;
	size_t FindByPath(std::string_view path) const;

	// the rule with this selector among its list whose line is closest, for the rule which gave an element a value
	size_t FindRule(std::string_view selector, size_t line) const;

	// declarations of a block or of a style attribute, from 'begin' to the '}' or the end of the text
	static std::vector<UiStyleDeclaration> ReadDeclarations(std::string_view text, size_t begin = 0, size_t* end = nullptr);

public: // changes. Nothing if the rule is not there or the value would damage the sheet
	std::optional<UiTextEdit> SetProperty(std::string_view path, std::string_view name, std::string_view value);
	std::optional<UiTextEdit> RemoveProperty(std::string_view path, std::string_view name);
	// at the end of the sheet, or of the last block of 'media'
	std::optional<UiTextEdit> AddRule(std::string_view selector, std::string_view media = {});
	std::optional<UiTextEdit> RemoveRule(std::string_view path);

	bool Apply(const UiTextEdit& edit);
	bool Revert(const UiTextEdit& edit);

	static bool IsValidName(std::string_view name);
	// no ';', braces or comments outside of quotes, and no open quote
	static bool IsValidValue(std::string_view value);

private:
	struct MediaBlock
	{
		std::string query;
		size_t end; // of its '}'
	};

	UiTextEdit Commit(std::string text);
	void Parse();

private:
	std::string m_text;
	std::vector<UiStyleRule> m_rules;
	std::vector<MediaBlock> m_media;
};
