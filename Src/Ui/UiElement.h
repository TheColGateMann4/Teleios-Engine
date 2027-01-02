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

// where an element is in the window, in pixels
struct UiBounds
{
	float x = 0.0f;
	float y = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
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
