// what editors need of loaded documents, see UiSource
#include "RmlUiInternal.h"
#include "Macros/ErrorMacros.h"
#include "Ui/UiSource.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/StyleSheetSpecification.h>

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <format>

namespace
{
	size_t GetMarker(const Rml::Element& element)
	{
		const Rml::String value = element.GetAttribute<Rml::String>(UiSource::markerAttribute, "");
		size_t result = UiElement::noSourceNode;
		std::from_chars(value.data(), value.data() + value.size(), result);

		return result;
	}

	Rml::ElementDocument& RequireDocument(const UiElement& element)
	{
		Rml::Element* native = UiRml::Unwrap(element);
		Rml::ElementDocument* document = native != nullptr ? rmlui_dynamic_cast<Rml::ElementDocument*>(native) : nullptr;

		THROW_OBJECT_STATE_ERROR_IF("The element is no document", document == nullptr);

		return *document;
	}

	// what is drawn last is on top: positioned elements over the others, and by z-index
	std::pair<float, bool> GetLayer(Rml::Element& element)
	{
		const auto& computed = element.GetComputedValues();
		const bool isPositioned = computed.position() != Rml::Style::Position::Static;

		return { computed.z_index().type == Rml::Style::ZIndex::Auto ? 0.0f : computed.z_index().value, isPositioned };
	}

	Rml::Element* FindAt(Rml::Element& element, const Rml::Vector2f point)
	{
		if (element.GetDisplay() == Rml::Style::Display::None || element.GetTagName() == "#text")
			return nullptr;

		const bool isWithin = element.IsPointWithinElement(point);
		const auto& computed = element.GetComputedValues();

		// what a box cuts off can't be clicked
		if (!isWithin && (computed.overflow_x() != Rml::Style::Overflow::Visible || computed.overflow_y() != Rml::Style::Overflow::Visible))
			return nullptr;

		std::vector<Rml::Element*> children;

		for (int i = 0; i < element.GetNumChildren(); i++)
			children.push_back(element.GetChild(i));

		std::stable_sort(children.begin(), children.end(), [](Rml::Element* a, Rml::Element* b) { return GetLayer(*a) < GetLayer(*b); });

		for (auto child = children.rbegin(); child != children.rend(); ++child)
			if (Rml::Element* found = FindAt(**child, point))
				return found;

		return isWithin && element.GetComputedValues().visibility() == Rml::Style::Visibility::Visible ? &element : nullptr;
	}

	void FindMarked(Rml::Element& element, size_t node, std::vector<UiElement>& result)
	{
		if (element.GetDisplay() == Rml::Style::Display::None)
			return;

		if (GetMarker(element) == node)
			result.push_back(UiRml::WrapElement(&element));

		for (int i = 0; i < element.GetNumChildren(); i++)
			FindMarked(*element.GetChild(i), node, result);
	}

	// names an element so that it is found again in a changed document: by its id, else by tag and place
	std::string GetKey(const Rml::Element* element)
	{
		std::string key;

		for (; element != nullptr && element->GetParentNode() != nullptr; element = element->GetParentNode())
		{
			if (!element->GetId().empty() && element != element->GetOwnerDocument())
				return "#" + element->GetId() + key;

			if (element == element->GetOwnerDocument())
				break;

			int number = 0;

			for (const Rml::Element* sibling = element->GetPreviousSibling(); sibling != nullptr; sibling = sibling->GetPreviousSibling())
				if (sibling->GetTagName() == element->GetTagName())
					number++;

			key = std::format("/{}[{}]{}", element->GetTagName(), number, key);
		}

		return key;
	}

	struct ViewState
	{
		std::map<std::string, Rml::Vector2f> scrolls;
		std::string focus;
		bool hasFocus = false;
	};

	void CollectScrolls(Rml::Element& element, ViewState& state)
	{
		if (element.GetScrollLeft() != 0.0f || element.GetScrollTop() != 0.0f)
			state.scrolls[GetKey(&element)] = { element.GetScrollLeft(), element.GetScrollTop() };

		for (int i = 0; i < element.GetNumChildren(); i++)
			CollectScrolls(*element.GetChild(i), state);
	}

	void Restore(Rml::Element& element, const ViewState& state)
	{
		const std::string key = GetKey(&element);

		if (const auto scroll = state.scrolls.find(key); scroll != state.scrolls.end())
		{
			element.SetScrollLeft(scroll->second.x);
			element.SetScrollTop(scroll->second.y);
		}

		if (state.hasFocus && key == state.focus)
			element.Focus();

		for (int i = 0; i < element.GetNumChildren(); i++)
			Restore(*element.GetChild(i), state);
	}
}

