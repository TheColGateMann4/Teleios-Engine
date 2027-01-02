#include "EditorSettingsPanel.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>

std::uint64_t EditorSettingsPanel::GetMergeKey(const std::string& path) const
{
	// never 0, which would mean a step of its own
	return (std::hash<std::string>{}("settings\n" + path) ^ (m_gesture * 0x9E3779B97F4A7C15ull)) | 1;
}

void EditorSettingsPanel::Draw(EditorDocument& document)
{
	if (!ImGui::Begin(name))
	{
		ImGui::End();
		return;
	}

	if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		m_gesture++;

	// cheap enough to be made again each frame
	const std::vector<EditorSettingsField> fields = EditorSettingsAccess::GetFields(EditorSettingsAccess::Get(document.GetScene()));

	// done after the controls are drawn
	std::string changedPath;
	DynamicValue changed;

	if (ImGui::BeginTable("settings", 2, ImGuiTableFlags_Resizable))
	{
		ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.45f);
		ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.55f);

		std::optional<unsigned int> closedBelow;

		for (const EditorSettingsField& field : fields)
		{
			if (closedBelow && field.depth > *closedBelow)
				continue;

			closedBelow.reset();

			ImGui::PushID(field.path.c_str());
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();

			const float indent = ImGui::GetStyle().IndentSpacing * static_cast<float>(field.depth);

			if (field.depth > 0)
				ImGui::Indent(indent);

			if (field.value.kind == ValueKind::Struct)
			{
				const ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_NoTreePushOnOpen | (field.depth == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0);

				if (!ImGui::TreeNodeEx(field.name.c_str(), flags))
					closedBelow = field.depth;
			}
			else
				ImGui::TextUnformatted(field.name.c_str());

			if (field.depth > 0)
				ImGui::Unindent(indent);

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);

			const auto change = [&](const DynamicValue& value)
				{
					changedPath = field.path;
					changed = value;
				};

			const float lowest = field.minimum ? static_cast<float>((std::max)(*field.minimum, -1.0e30)) : -1.0e30f;
			const float highest = field.maximum ? static_cast<float>((std::min)(*field.maximum, 1.0e30)) : 1.0e30f;
			// finer steps for short ranges
			const float speed = field.maximum && field.minimum && *field.maximum - *field.minimum <= 10.0 ? 0.005f : 0.01f;

			switch (field.value.kind)
			{
				case ValueKind::Bool:
				{
					bool value = field.value.integer != 0;

					if (ImGui::Checkbox("##value", &value))
						change(DynamicValue::Make(value));

					break;
				}

				case ValueKind::Float:
				{
					float value = field.value.floats.front();

					// at least a hundredth of the value each point, distances and densities differ a lot
					if (ImGui::DragFloat("##value", &value, (std::max)(speed * std::fabs(value), 0.001f), lowest, highest, "%.4g",
						ImGuiSliderFlags_AlwaysClamp))
						change(DynamicValue::Make(value));

					break;
				}

				case ValueKind::Float3:
				{
					DirectX::XMFLOAT3 value = { field.value.floats[0], field.value.floats[1], field.value.floats[2] };

					if (field.isColor ? ImGui::ColorEdit3("##value", &value.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)
						: ImGui::DragFloat3("##value", &value.x, 0.01f))
						change(DynamicValue::Make(value));

					break;
				}

				case ValueKind::Enum:
				{
					if (ImGui::BeginCombo("##value", field.value.text.c_str()))
					{
						for (const std::string& value : field.enumValues)
							if (ImGui::Selectable(value.c_str(), value == field.value.text))
								change(DynamicValue::MakeEnum(value));

						ImGui::EndCombo();
					}

					break;
				}

				default:
					break;
			}

			ImGui::PopID();
		}

		ImGui::EndTable();
	}

	ImGui::End();

	if (!changedPath.empty())
		EditorSettingsAccess::Change(document, changedPath, changed, GetMergeKey(changedPath));
}
