#include "RmlUiInternal.h"
#include "Macros/ErrorMacros.h"

#include <RmlUi/Core/Box.h>
#include <RmlUi/Core/EventListener.h>

namespace
{
	using Handle = Rml::ObserverPtr<Rml::Element>;

	const char* GetEventName(UiEventType type)
	{
		switch (type)
		{
			case UiEventType::Click: return "click";
			case UiEventType::DoubleClick: return "dblclick";
			case UiEventType::Change: return "change";
			case UiEventType::Submit: return "submit";
			case UiEventType::DragStart: return "dragstart";
			case UiEventType::Drag: return "drag";
			case UiEventType::DragOver: return "dragover";
			case UiEventType::DragOut: return "dragout";
			case UiEventType::Drop: return "dragdrop";
			case UiEventType::DragEnd: return "dragend";
			case UiEventType::HoverStart: return "mouseover";
			case UiEventType::HoverEnd: return "mouseout";
			case UiEventType::Focus: return "focus";
			case UiEventType::Blur: return "blur";
			case UiEventType::KeyDown: return "keydown";
			case UiEventType::Scroll: return "scroll";
		}

		return "";
	}

	// lives as long as the element which it listens to
	class Listener : public Rml::EventListener
	{
	public:
		Listener(UiEventType type, UiEventCallback callback)
			:
			m_type(type),
			m_callback(std::move(callback))
		{

		}

		virtual void ProcessEvent(Rml::Event& event) override
		{
			if (UiRml::IsClosing())
				return;

			UiEvent result;
			result.type = m_type;
			result.target = UiRml::WrapElement(event.GetTargetElement());
			result.current = UiRml::WrapElement(event.GetCurrentElement());
			result.mouseX = event.GetParameter<float>("mouse_x", 0.0f);
			result.mouseY = event.GetParameter<float>("mouse_y", 0.0f);

			if (m_type == UiEventType::DragStart || m_type == UiEventType::Drag || m_type == UiEventType::DragOver
				|| m_type == UiEventType::DragOut || m_type == UiEventType::Drop || m_type == UiEventType::DragEnd)
				result.dragged = UiRml::WrapElement(static_cast<Rml::Element*>(event.GetParameter<void*>("drag_element", nullptr)));

			if (m_type == UiEventType::Change)
				result.value = event.GetParameter<Rml::String>("value", "");

			if (m_type == UiEventType::KeyDown)
				result.key = UiRml::GetVirtualKey(event.GetParameter<int>("key_identifier", 0));

			result.parameters = [&event](const std::string& name) { return std::string(event.GetParameter<Rml::String>(name, "")); };

			const UiRml::CodeScope code(UiRml::GetActiveSystem());

			try
			{
				m_callback(result);
			}
			catch (...)
			{
				UiRml::StoreException();
			}

			if (result.IsStopped())
				event.StopPropagation();
		}

		virtual void OnDetach(Rml::Element*) override
		{
			delete this;
		}

	private:
		UiEventType m_type;
		UiEventCallback m_callback;
	};

	Rml::Element& Require(const UiElement& element)
	{
		Rml::Element* native = UiRml::Unwrap(element);

		THROW_OBJECT_STATE_ERROR_IF("The element of the interface is empty or was removed", native == nullptr);

		return *native;
	}
}

void UiRml::SetBackHandler(Rml::ElementDocument* document, std::function<void()> handler)
{
	if (UiSystem::Impl* impl = FindSystem(document->GetContext()))
		impl->backHandlers[document] = std::move(handler);
}

UiElement UiRml::WrapElement(Rml::Element* element)
{
	if (!element)
		return {};

	return UiElement(std::make_shared<Handle>(element->GetObserverPtr()));
}

Rml::Element* UiRml::Unwrap(const UiElement& element)
{
	const Handle* handle = static_cast<const Handle*>(element.GetNative());

	return handle ? handle->get() : nullptr;
}

void* UiElement::GetNative() const
{
	return m_element.get();
}

