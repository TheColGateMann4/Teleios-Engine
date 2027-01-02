#include "EditorInspectorPanel.h"

#include "Scene/Scene.h"
#include "Scene/Components/IdComponent.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	// a limit which only keeps infinities out isn't one of a control
	std::optional<double> GetBound(const std::optional<double>& limit)
	{
		return limit && std::fabs(*limit) < 1.0e30 ? limit : std::nullopt;
	}

	float GetSpeed(const ComponentAccess::Field& field)
	{
		const std::optional<double> minimum = GetBound(field.minimum);
		const std::optional<double> maximum = GetBound(field.maximum);

		return minimum && maximum && *maximum - *minimum <= 10.0 ? 0.005f : 0.05f;
	}

	template<class T>
	bool DragInteger(ImGuiDataType type, T& value, const ComponentAccess::Field& field)
	{
		T minimum = (std::numeric_limits<T>::min)();
		T maximum = (std::numeric_limits<T>::max)();

		if (const std::optional<double> limit = GetBound(field.minimum))
			minimum = static_cast<T>((std::max)(*limit, static_cast<double>(minimum)));

		if (const std::optional<double> limit = GetBound(field.maximum))
			maximum = static_cast<T>((std::min)(*limit, static_cast<double>(maximum)));

		const bool isLimited = field.minimum || field.maximum;

		return ImGui::DragScalar("##value", type, &value, 0.2f, isLimited ? &minimum : nullptr, isLimited ? &maximum : nullptr, nullptr,
			isLimited ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None);
	}

	// returns true with the new value
	bool DrawInteger(const ComponentAccess::Field& field, DynamicValue& value)
	{
		const auto drag = [&]<class T>(ImGuiDataType type, T)
			{
				T number = value.Get<T>().value_or(T{});

				if (!DragInteger(type, number, field))
					return false;

				value = DynamicValue::Make(number);
				return true;
			};

		switch (value.kind)
		{
			case ValueKind::Int8: return drag(ImGuiDataType_S8, std::int8_t{});
			case ValueKind::UInt8: return drag(ImGuiDataType_U8, std::uint8_t{});
			case ValueKind::Int16: return drag(ImGuiDataType_S16, std::int16_t{});
			case ValueKind::UInt16: return drag(ImGuiDataType_U16, std::uint16_t{});
			case ValueKind::Int32: return drag(ImGuiDataType_S32, std::int32_t{});
			case ValueKind::UInt32: return drag(ImGuiDataType_U32, std::uint32_t{});
			case ValueKind::Int64: return drag(ImGuiDataType_S64, std::int64_t{});
			default: return drag(ImGuiDataType_U64, std::uint64_t{});
		}
	}

	std::string GetEntityLabel(const EditorDocument& document, Entity entity)
	{
		return document.IsListed(entity) ? document.GetScene().GetDisplayName(entity) : "None";
	}

	// false for a folding row which is closed
	bool Row(const char* label, unsigned int depth, bool isFolding)
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();

		const float indent = ImGui::GetStyle().IndentSpacing * static_cast<float>(depth);

		if (depth > 0)
			ImGui::Indent(indent);

		bool isOpen = true;

		if (isFolding)
			isOpen = ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_NoTreePushOnOpen);
		else
			ImGui::TextUnformatted(label);

		if (depth > 0)
			ImGui::Unindent(indent);

		ImGui::TableNextColumn();

		return isOpen;
	}
}

void EditorInspectorPanel::Reset()
{
	m_views.clear();
	m_addable.clear();
	m_revision.reset();
	m_rotations.Clear();
	m_editedKey.clear();
	m_changes.clear();
	m_refusedField.clear();
}

std::uint64_t EditorInspectorPanel::GetMergeKey(const std::string& component, const std::string& path) const
{
	const std::uint64_t field = std::hash<std::string>{}(component + '\n' + path);

	// never 0, which would mean a step of its own
	return (field ^ (m_gesture * 0x9E3779B97F4A7C15ull)) | 1;
}

void EditorInspectorPanel::Change(std::function<void()> change, std::string field)
{
	m_changes.push_back({ std::move(change), std::move(field) });
}

