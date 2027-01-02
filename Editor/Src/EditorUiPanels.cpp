// the tree and the inspector of EditorUiWorkspace
#include "EditorUiWorkspace.h"

#include <imgui.h>
#include <imgui_internal.h> // whether a field was active in the last frame
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>

using EditorUiEditing::Kind;
using EditorUiEditing::StyleTarget;

// a style property which the inspector offers
struct EditorUiProperty
{
	enum class Type
	{
		Length,
		Color,
		Choice,
		Text,
		Image
	};

	const char* group;
	const char* name;
	const char* computed; // read instead of the name, which of shorthands has no value
	Type type;
	const char* choices = ""; // with spaces between
};

namespace
{
	constexpr size_t none = UiSource::none;
	using Type = EditorUiProperty::Type;

	constexpr EditorUiProperty properties[] =
	{
		{ "Layout", "display", "display", Type::Choice, "block inline-block inline flex none" },
		{ "Layout", "position", "position", Type::Choice, "static relative absolute fixed" },
		{ "Layout", "left", "left", Type::Length },
		{ "Layout", "top", "top", Type::Length },
		{ "Layout", "right", "right", Type::Length },
		{ "Layout", "bottom", "bottom", Type::Length },
		{ "Layout", "width", "width", Type::Length },
		{ "Layout", "height", "height", Type::Length },
		{ "Layout", "flex-direction", "flex-direction", Type::Choice, "row row-reverse column column-reverse" },
		{ "Layout", "justify-content", "justify-content", Type::Choice, "flex-start center flex-end space-between space-around space-evenly" },
		{ "Layout", "align-items", "align-items", Type::Choice, "stretch flex-start center flex-end baseline" },
		{ "Spacing", "margin-top", "margin-top", Type::Length },
		{ "Spacing", "margin-right", "margin-right", Type::Length },
		{ "Spacing", "margin-bottom", "margin-bottom", Type::Length },
		{ "Spacing", "margin-left", "margin-left", Type::Length },
		{ "Spacing", "padding-top", "padding-top", Type::Length },
		{ "Spacing", "padding-right", "padding-right", Type::Length },
		{ "Spacing", "padding-bottom", "padding-bottom", Type::Length },
		{ "Spacing", "padding-left", "padding-left", Type::Length },
		{ "Text", "color", "color", Type::Color },
		{ "Text", "font-family", "font-family", Type::Text },
		{ "Text", "font-size", "font-size", Type::Length },
		{ "Text", "font-weight", "font-weight", Type::Choice, "normal bold" },
		{ "Text", "font-style", "font-style", Type::Choice, "normal italic" },
		{ "Text", "text-align", "text-align", Type::Choice, "left center right justify" },
		{ "Box", "background-color", "background-color", Type::Color },
		{ "Box", "decorator", "decorator", Type::Image },
		{ "Box", "border-width", "border-top-width", Type::Length },
		{ "Box", "border-color", "border-top-color", Type::Color },
		{ "Box", "border-radius", "border-top-left-radius", Type::Length },
		{ "Box", "opacity", "opacity", Type::Text }
	};

	std::string GetValueOf(const UiSource& source, size_t element, std::string_view name)
	{
		const UiSourceAttribute* attribute = source.FindAttribute(element, name);

		return attribute != nullptr ? attribute->value : std::string();
	}

	std::optional<std::string> FindDeclaration(const std::vector<UiStyleDeclaration>& declarations, std::string_view name)
	{
		for (auto declaration = declarations.rbegin(); declaration != declarations.rend(); ++declaration)
			if (declaration->name == name)
				return declaration->value;

		return std::nullopt;
	}

	void Warn(const std::string& text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.2f, 1.0f));
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopStyleColor();
	}
}

