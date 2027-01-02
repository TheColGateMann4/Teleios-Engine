#include "EditorEndpointsPanel.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>

void EditorEndpointsPanel::Draw(const EditorDocument& document, const std::function<void(std::uint64_t id)>& select)
{
	if (ImGui::Begin(name))
	{
		if (m_revision != document.GetRevision() || m_loadCount != document.GetLoadCount())
		{
			m_endpoints = EditorEndpoints::Collect(document);
			m_revision = document.GetRevision();
			m_loadCount = document.GetLoadCount();
		}

		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##search", "Search names, entities and kinds", &m_search);

		const size_t warned = static_cast<size_t>(std::ranges::count_if(m_endpoints, [](const EditorEndpoint& endpoint) { return !endpoint.warnings.empty(); }));

		if (m_endpoints.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::TextWrapped("No entity has endpoints: add the component Endpoints, or a UI screen");
			ImGui::PopStyleColor();
		}
		else if (warned == 0)
			ImGui::TextDisabled("%zu endpoints", m_endpoints.size());
		else
			ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%zu endpoints, %zu with warnings", m_endpoints.size(), warned);

		if (ImGui::BeginChild("endpoints"))
		{
			const ImVec4 warningColor(1.0f, 0.75f, 0.3f, 1.0f);

			for (size_t i = 0; i < m_endpoints.size(); i++)
			{
				const EditorEndpoint& endpoint = m_endpoints[i];

				if (!EditorEndpoints::Matches(endpoint, m_search))
					continue;

				ImGui::PushID(static_cast<int>(i));

				std::string label = endpoint.name.empty() ? "(no name)" : endpoint.name;

				// told, not warned about: several which do the same
				if (endpoint.entitiesWithName > 1)
					label += "  (on " + std::to_string(endpoint.entitiesWithName) + " entities)";

				if (!endpoint.isEnabled)
					label += "  (disabled)";

				std::string details = std::string(EditorEndpoints::GetKindName(endpoint.kind)) + " - " + endpoint.entity;

				if (!endpoint.document.empty())
					details += " - " + endpoint.document;

				// one selectable over both lines
				const ImVec2 start = ImGui::GetCursorPos();

				if (ImGui::Selectable("##row", document.IsSelected(endpoint.id), ImGuiSelectableFlags_AllowOverlap,
					ImVec2(0.0f, 2.0f * ImGui::GetTextLineHeight())))
					select(endpoint.id);

				ImGui::SetCursorPos(start);

				if (!endpoint.warnings.empty())
					ImGui::TextColored(warningColor, "%s", label.c_str());
				else
					ImGui::TextUnformatted(label.c_str());

				ImGui::SetCursorPosY(start.y + ImGui::GetTextLineHeight());
				ImGui::TextDisabled("%s", details.c_str());

				ImGui::PushStyleColor(ImGuiCol_Text, warningColor);

				for (const std::string& warning : endpoint.warnings)
					ImGui::TextWrapped("! %s", warning.c_str());

				ImGui::PopStyleColor();
				ImGui::Separator();
				ImGui::PopID();
			}
		}

		ImGui::EndChild();
	}

	ImGui::End();
}