void EditorInspectorPanel::DrawRefusal(const std::string& field)
{
	if (m_refusedField != field)
		return;

	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.35f, 1.0f));
	ImGui::TextWrapped("%s", m_refusal.c_str());
	ImGui::PopStyleColor();
}

void EditorInspectorPanel::Update(const EditorDocument& document)
{
	if (m_revision == document.GetRevision() && m_loadCount == document.GetLoadCount())
		return;

	if (m_loadCount != document.GetLoadCount())
		m_rotations.Clear();

	m_views = InspectSelection(document);
	m_addable = GetAddableComponents(document);
	m_refusedTypes = GetRefusedComponents(document);
	m_revision = document.GetRevision();
	m_loadCount = document.GetLoadCount();
}

void EditorInspectorPanel::Draw(EditorDocument& document, std::span<const AssetInfo> assets)
{
	if (ImGui::Begin(name))
	{
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			m_gesture++;

		Update(document);

		if (m_refusedSelection != document.GetSelection())
			m_refusedField.clear();

		if (document.GetSelectedEntities().empty())
			ImGui::TextDisabled("Nothing is selected");
		else
		{
			DrawName(document);

			if (drawHeader)
				drawHeader();

			for (const EditorComponentView& view : m_views)
				DrawComponent(document, view, assets);

			ImGui::Spacing();
			DrawAdd(document);
		}
	}

	ImGui::End();

	for (const PendingChange& change : m_changes)
	{
		const size_t issues = document.GetIssues().size();

		change.apply();

		if (change.field.empty())
			continue;

		// what the change reported is said where it was typed, until the field takes a value
		if (document.GetIssues().size() > issues)
		{
			m_refusedField = change.field;
			m_refusal = document.GetIssues().back();
			m_refusedSelection = document.GetSelection();
		}
		else if (m_refusedField == change.field)
			m_refusedField.clear();
	}

	m_changes.clear();
}

void EditorInspectorPanel::DrawName(EditorDocument& document)
{
	const std::vector<Entity> entities = document.GetSelectedEntities();

	if (entities.size() > 1)
	{
		ImGui::Text("%zu entities selected", entities.size());
		return;
	}

	const std::uint64_t id = document.GetScene().GetRegistry().Get<IdComponent>(entities.front()).id;
	const std::string key = std::format("name {}", id);

	std::string current = document.GetScene().GetDisplayName(entities.front());
	std::string& text = m_editedKey == key ? m_editedText : current;

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputText("##entityName", &text);

	if (ImGui::IsItemActivated())
	{
		m_editedKey = key;
		m_editedText = current;
	}

	if (ImGui::IsItemDeactivatedAfterEdit())
		Change([&document, id, value = m_editedText]() { document.Rename(id, value); });

	if (ImGui::IsItemDeactivated())
		m_editedKey.clear();
}

void EditorInspectorPanel::DrawComponent(EditorDocument& document, const EditorComponentView& view, std::span<const AssetInfo> assets)
{
	const std::string& component = view.component.name;

	ImGui::PushID(component.c_str());

	const bool canBeRemoved = view.component.isRemovable && view.component.isEditable;

	bool isKept = true;
	const bool isOpen = ImGui::CollapsingHeader(component.c_str(), canBeRemoved ? &isKept : nullptr, ImGuiTreeNodeFlags_DefaultOpen);

	if (!isKept)
		Change([&document, component]() { document.RemoveComponent(component); });

	if (isOpen)
	{
		if (!view.component.isKnown)
			ImGui::TextDisabled("No type: shown as the file has it");

		if (!view.component.isEditable)
			ImGui::TextDisabled("Can't be edited here");

		if (!view.note.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::TextWrapped("%s", view.note.c_str());
			ImGui::PopStyleColor();
		}

		m_lists.clear();

		if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_Resizable))
		{
			ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.45f);
			ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.55f);

			std::optional<unsigned int> closedBelow;

			for (const EditorField& field : view.fields)
			{
				if (closedBelow && field.field.depth > *closedBelow)
					continue;

				closedBelow.reset();

				if (!DrawField(document, component, field, assets))
					closedBelow = field.field.depth;
			}

			ImGui::EndTable();
		}
	}

	ImGui::PopID();
}