size_t UiElement::GetSourceNode() const
{
	for (const Rml::Element* element = UiRml::Unwrap(*this); element != nullptr; element = element->GetParentNode())
		if (const size_t node = GetMarker(*element); node != noSourceNode)
			return node;

	return noSourceNode;
}

UiStyleValue UiElement::GetComputedStyle(std::string_view name) const
{
	Rml::Element* element = UiRml::Unwrap(*this);

	THROW_OBJECT_STATE_ERROR_IF("The element of the interface is empty or was removed", element == nullptr);

	const Rml::String key(name);
	UiStyleValue result;

	// of shorthands there is no single value
	if (Rml::StyleSheetSpecification::GetProperty(key) == nullptr)
		return result;

	const Rml::Property* property = element->GetProperty(key);

	if (property == nullptr)
		return result;

	result.value = property->ToString();

	if (property->source != nullptr)
	{
		result.sheet = property->source->path;
		result.line = static_cast<size_t>(std::max(property->source->line_number, 0));
		result.selector = property->source->rule_name;
	}

	if (element->GetLocalProperty(key) == property)
		result.origin = property->source != nullptr ? UiStyleOrigin::Rule : UiStyleOrigin::Inline;
	else
		for (Rml::Element* parent = element->GetParentNode(); parent != nullptr; parent = parent->GetParentNode())
			if (parent->GetLocalProperty(key) == property)
				result.origin = UiStyleOrigin::Inherited;

	return result;
}

UiElement UiDocument::GetElementAt(float x, float y) const
{
	Rml::ElementDocument& document = RequireDocument(*this);
	Rml::Element* found = FindAt(document, { x, y });

	return found != &document ? UiRml::WrapElement(found) : UiElement();
}

std::vector<UiElement> UiDocument::FindBySourceNode(size_t node) const
{
	std::vector<UiElement> result;

	if (node != noSourceNode)
		FindMarked(RequireDocument(*this), node, result);

	return result;
}

std::string UiSystem::Impl::GetContentKey(const std::string& path) const
{
	const std::string found = FindFile(path);
	const std::string& used = found.empty() ? path : found;

	std::error_code error;
	const std::filesystem::path absolute = std::filesystem::absolute(std::filesystem::path(reinterpret_cast<const char8_t*>(used.c_str())), error);
	const std::u8string normal = absolute.lexically_normal().generic_u8string();

	std::string result(reinterpret_cast<const char*>(normal.c_str()), normal.size());

	// names of Windows don't differ by case
	for (char& c : result)
		if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');

	return result;
}

void UiSystem::SetFileContent(const std::string& path, std::string content)
{
	m_impl->fileContents[m_impl->GetContentKey(path)] = std::move(content);
}

void UiSystem::RemoveFileContent(const std::string& path)
{
	m_impl->fileContents.erase(m_impl->GetContentKey(path));
}

UiDocument UiSystem::ReloadDocument(const UiDocument& previous, std::string_view rml, const std::string& sourceName)
{
	m_impl->EnsureContext();

	// the library keeps sheets and templates by their path
	{
		const UiRml::ActiveSystem active(m_impl.get());
		Rml::Factory::ClearStyleSheetCache();
		Rml::Factory::ClearTemplateCache();
	}

	// loaded first: if it fails, the previous one stays
	UiDocument result = LoadDocumentFromMemory(rml, sourceName);

	if (!previous.IsValid())
		return result;

	const UiRml::ActiveSystem active(m_impl.get());

	Rml::ElementDocument& old = RequireDocument(previous);
	Rml::ElementDocument& document = RequireDocument(result);

	ViewState state;
	CollectScrolls(old, state);

	const Rml::Element* focus = m_impl->context->GetFocusElement();

	if (focus != nullptr && focus->GetOwnerDocument() == &old)
	{
		state.focus = GetKey(focus);
		state.hasFocus = true;
	}

	const bool isShown = old.IsVisible();
	const bool isModal = old.IsModal();

	if (const auto handler = m_impl->backHandlers.find(&old); handler != m_impl->backHandlers.end())
	{
		m_impl->backHandlers[&document] = std::move(handler->second);
		m_impl->backHandlers.erase(&old);
	}

	old.Close();

	if (isShown)
		document.Show(isModal ? Rml::ModalFlag::Modal : Rml::ModalFlag::None, Rml::FocusFlag::None);

	// removes the old one and fills the rows of data bindings, so that the scrolled heights are there
	m_impl->context->Update();
	Restore(document, state);
	document.UpdateDocument();

	m_impl->ThrowPendingException();

	return result;
}