bool UiElement::IsValid() const
{
	return UiRml::Unwrap(*this) != nullptr;
}

bool UiElement::operator==(const UiElement& other) const
{
	return UiRml::Unwrap(*this) == UiRml::Unwrap(other);
}

UiElement UiElement::Find(std::string_view id) const
{
	return UiRml::WrapElement(Require(*this).GetElementById(Rml::String(id)));
}

UiElement UiElement::Query(std::string_view selector) const
{
	return UiRml::WrapElement(Require(*this).QuerySelector(Rml::String(selector)));
}

std::vector<UiElement> UiElement::QueryAll(std::string_view selector) const
{
	Rml::ElementList found;
	Require(*this).QuerySelectorAll(found, Rml::String(selector));

	std::vector<UiElement> result;

	for (Rml::Element* element : found)
		result.push_back(UiRml::WrapElement(element));

	return result;
}

UiElement UiElement::GetParent() const
{
	return UiRml::WrapElement(Require(*this).GetParentNode());
}

UiElement UiElement::GetChild(int index) const
{
	return UiRml::WrapElement(Require(*this).GetChild(index));
}

int UiElement::GetChildCount() const
{
	return Require(*this).GetNumChildren();
}

std::string UiElement::GetId() const
{
	return Require(*this).GetId();
}

std::string UiElement::GetTagName() const
{
	return Require(*this).GetTagName();
}

void UiElement::SetText(std::string_view text)
{
	Rml::Element& element = Require(*this);
	const std::string escaped = UiRml::EscapeText(text);

	// an element which has only text keeps its text element, so nothing is parsed again
	if (element.GetNumChildren() == 1 && !escaped.empty())
		if (Rml::ElementText* child = rmlui_dynamic_cast<Rml::ElementText*>(element.GetFirstChild()))
		{
			if (child->GetText() != escaped)
				child->SetText(escaped);

			return;
		}

	if (escaped.empty() && element.GetNumChildren() == 0)
		return;

	element.SetInnerRML(escaped);
}

void UiElement::SetContent(std::string_view rml)
{
	Require(*this).SetInnerRML(Rml::String(rml));
}

std::string UiElement::GetContent() const
{
	return Require(*this).GetInnerRML();
}

void UiElement::SetClass(std::string_view name, bool isSet)
{
	Require(*this).SetClass(Rml::String(name), isSet);
}

bool UiElement::HasClass(std::string_view name) const
{
	return Require(*this).IsClassSet(Rml::String(name));
}

void UiElement::SetAttribute(std::string_view name, std::string_view value)
{
	Rml::Element& element = Require(*this);
	const Rml::String key(name);

	if (const Rml::Variant* existing = element.GetAttribute(key); existing && existing->Get<Rml::String>() == value)
		return;

	element.SetAttribute(key, Rml::String(value));
}

std::string UiElement::GetAttribute(std::string_view name) const
{
	return Require(*this).GetAttribute<Rml::String>(Rml::String(name), "");
}

void UiElement::RemoveAttribute(std::string_view name)
{
	Require(*this).RemoveAttribute(Rml::String(name));
}

bool UiElement::SetStyle(std::string_view name, std::string_view value)
{
	Rml::Element& element = Require(*this);
	const Rml::String key(name);

	if (const Rml::Property* existing = element.GetLocalProperty(key); existing && existing->ToString() == value)
		return true;

	return element.SetProperty(key, Rml::String(value));
}

void UiElement::RemoveStyle(std::string_view name)
{
	Require(*this).RemoveProperty(Rml::String(name));
}

void UiElement::SetVisible(bool visible)
{
	if (visible)
		RemoveStyle("display");
	else
		SetStyle("display", "none");
}

bool UiElement::IsVisible() const
{
	return Require(*this).IsVisible(true);
}

std::string UiElement::GetValue() const
{
	if (const Rml::ElementFormControl* control = rmlui_dynamic_cast<Rml::ElementFormControl*>(&Require(*this)))
		return control->GetValue();

	return {};
}