void EditorUiWorkspace::CommitText(const char* label, const std::string& current, std::function<void(const std::string&)> apply,
	const char* hint, bool isMultiline)
{
	const ImGuiID id = ImGui::GetID(label);
	std::string& buffer = m_texts[id];

	// what is typed stays until the field is left, also in the frame which tells that it was
	if (ImGui::GetActiveID() != id && ImGui::GetCurrentContext()->ActiveIdPreviousFrame != id)
		buffer = current;

	if (isMultiline)
		ImGui::InputTextMultiline(label, &buffer, ImVec2(-1.0f, ImGui::GetTextLineHeight() * 3.5f), ImGuiInputTextFlags_CtrlEnterForNewLine);
	else
		ImGui::InputTextWithHint(label, hint != nullptr ? hint : "", &buffer);

	if (ImGui::IsItemActive())
	{
		// another field was left for this one before it was drawn again
		if (m_typed && m_typed->id != id && !m_typed->isDrawn)
			CommitGoneField();

		m_typed = Typed{ id, buffer, current, std::move(apply), m_document.GetRevision(), true };
		return;
	}

	if (m_typed && m_typed->id == id)
		m_typed.reset();

	if (ImGui::IsItemDeactivatedAfterEdit() && buffer != current)
		Later([apply = std::move(apply), value = buffer]() { apply(value); });
}

void EditorUiWorkspace::CommitGoneField()
{
	if (!m_typed)
		return;

	if (m_typed->isDrawn)
	{
		m_typed->isDrawn = false;
		return;
	}

	// not for another document, or one which changed meanwhile
	if (m_typed->text != m_typed->original && m_typed->revision == m_document.GetRevision())
		Later([apply = m_typed->apply, value = m_typed->text]() { apply(value); });

	m_typed.reset();
}

bool EditorUiWorkspace::DrawTexturePicker(const char* name, const std::vector<AssetInfo>& assets, std::string& path)
{
	bool isChosen = false;

	if (ImGui::SmallButton(name))
	{
		m_pickerSearch.clear();
		ImGui::OpenPopup(name);
	}

	if (!ImGui::BeginPopup(name))
		return false;

	ImGui::InputTextWithHint("##search", "Search", &m_pickerSearch);

	if (ImGui::BeginChild("textures", ImVec2(420.0f, 300.0f)))
		for (const AssetInfo& asset : assets)
			if (asset.type == AssetType::Texture && asset.path.find(m_pickerSearch) != std::string::npos && ImGui::Selectable(asset.path.c_str()))
			{
				path = asset.path;
				isChosen = true;
			}

	ImGui::EndChild();

	if (isChosen)
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();

	return isChosen;
}

