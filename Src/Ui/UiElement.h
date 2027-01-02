#pragma once
#include "System/EventHub.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// elements and documents of the game interface. Handles which can be copied, and which become invalid when
// their element is removed. Everything here is for the main thread

class UiEvent;

enum class UiEventType
{
	Click,
	DoubleClick,
	Change, // a value of an input or drop-down
	Submit, // of a form
	DragStart,
	Drag,
	DragOver, // on the element below the dragged one
	DragOut,
	Drop, // on the element below the dragged one
	DragEnd,
	HoverStart,
	HoverEnd,
	Focus,
	Blur,
	KeyDown,
	Scroll
};

using UiEventCallback = std::function<void(UiEvent& event)>;

// where the value of a style property comes from
enum class UiStyleOrigin
{
	Default, // of the library
	Inherited, // from an element around it
	Rule, // of a style sheet
	Inline // the style attribute, or set by code or a data binding
};

struct UiStyleValue
{
	std::string value; // empty for an unknown property
	UiStyleOrigin origin = UiStyleOrigin::Default;
	// of a rule, also for a value inherited from one. The file, which is the document for a <style> element
	std::string sheet;
	size_t line = 0; // of the '{' of the rule
	std::string selector;
};

// where an element is in the window, in pixels
struct UiBounds
{
	float x = 0.0f;
	float y = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
};

// the box of an element in pixels, edges in the order top, right, bottom, left
struct UiBox
{
	UiBounds border; // the border box
	float margin[4] = {};
	float borderWidth[4] = {};
	float padding[4] = {};
};

class UiElement
{
public:
	UiElement() = default;
	explicit UiElement(std::shared_ptr<void> element) : m_element(std::move(element)) {}

public:
	bool IsValid() const;
	explicit operator bool() const { return IsValid(); }
	bool operator==(const UiElement& other) const;

public: // finding others
	// invalid if there is none
	UiElement Find(std::string_view id) const;
	// first match of a CSS selector, such as ".slot > img"
	UiElement Query(std::string_view selector) const;
	// all matches below this element
	std::vector<UiElement> QueryAll(std::string_view selector) const;
	UiElement GetParent() const;
	UiElement GetChild(int index) const;
	int GetChildCount() const;
	std::string GetId() const;
	std::string GetTagName() const;

public: // content and look
	// plain text, markup in it is shown as it is. Costs nothing if the text is the same
	void SetText(std::string_view text);
	// markup of a document
	void SetContent(std::string_view rml);
	std::string GetContent() const;

	void SetClass(std::string_view name, bool isSet);
	bool HasClass(std::string_view name) const;

	void SetAttribute(std::string_view name, std::string_view value);
	std::string GetAttribute(std::string_view name) const;
	void RemoveAttribute(std::string_view name);

	// a style property, such as "width" and "40dp". False if the value is wrong. Costs nothing if it is the same
	bool SetStyle(std::string_view name, std::string_view value);
	void RemoveStyle(std::string_view name);

	void SetVisible(bool visible);
	bool IsVisible() const;

	// of inputs, text areas and drop-downs, empty for other elements
	std::string GetValue() const;
	void SetValue(std::string_view value);
	bool IsChecked() const;
	void SetChecked(bool checked);

	void Focus();
	void Blur();
	void Click();

	float GetScrollTop() const;
	void SetScrollTop(float pixels);
	UiBounds GetBounds() const;
	// height of the part which is visible, without scrollbars
	float GetClientHeight() const;

public: // for editors, of documents loaded from UiSource::GetMarkedText
	static constexpr size_t noSourceNode = static_cast<size_t>(-1);

	// the index in UiSource::GetElements of the element, or of the closest one around it which has one: rows of
	// data-for give their template, parts which the library made the element they belong to
	size_t GetSourceNode() const;

	// the value which is used of a property such as "width", as far as the library tells it
	UiStyleValue GetComputedStyle(std::string_view name) const;
	UiBox GetBox() const;

public:
	UiElement AppendChild(std::string_view tag);
	// removes the element from its document, the handle becomes invalid
	void Remove();

public:
	// kept as long as the element is there. An exception of the callback is thrown out of the call of UiSystem which
	// caused the event
	void On(UiEventType type, UiEventCallback callback);

public:
	// of the implementation
	void* GetNative() const;

private:
	std::shared_ptr<void> m_element;
};

// an element with an "endpoint" attribute, see UiSystem::ConnectEndpoints
struct UiEndpoint
{
	std::string name;
	EndpointKind kind = EndpointKind::UiClick;
	std::string elementId; // empty without one
};

class UiDocument : public UiElement
{
public:
	UiDocument() = default;
	explicit UiDocument(std::shared_ptr<void> element) : UiElement(std::move(element)) {}

public:
	// a modal document is in front and takes keyboard, mouse and gamepad from the game and from other documents
	void Show(bool isModal = false);
	void Hide();
	bool IsShown() const;
	bool IsModal() const;
	// in front of the others
	void PullToFront();
	// removes the document for good
	void Close();
	// reads its style sheets again
	void ReloadStyleSheets();

	// those of its elements now, in the order of the document. For tools
	std::vector<UiEndpoint> GetEndpoints() const;
	// of a document of a scene: its events carry the entity, and what 'declared' names is declared by somebody else,
	// so that the hub hears of it once. Elements which code adds are still declared
	void SetEntity(Entity entity, std::vector<UiEndpoint> declared = {});

	// for editors: the element which is on top at a point of the window, in pixels, also one which takes no
	// pointer events. Invalid if only the body is there or nothing
	UiElement GetElementAt(float x, float y) const;
	// the elements which come from one of the source, several for the rows of a data-for, without hidden ones
	std::vector<UiElement> FindBySourceNode(size_t node) const;

	// Escape or B of a gamepad while the document is the front most modal one. The key is used up
	void SetBackHandler(std::function<void()> handler);
};

class UiEvent
{
public:
	UiEventType type = UiEventType::Click;
	UiElement target; // where it happened
	UiElement current; // whose listener this is
	UiElement dragged; // of drag events
	float mouseX = 0.0f;
	float mouseY = 0.0f;
	std::string value; // of Change
	int key = 0; // virtual key code of KeyDown, 0 for keys which have none

public:
	// no other element gets the event
	void StopPropagation() { m_isStopped = true; }
	bool IsStopped() const { return m_isStopped; }

	// a value of a submitted form, by the name of its input
	std::function<std::string(const std::string&)> parameters;

private:
	bool m_isStopped = false;
};