bool EditorInspectorPanel::DrawField(EditorDocument& document, const std::string& component, const EditorField& field, std::span<const AssetInfo> assets)
{
	const ComponentAccess::Field& data = field.field;
	const std::string& path = data.path;

	ImGui::PushID(path.c_str());

	const bool isFolding = field.widget == EditorWidget::Group || field.widget == EditorWidget::List;
	const bool isOpen = Row((field.isMixed ? data.name + " *" : data.name).c_str(), data.depth, isFolding);

	if (field.isMixed && ImGui::IsItemHovered())
		ImGui::SetTooltip("The selected entities differ, the first one is shown");

	// elements of a list can be removed
	float removeWidth = 0.0f;

	if (data.name.starts_with('['))
		removeWidth = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;

	ImGui::SetNextItemWidth(-(removeWidth > 0.0f ? removeWidth : FLT_MIN));

	const bool isOwn = drawOwnField && drawOwnField(component, field);

	// its control was drawn above
	if (!isOwn)
	switch (field.widget)
	{
		case EditorWidget::Bool:
		{
			bool value = data.value.integer != 0;

			if (ImGui::Checkbox("##value", &value))
				Change([&document, component, path, value]() { document.SetField(component, path, DynamicValue::Make(value)); }, component + '\n' + path);
			break;
		}

		case EditorWidget::Integer:
		{
			DynamicValue value = data.value;

			if (DrawInteger(data, value))
				Change([&document, component, path, value, key = GetMergeKey(component, path)]() { document.SetField(component, path, value, key); },
					component + '\n' + path);
			break;
		}

		case EditorWidget::Number:
		case EditorWidget::Vector:
		case EditorWidget::Color:
		case EditorWidget::Rotation:
			DrawNumbers(document, component, field);
			break;

		case EditorWidget::Text:
			if (component != "UiDocument" || path != "document")
				DrawText(document, component, field);
			else if (const std::optional<std::string> picked = m_uiScreen.Draw(data.value.text, m_search))
				Change([&document, component, path, value = *picked]() { document.SetField(component, path, DynamicValue::Make(value)); },
					component + '\n' + path);
			break;

		case EditorWidget::Choice:
		{
			if (data.enumValues.empty())
				ImGui::TextUnformatted(data.value.text.c_str());
			else if (ImGui::BeginCombo("##value", data.value.text.c_str()))
			{
				for (const std::string& value : data.enumValues)
					if (ImGui::Selectable(value.c_str(), value == data.value.text))
						Change([&document, component, path, value]() { document.SetField(component, path, DynamicValue::MakeEnum(value)); },
							component + '\n' + path);

				ImGui::EndCombo();
			}
			break;
		}

		case EditorWidget::EntityPicker:
			DrawEntity(document, component, field);
			break;

		case EditorWidget::Asset:
			DrawAsset(document, component, field, assets);
			break;

		case EditorWidget::Matrix:
			ImGui::TextDisabled("Matrix");
			break;

		case EditorWidget::Group:
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("%s", field.summary.c_str());
			ImGui::SameLine(0.0f, 0.0f);
			break;

		case EditorWidget::List:
		{
			m_lists[path] = { field.count, data.minCount, data.maxCount };

			ImGui::Text("%zu elements", field.count);
			ImGui::SameLine();

			// both 0 without a type
			ImGui::BeginDisabled(data.maxCount != 0 && field.count >= data.maxCount);

			if (ImGui::SmallButton("Add"))
				Change([&document, component, path, count = field.count + 1]() { document.SetCount(component, path, count); });

			ImGui::EndDisabled();
			break;
		}
	}

	if (removeWidth > 0.0f && !isOwn)
	{
		const size_t bracket = path.rfind('[');
		const std::string parent = path.substr(0, bracket);
		const auto list = m_lists.find(parent);

		if (list != m_lists.end() && list->second.count > list->second.minCount)
		{
			ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);

			if (ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0.0f)))
			{
				const size_t index = std::stoull(path.substr(bracket + 1));
				Change([&document, component, parent, index]() { document.RemoveElement(component, parent, index); });
			}
		}
	}

	DrawRefusal(component + '\n' + path);

	ImGui::PopID();

	return isOpen;
}