void EditorUiWorkspace::DrawTree()
{
	if (!ImGui::Begin(treeName))
	{
		ImGui::End();
		return;
	}

	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##search", "Search", &m_search);

	const UiSource& source = m_document.GetSource();
	const size_t selected = m_document.GetSelected();

	if (!source.IsComplete())
		Warn("The markup is damaged: tags or brackets don't match");

	// what is selected in the picture is seen in the tree
	if (m_scrollsTree && selected != none)
		for (size_t parent = source.GetElements()[selected].parent; parent != none; parent = source.GetElements()[parent].parent)
			m_collapsed.erase(source.GetPath(parent));

	for (const EditorUiEditing::Row& row : EditorUiEditing::GetRows(source, m_search, m_collapsed))
	{
		ImGui::PushID(static_cast<int>(row.element));

		const float indent = static_cast<float>(row.depth) * 14.0f + 1.0f;
		ImGui::Indent(indent);

		const float arrow = ImGui::GetFrameHeight();

		// a search shows everything which matches
		if (row.hasChildren && m_search.empty())
		{
			const std::string path = source.GetPath(row.element);
			const bool isCollapsed = m_collapsed.contains(path);

			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

			if (ImGui::ArrowButtonEx("##open", isCollapsed ? ImGuiDir_Right : ImGuiDir_Down, ImVec2(arrow, ImGui::GetTextLineHeight())))
				Later([this, path, isCollapsed]()
					{
						if (isCollapsed)
							m_collapsed.erase(path);
						else
							m_collapsed.insert(path);
					});

			ImGui::PopStyleColor();
		}
		else
			ImGui::Dummy(ImVec2(arrow, ImGui::GetTextLineHeight()));

		ImGui::SameLine();

		if (ImGui::Selectable(row.label.c_str(), row.element == selected))
			Later([this, element = row.element]() { m_document.Select(element); });

		if (row.element == selected && m_scrollsTree)
		{
			ImGui::SetScrollHereY();
			m_scrollsTree = false;
		}

		if (EditorUiEditing::IsMovable(source, row.element) && ImGui::BeginDragDropSource())
		{
			ImGui::SetDragDropPayload("uiElement", &row.element, sizeof(row.element));
			ImGui::TextUnformatted(row.label.c_str());
			ImGui::EndDragDropSource();
		}

		if (ImGui::BeginDragDropTarget())
		{
			const float top = ImGui::GetItemRectMin().y;
			const float height = ImGui::GetItemRectMax().y - top;
			const float place = (ImGui::GetMousePos().y - top) / (std::max)(height, 1.0f);

			const bool isInto = EditorUiEditing::IsContainer(source, row.element);
			// before, into or behind the row
			const int part = !EditorUiEditing::IsMovable(source, row.element) ? 0 : isInto ? place < 0.3f ? -1 : place > 0.7f ? 1 : 0 : place < 0.5f ? -1 : 1;

			const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("uiElement",
				ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);

			if (payload != nullptr)
			{
				const ImVec2 min = ImGui::GetItemRectMin();
				const ImVec2 max = ImGui::GetItemRectMax();
				const ImU32 color = IM_COL32(60, 230, 255, 255);

				if (part == 0)
					ImGui::GetWindowDrawList()->AddRect(min, max, color);
				else
					ImGui::GetWindowDrawList()->AddLine({ min.x, part < 0 ? min.y : max.y }, { max.x, part < 0 ? min.y : max.y }, color, 2.0f);
			}

			if (payload != nullptr && payload->IsDelivery())
			{
				const size_t moved = *static_cast<const size_t*>(payload->Data);

				if (moved != row.element)
					Later([this, moved, target = row.element, part]()
						{
							const UiSource& current = m_document.GetSource();

							if (part == 0)
							{
								EditorUiEditing::Move(m_document, moved, target, static_cast<size_t>(-1));
								return;
							}

							const size_t parent = current.GetElements()[target].parent;
							std::vector<size_t> children = EditorUiEditing::GetChildren(current, parent);
							std::erase(children, moved);
							const size_t index = static_cast<size_t>(std::ranges::find(children, target) - children.begin());

							EditorUiEditing::Move(m_document, moved, parent, index + (part > 0 ? 1 : 0));
						});
			}

			ImGui::EndDragDropTarget();
		}

		if (ImGui::BeginPopupContextItem("menu"))
		{
			DrawElementMenu(row.element);
			ImGui::EndPopup();
		}

		ImGui::Unindent(indent);
		ImGui::PopID();
	}

	ImGui::End();
}

void EditorUiWorkspace::DrawInspector(const std::vector<AssetInfo>& assets)
{
	if (!ImGui::Begin(inspectorName))
	{
		ImGui::End();
		return;
	}

	const size_t selected = m_document.GetSelected();

	if (selected != m_shownSelection)
	{
		m_shownSelection = selected;
		m_target.reset();
	}

	if (selected == none)
		ImGui::TextDisabled("Click an element in the picture or in the tree");
	else
	{
		ImGui::PushID(m_document.GetSource().GetPath(selected).c_str());

		ImGui::Text("<%s>", m_document.GetSource().GetElements()[selected].tag.c_str());

		for (const std::string& warning : EditorUiEditing::GetWarnings(m_document.GetSource(), selected))
			Warn(warning);

		DrawIdentity(selected, assets);
		DrawEndpoint(selected);
		DrawStyles(selected, assets);

		ImGui::PopID();
	}

	ImGui::End();
}

