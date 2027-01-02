// elements of documents which name endpoints, see UiSystem::ConnectEndpoints
#include "RmlUiInternal.h"
#include "Macros/ErrorMacros.h"
#include "Ui/UiSource.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/EventListener.h>

#include <algorithm>
#include <format>

namespace
{
	// of the library, for the events of UiSource and what ends a document
	constexpr const char* libraryEventNames[] = { "click", "change", "submit", "mouseover", "mouseout", "focus", "blur", "show", "hide", "unload" };

	// nothing for another event of the library than these
	std::optional<EndpointKind> GetKind(const Rml::String& event)
	{
		if (event == "click")
			return EndpointKind::UiClick;

		if (event == "change")
			return EndpointKind::UiChange;

		if (event == "submit")
			return EndpointKind::UiSubmit;

		if (event == "mouseover")
			return EndpointKind::UiHoverStart;

		if (event == "mouseout")
			return EndpointKind::UiHoverEnd;

		if (event == "focus")
			return EndpointKind::UiFocus;

		if (event == "blur")
			return EndpointKind::UiBlur;

		return std::nullopt;
	}

	bool IsInputOfType(const Rml::Element& element, const char* type)
	{
		return element.GetTagName() == "input" && element.GetAttribute<Rml::String>("type", "text") == type;
	}

	// what the element is an endpoint for, empty if it is none
	std::vector<EndpointKind> GetEndpointKinds(const Rml::Element& element)
	{
		if (!element.HasAttribute("endpoint") || element.GetAttribute<Rml::String>("endpoint", "").empty())
			return {};

		const Rml::String type = element.GetAttribute<Rml::String>("type", "text");

		if (!element.HasAttribute("endpoint-event"))
			return UiSource::GetEndpointKinds(element.GetTagName(), type, nullptr);

		const Rml::String events = element.GetAttribute<Rml::String>("endpoint-event", "");

		return UiSource::GetEndpointKinds(element.GetTagName(), type, &events);
	}

	bool IsEndpointFor(const Rml::Element& element, EndpointKind kind)
	{
		return std::ranges::contains(GetEndpointKinds(element), kind);
	}

	// the data- attributes which the data bindings of the library don't use
	void AddAttributes(const Rml::Element& element, EndpointEvent& event)
	{
		for (const auto& [name, value] : element.GetAttributes())
		{
			if (!name.starts_with("data-") || name.size() == 5 || UiSource::IsBindingAttribute(name))
				continue;

			const std::string_view rest = std::string_view(name).substr(5);

			event.Set(rest, std::string(value.Get<Rml::String>()));
		}
	}

	// the value of a control, nothing for those which have none to give
	std::optional<EndpointValue> GetControlValue(Rml::Element& element)
	{
		if (IsInputOfType(element, "checkbox"))
			return EndpointValue(element.HasAttribute("checked"));

		// of a group only the checked one has its value
		if (IsInputOfType(element, "radio") && !element.HasAttribute("checked"))
			return std::nullopt;

		Rml::ElementFormControl* control = rmlui_dynamic_cast<Rml::ElementFormControl*>(&element);

		if (control == nullptr || IsInputOfType(element, "button") || IsInputOfType(element, "submit"))
			return std::nullopt;

		const Rml::String value = control->GetValue();

		if (IsInputOfType(element, "range"))
		{
			EndpointEvent converter;
			converter.Set("value", std::string(value));

			return EndpointValue(converter.GetNumber("value"));
		}

		return EndpointValue(std::string(value));
	}

	void AddFields(Rml::Element& element, EndpointEvent& event)
	{
		for (int i = 0; i < element.GetNumChildren(); i++)
		{
			Rml::Element& child = *element.GetChild(i);

			if (rmlui_dynamic_cast<Rml::ElementFormControl*>(&child) != nullptr)
			{
				const Rml::String name = child.GetAttribute<Rml::String>("name", "");

				if (!name.empty() && !child.HasAttribute("disabled"))
					if (std::optional<EndpointValue> value = GetControlValue(child))
						event.Set(name, std::move(*value));
			}
			else
				AddFields(child, event);
		}
	}