void EditorInspectorPanel::DrawNumbers(EditorDocument& document, const std::string& component, const EditorField& field)
{
	const ComponentAccess::Field& data = field.field;
	const std::string& path = data.path;

	const std::optional<double> minimum = GetBound(data.minimum);
	const std::optional<double> maximum = GetBound(data.maximum);
	const float lowest = minimum ? static_cast<float>(*minimum) : -FLT_MAX / 2.0f;
	const float highest = maximum ? static_cast<float>(*maximum) : FLT_MAX / 2.0f;
	const ImGuiSliderFlags flags = minimum || maximum ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;

	if (data.value.kind == ValueKind::Double)
	{
		double value = data.value.number;

		if (ImGui::DragScalar("##value", ImGuiDataType_Double, &value, GetSpeed(data), minimum ? &*minimum : nullptr, maximum ? &*maximum : nullptr, "%.4g", flags))
			Change([&document, component, path, value, key = GetMergeKey(component, path)]() { document.SetField(component, path, DynamicValue::Make(value), key); },
				component + '\n' + path);

		return;
	}

	if (field.widget == EditorWidget::Rotation && data.value.floats.size() == 4)
	{
		const std::vector<Entity> entities = document.GetSelectedEntities();
		const std::uint64_t id = document.GetScene().GetRegistry().Get<IdComponent>(entities.front()).id;

		DirectX::XMFLOAT3 degrees = m_rotations.Show(id, { data.value.floats[0], data.value.floats[1], data.value.floats[2], data.value.floats[3] });

		if (ImGui::DragFloat3("##value", &degrees.x, 0.5f, 0.0f, 0.0f, "%.1f"))
		{
			const DirectX::XMFLOAT4 rotation = m_rotations.Enter(id, degrees);

			Change([&document, component, path, rotation, key = GetMergeKey(component, path)]()
				{ document.SetField(component, path, DynamicValue::Make(rotation), key); }, component + '\n' + path);
		}

		return;
	}

	std::vector<float> values = data.value.floats;

	if (values.empty() || values.size() > 4)
		return;

	bool isChanged = false;

	if (field.widget == EditorWidget::Color)
	{
		const ImGuiColorEditFlags colorFlags = ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR;

		isChanged = values.size() == 3 ? ImGui::ColorEdit3("##value", values.data(), colorFlags) : ImGui::ColorEdit4("##value", values.data(), colorFlags);
	}
	else
		isChanged = ImGui::DragScalarN("##value", ImGuiDataType_Float, values.data(), static_cast<int>(values.size()), GetSpeed(data),
			minimum || maximum ? &lowest : nullptr, minimum || maximum ? &highest : nullptr, "%.3f", flags);

	if (!isChanged)
		return;

	const std::uint64_t key = GetMergeKey(component, path);

	if (data.value.kind == ValueKind::Float)
	{
		Change([&document, component, path, value = values.front(), key]() { document.SetField(component, path, DynamicValue::Make(value), key); },
			component + '\n' + path);
		return;
	}

	// only what was changed, so that several entities keep their other numbers
	unsigned int mask = 0;

	for (size_t i = 0; i < values.size(); i++)
		if (values[i] != data.value.floats[i])
			mask |= 1u << i;

	Change([&document, component, path, values, mask, key]() { document.SetChannels(component, path, values, mask, key); }, component + '\n' + path);
}

void EditorInspectorPanel::DrawText(EditorDocument& document, const std::string& component, const EditorField& field)
{
	const std::string& path = field.field.path;
	const std::string key = component + '\n' + path;

	std::string current = field.field.value.text;
	std::string& text = m_editedKey == key ? m_editedText : current;

	ImGui::InputText("##value", &text);

	if (ImGui::IsItemActivated())
	{
		m_editedKey = key;
		m_editedText = current;
	}

	if (ImGui::IsItemDeactivatedAfterEdit())
		Change([&document, component, path, value = m_editedText]() { document.SetField(component, path, DynamicValue::Make(value)); },
			component + '\n' + path);

	if (ImGui::IsItemDeactivated())
		m_editedKey.clear();
}

