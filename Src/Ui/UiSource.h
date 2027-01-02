#pragma once
#include "UiTextEdit.h"
#include "UiStyleSource.h"
#include "System/EventHub.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct UiSourceAttribute
{
	std::string name;
	std::string value; // with entities read
	UiTextRange range; // from the name to the closing quote
	UiTextRange valueRange; // between the quotes
	char quote = 0; // 0 for a value without quotes, or none
	bool hasValue = false;
};

// an element or a run of text between tags
struct UiSourceChild
{
	size_t element = static_cast<size_t>(-1); // none for text
	std::string text; // with entities read
	UiTextRange range; // of text
};

struct UiSourceElement
{
	std::string tag; // lower case, as the library takes it
	std::vector<UiSourceAttribute> attributes;
	std::vector<UiSourceChild> children;
	size_t parent = static_cast<size_t>(-1);
	UiTextRange range; // all of it
	UiTextRange startTag;
	UiTextRange content; // empty for a self closing one
	bool isSelfClosing = false;
	bool isClosed = false;
	bool isInTemplate = false; // below an element with data-for, whose content makes the rows
};

// {{ }} in a text, or a data- attribute which a data binding reads
struct UiBinding
{
	std::string attribute; // empty for one in the text
	std::string expression;
};

// what endpoint-event can name
struct UiEndpointEvent
{
	const char* name;
	EndpointKind kind;
	bool isOfDocument; // only on <body>
};

// an element with an "endpoint" attribute, one for each of its events
struct UiSourceEndpoint
{
	std::string name;
	EndpointKind kind = EndpointKind::UiClick;
	size_t element = 0;
	std::vector<std::pair<std::string, std::string>> values; // of its data- attributes, without "data-"
};

// the text of a document (.rml) with the places of its elements, read as the parser of the library reads it, also where
// the text is damaged. Changes are changes of the text: reading and writing gives the same bytes.
// Elements are counted in the order of the text, and named for changes by paths, which stay while others change
class UiSource
{
public:
	static constexpr size_t none = static_cast<size_t>(-1);
	// added to each element of the text which is loaded for an editor, never to the file. See GetMarkedText
	static constexpr const char* markerAttribute = "editor-source";

public:
	UiSource() = default;
	explicit UiSource(std::string text) { SetText(std::move(text)); }

	void SetText(std::string text);
	const std::string& GetText() const { return m_text; }
	// false if the library would stop reading, or close tags or brackets don't match
	bool IsComplete() const { return m_isComplete; }

public: // elements
	const std::vector<UiSourceElement>& GetElements() const { return m_elements; }
	// none without one
	size_t FindBody() const;

	// "#id" for a unique id, else the path of the parent with tag and which of those it is: "rml[0]/body[0]/div[2]"
	std::string GetPath(size_t element) const;
	size_t FindByPath(std::string_view path) const;

	const UiSourceAttribute* FindAttribute(size_t element, std::string_view name) const;
	// of an element without element children, with entities read and without comments
	std::string GetElementText(size_t element) const;
	// the text between its tags as it is, such as of <style>
	std::string GetRawContent(size_t element) const;
	std::vector<UiStyleDeclaration> GetStyleProperties(size_t element) const;

	// those of its text and attributes. Changing a text or an attribute which has one takes the value from the game
	std::vector<UiBinding> GetBindings(size_t element) const;
	// a data- attribute which the data bindings of the library read, the others are values of endpoints
	static bool IsBindingAttribute(std::string_view name);

	// the text to load from memory: each element carries its index, see UiElement::GetSourceNode. Lines stay
	std::string GetMarkedText() const;

public: // endpoints
	std::vector<UiSourceEndpoint> GetEndpoints() const;
	// elements of one name which have no event in common, and events which are unknown or not for the element
	std::vector<std::string> GetEndpointWarnings() const;

	// all events, in the order in which editors offer them
	static std::span<const UiEndpointEvent> GetEndpointEvents();
	// what an element of that tag and type is an endpoint for, 'events' is its endpoint-event attribute or nullptr.
	// Unknown ones and those which are not for the element are left out
	static std::vector<EndpointKind> GetEndpointKinds(std::string_view tag, std::string_view type, const std::string* events);
	// the words of an endpoint-event attribute
	static std::vector<std::string_view> SplitEndpointEvents(std::string_view events);

public:
	// Changes return what they replaced, and nothing if they are not possible: an element which is not there,
	// a name or value which would damage the file
	std::optional<UiTextEdit> SetAttribute(std::string_view path, std::string_view name, std::string_view value);
	std::optional<UiTextEdit> RemoveAttribute(std::string_view path, std::string_view name);

	// of elements without element children. Complete {{ }} stay bindings, single braces are escaped
	std::optional<UiTextEdit> SetElementText(std::string_view path, std::string_view text);
	// of <style> and <script>, change rules with a UiStyleSource of GetRawContent
	std::optional<UiTextEdit> SetRawContent(std::string_view path, std::string_view content);

	std::optional<UiTextEdit> SetStyleProperty(std::string_view path, std::string_view name, std::string_view value);
	std::optional<UiTextEdit> RemoveStyleProperty(std::string_view path, std::string_view name);

	// 'index' is the position among the element children of the parent, at the end if it is too large.
	// Lines are indented as those around them
	std::optional<UiTextEdit> AddElement(std::string_view parentPath, size_t index, std::string_view markup);
	std::optional<UiTextEdit> RemoveElement(std::string_view path);
	// 'index' is the position which the element has afterwards
	std::optional<UiTextEdit> MoveElement(std::string_view path, std::string_view parentPath, size_t index);
	// behind the element, with the same ids
	std::optional<UiTextEdit> DuplicateElement(std::string_view path);

	// "" as name removes the endpoint, "" as events leaves it to the kind of the element. Several are separated by spaces
	std::optional<UiTextEdit> SetEndpoint(std::string_view path, std::string_view name, std::string_view event = {});
	// the data- attribute 'key', which no binding may use
	std::optional<UiTextEdit> SetEndpointValue(std::string_view path, std::string_view key, std::string_view value);

	bool Apply(const UiTextEdit& edit);
	bool Revert(const UiTextEdit& edit);

private:
	void Parse();
	UiTextEdit Commit(std::string text);
	// an element which can be changed as a whole: found, closed and not the top or the body
	size_t FindMovable(std::string_view path) const;
	bool CanHaveElements(size_t element) const;
	std::vector<size_t> GetElementChildren(size_t element) const;
	std::string GetIndentUnit() const;
	std::string WithAttribute(size_t element, std::string_view name, std::string_view value) const;
	std::string WithoutAttribute(size_t element, std::string_view name) const;
	std::string WithElement(size_t parent, size_t index, std::string markup) const;
	// the markup of an element, with its lines from their indent to none
	std::string CutMarkup(size_t element) const;

private:
	std::string m_text;
	std::vector<UiSourceElement> m_elements;
	bool m_isComplete = true;
};
