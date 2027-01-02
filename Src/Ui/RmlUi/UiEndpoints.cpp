// elements of documents which name endpoints, see UiSystem::ConnectEndpoints
#include "RmlUiInternal.h"
#include "Macros/ErrorMacros.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/EventListener.h>

#include <algorithm>
#include <format>

namespace
{
	constexpr const char* eventNames[] = { "click", "change", "submit" };

	// nothing for another name than those of the events
	std::optional<EndpointKind> GetKind(const Rml::String& event)
	{
		if (event == "click")
			return EndpointKind::UiClick;

		if (event == "change")
			return EndpointKind::UiChange;

		if (event == "submit")
			return EndpointKind::UiSubmit;

		return std::nullopt;
	}

	bool IsInputOfType(const Rml::Element& element, const char* type)
	{
		return element.GetTagName() == "input" && element.GetAttribute<Rml::String>("type", "text") == type;
	}

	// what the element is an endpoint for, nothing if it is none
	std::optional<EndpointKind> GetEndpointKind(const Rml::Element& element)
	{
		if (!element.HasAttribute("endpoint") || element.GetAttribute<Rml::String>("endpoint", "").empty())
			return std::nullopt;

		if (element.HasAttribute("endpoint-event"))
			return GetKind(element.GetAttribute<Rml::String>("endpoint-event", ""));

		const Rml::String& tag = element.GetTagName();

		if (tag == "form")
			return EndpointKind::UiSubmit;

		const bool isButton = IsInputOfType(element, "button") || IsInputOfType(element, "submit");

		if ((tag == "input" && !isButton) || tag == "select" || tag == "textarea")
			return EndpointKind::UiChange;

		return EndpointKind::UiClick;
	}

	// the data- attributes which the data bindings of the library don't use
	void AddAttributes(const Rml::Element& element, EndpointEvent& event)
	{
		constexpr std::string_view bindings[] = { "alias", "attr", "attrif", "checked", "class", "event", "for", "if", "model", "rml", "style",
			"text", "value", "visible" };

		for (const auto& [name, value] : element.GetAttributes())
		{
			if (!name.starts_with("data-"))
				continue;

			const std::string_view rest = std::string_view(name).substr(5);

			if (rest.empty() || std::ranges::find(bindings, rest.substr(0, rest.find('-'))) != std::end(bindings))
				continue;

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

			const std::optional<EndpointKind> happened = GetKind(event.GetType());
			Rml::Element* target = event.GetTargetElement();

			for (Rml::Element* element = target; element != nullptr; element = element->GetParentNode())
			{
				if (GetEndpointKind(*element) != happened || element->HasAttribute("disabled"))
					continue;

				EndpointEvent result;
				result.name = element->GetAttribute<Rml::String>("endpoint", "");
				result.kind = *happened;
				AddAttributes(*element, result);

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
		// a drop-down whose value is set by code sends its change twice
		bool IsRepeated(const Rml::Element* element, const EndpointEvent& event) const
		{
			const auto isSame = [](const EndpointNamedValue& a, const EndpointNamedValue& b) { return a.name == b.name && a.value == b.value; };

			for (auto queued = m_impl.endpointEvents.rbegin(); queued != m_impl.endpointEvents.rend(); ++queued)
				if (queued->first == element)
					return std::ranges::equal(queued->second.values, event.values, isSame);

			return false;
		}

	private:
		UiSystem::Impl& m_impl;
	};

	void Collect(const Rml::Element& element, std::vector<UiEndpoint>& result)
	{
		if (const std::optional<EndpointKind> kind = GetEndpointKind(element))
		{
			const Rml::String name = element.GetAttribute<Rml::String>("endpoint", "");
			const Rml::Element* previous = element.GetPreviousSibling();

			// the hidden element of a data-for stays behind its rows, which are counted instead
			if (!element.HasAttribute("data-for") || previous == nullptr || previous->GetAttribute<Rml::String>("endpoint", "") != name)
				result.push_back({ name, *kind, element.GetId() });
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
	for (const char* name : eventNames)
		context->AddEventListener(name, endpointListener.get(), true);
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

		for (const UiEndpoint& endpoint : endpoints)
			declarations.push_back({ endpoint.name, endpoint.kind, document->GetSourceURL() });
	}
}

void UiSystem::ConnectEndpoints(EventHub& events)
{
	THROW_OBJECT_STATE_ERROR_IF("The interface is connected to endpoints already", m_impl->events != nullptr);

	m_impl->events = &events;
	m_impl->endpointSource = events.AddSource([impl = m_impl.get()](std::vector<EndpointDeclaration>& declarations) { impl->DeclareEndpoints(declarations); });
	m_impl->AttachEndpoints();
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