	// sits at the context while it is there, and only collects: the library is in the middle of the event
	class EndpointListener : public Rml::EventListener
	{
	public:
		explicit EndpointListener(UiSystem::Impl& impl) : m_impl(impl) {}

		virtual void ProcessEvent(Rml::Event& event) override
		{
			if (UiRml::IsClosing())
				return;

			const Rml::String& type = event.GetType();
			Rml::Element* target = event.GetTargetElement();

			if (type == "show" || type == "hide" || type == "unload")
			{
				// told when it changes, a game may show a document which is shown already
				if (rmlui_dynamic_cast<Rml::ElementDocument*>(target) == nullptr)
					return;

				if (type == "show" ? m_impl.shownDocuments.insert(target).second : m_impl.shownDocuments.erase(target) > 0)
					AddOwnEvent(*target, type == "show" ? EndpointKind::UiShow : EndpointKind::UiHide);

				return;
			}

			const std::optional<EndpointKind> happened = GetKind(type);

			if (!happened)
				return;

			// each element gets these itself when it is entered or left, so moving between its children does nothing
			if (happened == EndpointKind::UiHoverStart || happened == EndpointKind::UiHoverEnd)
			{
				if (m_impl.isMouseMoving && m_impl.codeDepth == 0)
					AddOwnEvent(*target, *happened);

				return;
			}

			if (happened == EndpointKind::UiFocus || happened == EndpointKind::UiBlur)
			{
				if (m_impl.isUserInput && m_impl.codeDepth == 0)
					AddOwnEvent(*target, *happened);

				return;
			}

			for (Rml::Element* element = target; element != nullptr; element = element->GetParentNode())
			{
				if (!IsEndpointFor(*element, *happened) || element->HasAttribute("disabled"))
					continue;

				EndpointEvent result = MakeEvent(*element, *happened);

				if (happened == EndpointKind::UiChange)
				{
					// of the control which changed, which may be inside of the element
					std::optional<EndpointValue> value = GetControlValue(*target);

					// a radio button which another one took the choice from
					if (!value && IsInputOfType(*target, "radio"))
						continue;

					if (value)
						result.Set("value", std::move(*value));
				}
				else if (happened == EndpointKind::UiSubmit)
					AddFields(*element, result);

				if (happened != EndpointKind::UiChange || !IsRepeated(element, result))
					m_impl.endpointEvents.emplace_back(element, std::move(result));
			}
		}

	private:
		EndpointEvent MakeEvent(const Rml::Element& element, EndpointKind kind) const
		{
			EndpointEvent result;
			result.name = element.GetAttribute<Rml::String>("endpoint", "");
			result.kind = kind;
			AddAttributes(element, result);

			if (const UiSystem::Impl::Owner* owner = m_impl.FindOwner(element.GetOwnerDocument()))
				result.entity = owner->entity;

			return result;
		}

		// of the element itself only, not of those around it
		void AddOwnEvent(const Rml::Element& element, EndpointKind kind)
		{
			const bool isDisabled = element.HasAttribute("disabled") && kind != EndpointKind::UiShow && kind != EndpointKind::UiHide;

			if (!isDisabled && IsEndpointFor(element, kind))
				m_impl.endpointEvents.emplace_back(&element, MakeEvent(element, kind));
		}

	private:
		// a drop-down whose value is set by code sends its change twice
		bool IsRepeated(const Rml::Element* element, const EndpointEvent& event) const
		{
			const auto isSame = [](const EndpointNamedValue& a, const EndpointNamedValue& b) { return a.name == b.name && a.value == b.value; };

			for (auto queued = m_impl.endpointEvents.rbegin(); queued != m_impl.endpointEvents.rend(); ++queued)
				if (queued->first == element && queued->second.kind == event.kind)
					return std::ranges::equal(queued->second.values, event.values, isSame);

			return false;
		}

	private:
		UiSystem::Impl& m_impl;
	};

	void Collect(const Rml::Element& element, std::vector<UiEndpoint>& result)
	{
		if (const std::vector<EndpointKind> kinds = GetEndpointKinds(element); !kinds.empty())
		{
			const Rml::String name = element.GetAttribute<Rml::String>("endpoint", "");
			const Rml::Element* previous = element.GetPreviousSibling();

			// the hidden element of a data-for stays behind its rows, which are counted instead
			if (!element.HasAttribute("data-for") || previous == nullptr || previous->GetAttribute<Rml::String>("endpoint", "") != name)
				for (const EndpointKind kind : kinds)
					result.push_back({ name, kind, element.GetId() });
		}

		for (int i = 0; i < element.GetNumChildren(); i++)
			Collect(*element.GetChild(i), result);
	}
}

