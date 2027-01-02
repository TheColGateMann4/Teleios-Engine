#include "EditorUiScreen.h"

#include "EditorInspection.h"

#include <imgui.h>
#include <imgui_stdlib.h>

std::optional<std::string> EditorUiScreen::Draw(const std::string& current, std::string& search) const
{
	std::optional<std::string> result;

	const float buttonWidth = ImGui::CalcTextSize("Open").x + ImGui::GetStyle().FramePadding.x * 2.0f;
	ImGui::SetNextItemWidth(-(buttonWidth + ImGui::GetStyle().ItemInnerSpacing.x));

	if (ImGui::BeginCombo("##value", current.empty() ? "None" : current.c_str(), ImGuiComboFlags_HeightLarge))
	{
		if (ImGui::IsWindowAppearing())
		{
			search.clear();
			ImGui::SetKeyboardFocusHere();
		}

		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##search", "Search", &search);

		if (ImGui::Selectable("None"))
			result = std::string();

		if (project != nullptr)
			for (const std::filesystem::path& file : project->documents)
			{
				const std::u8string relative = file.lexically_relative(project->root).generic_u8string();
				const std::string path(relative.begin(), relative.end());

				if ((search.empty() || ContainsText(path, search)) && ImGui::Selectable(path.c_str(), path == current))
					result = path;
			}

		ImGui::EndCombo();
	}

	ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);

	ImGui::BeginDisabled(current.empty() || !open);

	if (ImGui::Button("Open"))
		open(current);

	ImGui::EndDisabled();

	return result;
}