void EditorUiWorkspace::DrawIdentity(size_t element, const std::vector<AssetInfo>& assets)
{
	const UiSource& source = m_document.GetSource();
	const UiSourceElement& target = source.GetElements()[element];

	if (EditorUiEditing::GetChildren(source, element).empty() && target.tag != "img" && target.tag != "input" && target.isClosed)
	{
		ImGui::SeparatorText("Text");

		CommitText("##text", source.GetElementText(element),
			[this, element](const std::string& text) { EditorUiEditing::SetText(m_document, element, text); }, nullptr, true);
	}

	ImGui::SeparatorText("Id and classes");

	CommitText("id", GetValueOf(source, element, "id"),
		[this, element](const std::string& id) { EditorUiEditing::SetAttribute(m_document, element, "id", id); }, "none");

	for (const std::string& name : EditorUiEditing::GetClasses(source, element))
	{
		if (ImGui::SmallButton(std::format("{}  x", name).c_str()))
			Later([this, element, name]() { EditorUiEditing::SetClass(m_document, element, name, false); });

		ImGui::SameLine();
	}

	ImGui::NewLine();

	if (ImGui::BeginCombo("add class", "choose or type", ImGuiComboFlags_HeightLarge))
	{
		ImGui::InputTextWithHint("##new", "New class, Enter", &m_newClass);

		if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Enter) && !m_newClass.empty())
		{
			Later([this, element, name = m_newClass]() { EditorUiEditing::SetClass(m_document, element, name, true); });
			m_newClass.clear();
			ImGui::CloseCurrentPopup();
		}

		for (const std::string& name : EditorUiEditing::GetSheetClasses(m_document))
			if (ImGui::Selectable(name.c_str()))
				Later([this, element, name]() { EditorUiEditing::SetClass(m_document, element, name, true); });

		ImGui::EndCombo();
	}

	ImGui::SeparatorText("Attributes");

	for (const UiSourceAttribute& attribute : target.attributes)
	{
		const bool isOfEndpoint = attribute.name == "endpoint" || attribute.name == "endpoint-event"
			|| (attribute.name.starts_with("data-") && !UiSource::IsBindingAttribute(attribute.name));

		if (attribute.name == "id" || attribute.name == "class" || attribute.name == "style" || isOfEndpoint)
			continue;

		ImGui::PushID(attribute.name.c_str());

		if (ImGui::SmallButton("x"))
			Later([this, element, name = attribute.name]() { EditorUiEditing::SetAttribute(m_document, element, name, ""); });

		ImGui::SameLine();
		// room for names such as data-event-click
		ImGui::SetNextItemWidth(-130.0f);

		// an empty field keeps the attribute, the button removes it
		CommitText(attribute.name.c_str(), attribute.value, [this, element, name = attribute.name](const std::string& value)
			{
				if (!value.empty())
					EditorUiEditing::SetAttribute(m_document, element, name, value);
			});

		if (UiSource::IsBindingAttribute(attribute.name))
			ImGui::TextDisabled("   bound to the game");

		ImGui::PopID();
	}

	if (target.tag == "img")
	{
		std::string path;

		if (DrawTexturePicker("Choose image", assets, path))
			Later([this, element, path]() { EditorUiEditing::SetAttribute(m_document, element, "src", path); });
	}

	ImGui::SetNextItemWidth(120.0f);
	ImGui::InputTextWithHint("##attribute", "attribute", &m_newAttribute);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(120.0f);
	ImGui::InputTextWithHint("##value", "value", &m_newValue);
	ImGui::SameLine();

	if (ImGui::SmallButton("Add") && !m_newAttribute.empty() && !m_newValue.empty())
	{
		Later([this, element, name = m_newAttribute, value = m_newValue]() { EditorUiEditing::SetAttribute(m_document, element, name, value); });
		m_newAttribute.clear();
		m_newValue.clear();
	}
}