void UiSystem::Impl::AttachEndpoints()
{
	if (context == nullptr || events == nullptr || endpointListener != nullptr)
		return;

	endpointListener = std::make_unique<EndpointListener>(*this);

	// while the event goes down, so that a handler which stops it doesn't hide it
	for (const char* name : libraryEventNames)
		context->AddEventListener(name, endpointListener.get(), true);

	for (int i = 0; i < context->GetNumDocuments(); i++)
		if (context->GetDocument(i)->IsVisible())
			shownDocuments.insert(context->GetDocument(i));
}

const UiSystem::Impl::Owner* UiSystem::Impl::FindOwner(const Rml::Element* document) const
{
	const auto found = std::ranges::find_if(owners, [document](const Owner& owner) { return owner.document.get() == document; });

	return document != nullptr && found != owners.end() ? &*found : nullptr;
}

void UiSystem::Impl::EmitEndpoints()
{
	if (events == nullptr)
		return;

	// not those which listeners cause, they wait for the next call
	for (size_t count = endpointEvents.size(); count > 0 && !endpointEvents.empty(); count--)
	{
		// taken out first, so a listener which throws does not get it again
		const EndpointEvent event = std::move(endpointEvents.front().second);
		endpointEvents.pop_front();

		events->Emit(event);
	}
}

void UiSystem::Impl::DeclareEndpoints(std::vector<EndpointDeclaration>& declarations) const
{
	if (context == nullptr)
		return;

	for (int i = 0; i < context->GetNumDocuments(); i++)
	{
		const Rml::ElementDocument* document = context->GetDocument(i);
		std::vector<UiEndpoint> endpoints;
		Collect(*document, endpoints);

		const Owner* owner = FindOwner(document);

		for (const UiEndpoint& endpoint : endpoints)
		{
			// those of the file of a document of a scene are declared by the scene
			if (owner != nullptr && std::ranges::any_of(owner->declared, [&endpoint](const UiEndpoint& declared)
				{ return declared.name == endpoint.name && declared.kind == endpoint.kind; }))
				continue;

			declarations.push_back({ endpoint.name, endpoint.kind, document->GetSourceURL() });
		}
	}
}

void UiSystem::ConnectEndpoints(EventHub& events)
{
	THROW_OBJECT_STATE_ERROR_IF("The interface is connected to endpoints already", m_impl->events != nullptr);

	m_impl->events = &events;
	m_impl->endpointSource = events.AddSource([impl = m_impl.get()](std::vector<EndpointDeclaration>& declarations) { impl->DeclareEndpoints(declarations); });
	m_impl->AttachEndpoints();
}

void UiDocument::SetEntity(Entity entity, std::vector<UiEndpoint> declared)
{
	Rml::Element* element = UiRml::Unwrap(*this);
	Rml::ElementDocument* document = element != nullptr ? rmlui_dynamic_cast<Rml::ElementDocument*>(element) : nullptr;

	THROW_OBJECT_STATE_ERROR_IF("The element is no document", document == nullptr);

	UiSystem::Impl* impl = UiRml::FindSystem(document->GetContext());

	if (impl == nullptr)
		return;

	std::erase_if(impl->owners, [document](const UiSystem::Impl::Owner& owner) { return !owner.document || owner.document.get() == document; });
	impl->owners.push_back({ document->GetObserverPtr(), entity, std::move(declared) });
}

std::vector<UiEndpoint> UiDocument::GetEndpoints() const
{
	Rml::Element* element = UiRml::Unwrap(*this);
	Rml::ElementDocument* document = element != nullptr ? rmlui_dynamic_cast<Rml::ElementDocument*>(element) : nullptr;

	THROW_OBJECT_STATE_ERROR_IF("The element is no document", document == nullptr);

	std::vector<UiEndpoint> result;
	Collect(*document, result);

	return result;
}