void EditorInspectorPanel::DrawEntity(EditorDocument& document, const std::string& component, const EditorField& field)
{
	const std::string& path = field.field.path;

	if (!ImGui::BeginCombo("##value", GetEntityLabel(document, field.field.value.entity).c_str(), ImGuiComboFlags_HeightLarge))
		return;

	if (ImGui::IsWindowAppearing())
	{
		m_search.clear();
		ImGui::SetKeyboardFocusHere();
	}

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##search", "Search", &m_search);

	if (ImGui::Selectable("None"))
		Change([&document, component, path]() { document.SetField(component, path, DynamicValue::Make(Entity())); });

	// only while the list is open
	std::vector<Entity> entities;
	const Scene& scene = document.GetScene();

	scene.GetRegistry().ForEach<IdComponent>([&](Entity entity, const IdComponent&)
		{
			if (document.IsListed(entity) && (m_search.empty() || ContainsText(scene.GetDisplayName(entity), m_search)))
				entities.push_back(entity);
		});

	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(entities.size()));

	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const Entity entity = entities[static_cast<size_t>(i)];

			ImGui::PushID(static_cast<int>(entity.GetHandle()));

			if (ImGui::Selectable(scene.GetDisplayName(entity).c_str(), entity == field.field.value.entity))
				Change([&document, component, path, entity]() { document.SetField(component, path, DynamicValue::Make(entity)); });

			ImGui::PopID();
		}

	ImGui::EndCombo();
}

void EditorInspectorPanel::DrawAsset(EditorDocument& document, const std::string& component, const EditorField& field, std::span<const AssetInfo> assets)
{
	// the id finds the asset, the path of a string field is the reference itself
	std::string current = "None";
	std::uint64_t currentId = 0;

	if (!field.assetId.empty())
	{
		if (const DynamicValue* id = field.field.value.object.Find("id"))
			currentId = id->integer;

		if (currentId != 0)
		{
			const auto found = std::ranges::find(assets, AssetId(currentId), &AssetInfo::id);
			current = found != assets.end() ? found->path : std::format("Missing asset {}", AssetId(currentId).ToString());
		}
	}
	else if (!field.field.value.text.empty())
		current = field.field.value.text;

	if (!ImGui::BeginCombo("##value", current.c_str(), ImGuiComboFlags_HeightLarge))
		return;

	if (ImGui::IsWindowAppearing())
	{
		m_search.clear();
		ImGui::SetKeyboardFocusHere();
	}

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##search", "Search", &m_search);

	const auto pick = [&](std::uint64_t id, const std::string& path)
		{
			Change([&document, component, idPath = field.assetId, pathPath = field.assetPath, id, path]()
				{ document.SetAsset(component, idPath, pathPath, id, path); }, component + '\n' + field.field.path);
		};

	if (ImGui::Selectable("None"))
		pick(0, {});

	for (const AssetInfo& asset : assets)
	{
		if (asset.type != *field.assetType || (!m_search.empty() && !ContainsText(asset.path, m_search)))
			continue;

		ImGui::PushID(static_cast<int>(asset.id.GetValue()));

		if (ImGui::Selectable(asset.path.c_str(), asset.id.GetValue() == currentId || asset.path == current))
			pick(asset.id.GetValue(), asset.path);

		ImGui::PopID();
	}

	ImGui::EndCombo();
}

void EditorInspectorPanel::DrawAdd(EditorDocument& document)
{
	if (ImGui::Button("Add component", ImVec2(-FLT_MIN, 0.0f)))
	{
		m_search.clear();
		ImGui::OpenPopup("addComponent");
	}

	if (!ImGui::BeginPopup("addComponent"))
		return;

	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();

	ImGui::InputTextWithHint("##search", "Search", &m_search);

	for (const std::string& component : m_addable)
		if ((m_search.empty() || ContainsText(component, m_search)) && ImGui::Selectable(component.c_str()))
			Change([&document, component]() { document.AddComponent(component); });

	// what can't be added, with why
	for (const ComponentAccess::Refused& refused : m_refusedTypes)
		if (m_search.empty() || ContainsText(refused.name, m_search))
		{
			ImGui::BeginDisabled();
			ImGui::Selectable(refused.name.c_str());
			ImGui::EndDisabled();

			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
				ImGui::SetTooltip("%s", refused.problem.c_str());
		}

	ImGui::EndPopup();
}