void EditorUiWorkspace::DrawEndpoint(size_t element)
{
	if (!ImGui::CollapsingHeader("Endpoint", ImGuiTreeNodeFlags_DefaultOpen))
		return;

	const UiSource& source = m_document.GetSource();
	const std::string name = GetValueOf(source, element, "endpoint");
	const std::string event = GetValueOf(source, element, "endpoint-event");
	CommitText("name##endpoint", name,
		[this, element, event](const std::string& value) { EditorUiEditing::SetEndpoint(m_document, element, value, event); },
		"none, such as menu/start");

	if (name.empty())
		return;

	ImGui::TextDisabled("Events");

	const UiSourceElement& data = source.GetElements()[element];
	const UiSourceAttribute* type = source.FindAttribute(element, "type");
	const std::vector<EndpointKind> kinds = UiSource::GetEndpointKinds(data.tag,
		type != nullptr ? std::string_view(type->value) : std::string_view(), source.FindAttribute(element, "endpoint-event") ? &event : nullptr);

	const auto set = [this, element, name](std::string value)
		{
			Later([this, element, name, value = std::move(value)]() { EditorUiEditing::SetEndpoint(m_document, element, name, value); });
		};

	bool isByKind = source.FindAttribute(element, "endpoint-event") == nullptr;

	if (ImGui::Checkbox("by the kind of element", &isByKind))
		set(isByKind ? std::string() : EditorUiEditing::ToggleEndpointEvent(source, element, ""));

	int column = 0;

	for (const UiEndpointEvent& known : UiSource::GetEndpointEvents())
	{
		if (known.isOfDocument && data.tag != "body")
			continue;

		if (column++ % 3 != 0)
			ImGui::SameLine(static_cast<float>((column - 1) % 3) * ImGui::GetFontSize() * 6.0f);

		bool isOn = std::ranges::contains(kinds, known.kind);

		if (ImGui::Checkbox(known.name, &isOn))
			set(EditorUiEditing::ToggleEndpointEvent(source, element, known.name));
	}

	ImGui::TextDisabled("Values which the event carries");

	for (const UiSourceAttribute& attribute : source.GetElements()[element].attributes)
	{
		if (!attribute.name.starts_with("data-") || UiSource::IsBindingAttribute(attribute.name))
			continue;

		const std::string key = attribute.name.substr(5);
		ImGui::PushID(key.c_str());

		if (ImGui::SmallButton("x"))
			Later([this, element, key]() { EditorUiEditing::SetEndpointValue(m_document, element, key, ""); });

		ImGui::SameLine();

		CommitText(key.c_str(), attribute.value, [this, element, key](const std::string& value)
			{
				if (!value.empty())
					EditorUiEditing::SetEndpointValue(m_document, element, key, value);
			});

		ImGui::PopID();
	}

	CommitText("new value", "", [this, element](const std::string& text)
		{
			if (const size_t equals = text.find('='); equals != std::string::npos && equals + 1 < text.size())
				EditorUiEditing::SetEndpointValue(m_document, element, text.substr(0, equals), text.substr(equals + 1));
		}, "name=value");
}

void EditorUiWorkspace::DrawRuleList(size_t element)
{
	const std::vector<EditorUiPreview::RuleUse> rules = m_preview.GetRules(m_document, element);

	const auto isTarget = [this](const EditorUiPreview::RuleUse& use)
		{
			return m_target && m_target->sheet == use.target.sheet && m_target->rule == use.target.rule;
		};

	const auto describe = [](const EditorUiPreview::RuleUse& use)
		{
			return std::format("{}  ({}, {} element{})", use.selector, use.label, use.count, use.count == 1 ? "" : "s");
		};

	std::string shown = "the element itself (style attribute)";

	for (const EditorUiPreview::RuleUse& use : rules)
		if (isTarget(use))
			shown = describe(use);

	ImGui::TextUnformatted("Changes go to");
	ImGui::SetNextItemWidth(-1.0f);

	if (ImGui::BeginCombo("##target", shown.c_str(), ImGuiComboFlags_HeightLarge))
	{
		if (ImGui::Selectable("the element itself (style attribute)", !m_target))
			m_target.reset();

		for (const EditorUiPreview::RuleUse& use : rules)
			if (ImGui::Selectable(describe(use).c_str(), isTarget(use)))
				m_target = use.target;

		ImGui::EndCombo();
	}

	// a new rule for the id or the first class
	const UiSource& source = m_document.GetSource();
	const std::string id = GetValueOf(source, element, "id");
	const std::vector<std::string> classes = EditorUiEditing::GetClasses(source, element);
	const std::string selector = !id.empty() ? "#" + id : !classes.empty() ? "." + classes.front() : std::string();

	if (!selector.empty() && ImGui::SmallButton(std::format("New rule {}", selector).c_str()))
		ImGui::OpenPopup("newRule");

	if (ImGui::BeginPopup("newRule"))
	{
		const std::vector<EditorUiDocument::Sheet> sheets = m_document.GetSheets();

		for (size_t i = 0; i < sheets.size(); i++)
			if (ImGui::MenuItem(std::format("in {}", sheets[i].label).c_str()))
				Later([this, i, selector]() { m_target = EditorUiEditing::AddRule(m_document, i, selector); });

		ImGui::EndPopup();
	}
}