void UiElement::SetValue(std::string_view value)
{
	if (Rml::ElementFormControl* control = rmlui_dynamic_cast<Rml::ElementFormControl*>(&Require(*this)))
		if (control->GetValue() != value)
			control->SetValue(Rml::String(value));
}

bool UiElement::IsChecked() const
{
	return Require(*this).HasAttribute("checked");
}

void UiElement::SetChecked(bool checked)
{
	Rml::Element& element = Require(*this);

	if (checked == element.HasAttribute("checked"))
		return;

	if (checked)
		element.SetAttribute("checked", "");
	else
		element.RemoveAttribute("checked");
}

void UiElement::Focus()
{
	Require(*this).Focus(true);
}

void UiElement::Blur()
{
	Require(*this).Blur();
}

void UiElement::Click()
{
	Require(*this).Click();
}

float UiElement::GetScrollTop() const
{
	return Require(*this).GetScrollTop();
}

void UiElement::SetScrollTop(float pixels)
{
	Require(*this).SetScrollTop(pixels);
}

UiBounds UiElement::GetBounds() const
{
	Rml::Element& element = Require(*this);

	const Rml::Vector2f position = element.GetAbsoluteOffset(Rml::BoxArea::Border);
	const Rml::Vector2f size = element.GetBox().GetSize(Rml::BoxArea::Border);

	return { position.x, position.y, size.x, size.y };
}

UiBox UiElement::GetBox() const
{
	const Rml::Box& box = Require(*this).GetBox();

	constexpr Rml::BoxEdge edges[] = { Rml::BoxEdge::Top, Rml::BoxEdge::Right, Rml::BoxEdge::Bottom, Rml::BoxEdge::Left };

	UiBox result;
	result.border = GetBounds();

	for (int i = 0; i < 4; i++)
	{
		result.margin[i] = box.GetEdge(Rml::BoxArea::Margin, edges[i]);
		result.borderWidth[i] = box.GetEdge(Rml::BoxArea::Border, edges[i]);
		result.padding[i] = box.GetEdge(Rml::BoxArea::Padding, edges[i]);
	}

	return result;
}

float UiElement::GetClientHeight() const
{
	return Require(*this).GetClientHeight();
}

UiElement UiElement::AppendChild(std::string_view tag)
{
	Rml::Element& element = Require(*this);

	return UiRml::WrapElement(element.AppendChild(element.GetOwnerDocument()->CreateElement(Rml::String(tag))));
}

void UiElement::Remove()
{
	Rml::Element& element = Require(*this);

	if (Rml::Element* parent = element.GetParentNode())
		parent->RemoveChild(&element);
}

void UiElement::On(UiEventType type, UiEventCallback callback)
{
	Require(*this).AddEventListener(GetEventName(type), new Listener(type, std::move(callback)));
}

namespace
{
	Rml::ElementDocument& RequireDocument(const UiElement& element)
	{
		Rml::ElementDocument* document = rmlui_dynamic_cast<Rml::ElementDocument*>(&Require(element));

		THROW_OBJECT_STATE_ERROR_IF("The element is no document", document == nullptr);

		return *document;
	}
}

void UiDocument::Show(bool isModal)
{
	Rml::ElementDocument& document = RequireDocument(*this);

	document.Show(isModal ? Rml::ModalFlag::Modal : Rml::ModalFlag::None, isModal ? Rml::FocusFlag::Auto : Rml::FocusFlag::None);
}

void UiDocument::Hide()
{
	RequireDocument(*this).Hide();
}

bool UiDocument::IsShown() const
{
	return RequireDocument(*this).IsVisible();
}

bool UiDocument::IsModal() const
{
	return RequireDocument(*this).IsModal();
}

void UiDocument::PullToFront()
{
	RequireDocument(*this).PullToFront();
}

void UiDocument::Close()
{
	RequireDocument(*this).Close();
}

void UiDocument::ReloadStyleSheets()
{
	RequireDocument(*this).ReloadStyleSheet();
}