void EditorUiWorkspace::DrawProperty(size_t element, const EditorUiProperty& property, const std::vector<AssetInfo>& assets)
{
	const UiElement live = m_preview.FindElement(element);
	const UiStyleValue computed = live.IsValid() ? live.GetComputedStyle(property.computed) : UiStyleValue();

	// what the target declares, else what applies
	std::vector<UiStyleDeclaration> declarations = m_document.GetSource().GetStyleProperties(element);

	if (m_target)
	{
		declarations.clear();
		const std::vector<EditorUiDocument::Sheet> sheets = m_document.GetSheets();

		if (m_target->sheet < sheets.size())
		{
			const UiStyleSource styles = m_document.GetStyles(sheets[m_target->sheet]);

			if (const size_t rule = styles.FindByPath(m_target->rule); rule != UiStyleSource::none)
				declarations = styles.GetRules()[rule].declarations;
		}
	}

	const std::optional<std::string> declared = FindDeclaration(declarations, property.name);
	const std::string current = declared ? *declared : computed.value;

	const auto apply = [this, element, name = std::string(property.name)](const std::string& value, std::uint64_t mergeKey)
		{
			Later([this, element, name, value, mergeKey, target = m_target.value_or(StyleTarget())]()
				{
					EditorUiEditing::SetStyle(m_document, element, target, name, value, mergeKey);
				});
		};

	ImGui::PushID(property.name);
	ImGui::TableNextRow();
	ImGui::TableNextColumn();

	if (declared)
		ImGui::TextUnformatted(property.name);
	else
		ImGui::TextDisabled("%s", property.name);

	ImGui::TableNextColumn();

	// what is typed is applied also when the field goes away, so it is no change for later
	const auto typed = [this, element, name = std::string(property.name), target = m_target.value_or(StyleTarget())](const std::string& value)
		{
			EditorUiEditing::SetStyle(m_document, element, target, name, value);
		};

	const std::optional<EditorUiValues::Length> length = property.type == Type::Length ? EditorUiValues::ParseLength(current) : std::nullopt;

	if (length)
	{
		EditorUiValues::Length changed = *length;

		ImGui::SetNextItemWidth(52.0f);
		const bool isDragged = ImGui::DragFloat("##number", &changed.value, changed.unit == "%" ? 0.2f : 1.0f, 0.0f, 0.0f, "%.5g");

		// one step of the history for one drag
		if (ImGui::IsItemActivated())
			m_mergeKey++;

		if (isDragged)
			apply(EditorUiValues::Format(changed), m_mergeKey);

		ImGui::SameLine();
		ImGui::SetNextItemWidth(48.0f);

		if (ImGui::BeginCombo("##unit", changed.unit.c_str()))
		{
			for (const char* unit : { "dp", "px", "%", "vw", "vh", "em" })
				if (ImGui::Selectable(unit, changed.unit == unit))
					apply(EditorUiValues::Format({ changed.value, unit }), 0);

			ImGui::EndCombo();
		}

		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1.0f);
		CommitText("##text", current, typed);
	}
	else if (property.type == Type::Choice)
	{
		ImGui::SetNextItemWidth(-1.0f);

		if (ImGui::BeginCombo("##choice", current.c_str()))
		{
			std::string_view choices = property.choices;

			while (!choices.empty())
			{
				const size_t space = choices.find(' ');
				const std::string choice(choices.substr(0, space));

				if (ImGui::Selectable(choice.c_str(), current == choice))
					apply(choice, 0);

				choices = space == std::string_view::npos ? std::string_view() : choices.substr(space + 1);
			}

			ImGui::EndCombo();
		}
	}
	else
	{
		if (property.type == Type::Color)
		{
			std::array<float, 4> color = EditorUiValues::ParseColor(current).value_or(std::array<float, 4>{});

			const bool isPicked = ImGui::ColorEdit4("##color", color.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf
				| ImGuiColorEditFlags_AlphaBar);

			if (ImGui::IsItemActivated())
				m_mergeKey++;

			if (isPicked)
				apply(EditorUiValues::FormatColor(color), m_mergeKey);

			ImGui::SameLine();
		}
		else if (property.type == Type::Image)
		{
			std::string path;

			if (DrawTexturePicker("Image", assets, path))
				apply(std::format("image({})", path.find(' ') == std::string::npos ? path : "\"" + path + "\""), 0);

			ImGui::SameLine();
		}

		ImGui::SetNextItemWidth(-1.0f);
		CommitText("##text", current, typed);
	}

	ImGui::TableNextColumn();

	if (declared && ImGui::SmallButton("x"))
		apply("", 0);

	if (declared)
		ImGui::SameLine();

	if (computed.origin == UiStyleOrigin::Rule)
	{
		if (ImGui::SmallButton(computed.selector.empty() ? "rule" : computed.selector.c_str()))
			if (const std::optional<StyleTarget> rule = m_preview.FindRule(m_document, computed))
				m_target = rule;

		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s:%zu\nClick to change the rule", computed.sheet.c_str(), computed.line);
	}
	else if (computed.origin == UiStyleOrigin::Inline)
	{
		if (m_target)
			ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f), "the element's own wins");
		else
			ImGui::TextDisabled("element");
	}
	else if (computed.origin == UiStyleOrigin::Inherited)
		ImGui::TextDisabled("inherited");

	ImGui::PopID();
}

void EditorUiWorkspace::DrawStyles(size_t element, const std::vector<AssetInfo>& assets)
{
	if (!ImGui::CollapsingHeader("Styles", ImGuiTreeNodeFlags_DefaultOpen))
		return;

	DrawRuleList(element);

	if (!m_preview.FindElement(element).IsValid())
		ImGui::TextDisabled("Not shown now, so only what is declared is listed");

	const char* group = "";
	bool isOpen = false;
	bool isTable = false;

	for (const EditorUiProperty& property : properties)
	{
		if (std::string_view(group) != property.group)
		{
			if (isTable)
				ImGui::EndTable();

			group = property.group;
			// without a push, the table would be between it and its pop
			isOpen = ImGui::TreeNodeEx(group, ImGuiTreeNodeFlags_NoTreePushOnOpen
				| (std::string_view(group) == "Spacing" ? 0 : ImGuiTreeNodeFlags_DefaultOpen));
			isTable = isOpen && ImGui::BeginTable(group, 3, ImGuiTableFlags_SizingStretchProp);

			if (isTable)
			{
				ImGui::TableSetupColumn("name", 0, 2.7f);
				ImGui::TableSetupColumn("value", 0, 4.0f);
				ImGui::TableSetupColumn("origin", 0, 2.0f);
			}
		}

		if (isTable)
			DrawProperty(element, property, assets);
	}

	if (isTable)
		ImGui::EndTable();

	// everything which the target declares, also what the list above doesn't offer
	if (!ImGui::TreeNode("All declarations"))
		return;

	std::vector<UiStyleDeclaration> declarations = m_document.GetSource().GetStyleProperties(element);

	if (m_target)
	{
		const std::vector<EditorUiDocument::Sheet> sheets = m_document.GetSheets();
		declarations.clear();

		if (m_target->sheet < sheets.size())
		{
			const UiStyleSource styles = m_document.GetStyles(sheets[m_target->sheet]);

			if (const size_t rule = styles.FindByPath(m_target->rule); rule != UiStyleSource::none)
				declarations = styles.GetRules()[rule].declarations;
		}
	}

	const auto set = [this, element, target = m_target.value_or(StyleTarget())](const std::string& name, const std::string& value)
		{
			EditorUiEditing::SetStyle(m_document, element, target, name, value);
		};

	for (const UiStyleDeclaration& declaration : declarations)
	{
		ImGui::PushID(declaration.name.c_str());

		if (ImGui::SmallButton("x"))
			Later([set, name = declaration.name]() { set(name, ""); });

		ImGui::SameLine();

		CommitText(declaration.name.c_str(), declaration.value, [set, name = declaration.name](const std::string& value) { set(name, value); });

		ImGui::PopID();
	}

	CommitText("add", "", [set](const std::string& text)
		{
			const size_t colon = text.find(':');
			const size_t value = colon != std::string::npos ? text.find_first_not_of(' ', colon + 1) : std::string::npos;

			if (value != std::string::npos)
				set(text.substr(0, colon), text.substr(value));
		}, "name: value");

	ImGui::TreePop();
}
