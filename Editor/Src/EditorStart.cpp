// what the editor offers when it starts, and the copies of unsaved work
#include "EditorApplication.h"

#include "System/Log.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <format>

namespace
{
	constexpr const char* recoveryName = "Unsaved work";
	constexpr const char* lastSceneName = "Last scene";

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	std::string GetAge(std::filesystem::file_time_type time)
	{
		const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(std::filesystem::file_time_type::clock::now() - time).count();

		if (minutes < 120)
			return std::format("{} minutes ago", minutes);

		return minutes < 48 * 60 ? std::format("{} hours ago", minutes / 60) : std::format("{} days ago", minutes / (24 * 60));
	}
}

std::filesystem::path EditorApplication::GetAutosaveFolder() const
{
	return m_options.settingsFolder / "Autosave";
}

void EditorApplication::PrepareStart()
{
	// a check leaves the copies alone
	if (m_options.isCheck)
		return;

	m_autosave = std::make_unique<EditorAutosave>(GetAutosaveFolder());
	m_recoveries = EditorAutosave::FindRecoveries(GetAutosaveFolder());

	if (!m_options.restore.empty())
	{
		// started again for the project of a copy
		const auto found = std::ranges::find(m_recoveries, m_options.restore, &EditorRecovery::copy);

		if (found != m_recoveries.end())
		{
			// in the first frame: the scene is still being made now
			Defer([this, recovery = *found]() { Restore(recovery); });
			m_recoveries.clear();
		}

		return;
	}

	if (!m_options.open.empty())
		return;

	std::error_code error;

	for (const std::filesystem::path& path : m_settings.GetRecent())
		if (path.extension() == ".scene" && std::filesystem::is_regular_file(path, error))
		{
			m_lastScene = path;
			break;
		}
}

void EditorApplication::Restore(const EditorRecovery& recovery)
{
	// the scene needs the assets of its own project
	if (!recovery.project.empty() && !UseProject(recovery.project, true, recovery.copy))
		return;

	if (!recovery.world.empty())
	{
		const std::filesystem::path root = m_project.root.empty() ? EditorProjects::FindRoot(recovery.world) : m_project.root;

		EditorWorldDocument& world = m_world->GetWorld();

		if (recovery.worldCopy.empty() || !world.Restore(root, recovery.worldCopy, recovery.world))
			m_world->Open(root, recovery.world);
	}

	m_document->ClearIssues();

	if (!m_document->Restore(recovery.copy, recovery.original, recovery.losses))
		return;

	// the work is not only in memory before the old copy goes
	if (m_autosave)
	{
		m_autosave->Write(*m_document, m_project.root, &m_world->GetWorld());
		m_autosave->Wait();

		std::error_code error;

		if (std::filesystem::exists(m_autosave->GetCopy(), error))
			EditorAutosave::Remove(recovery);
	}
}

void EditorApplication::Exit()
{
	// what is not saved now was thrown away on purpose
	if (m_autosave)
		m_autosave->Discard();

	RequestExit(EXIT_SUCCESS);
}

void EditorApplication::DrawStartQuestion()
{
	const bool isRecovery = !m_recoveries.empty();
	const char* name = isRecovery ? recoveryName : lastSceneName;

	if (!isRecovery && m_lastScene.empty())
		return;

	if (!ImGui::IsPopupOpen(name))
		ImGui::OpenPopup(name);

	const ImVec2 middle = ImGui::GetMainViewport()->GetCenter();
	ImGui::SetNextWindowPos(middle, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

	if (!ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	if (isRecovery)
	{
		const EditorRecovery& recovery = m_recoveries.front();

		ImGui::TextUnformatted("The editor ended while a scene had unsaved changes:");
		ImGui::BulletText("%s", recovery.original.empty() ? "a scene which was never saved" : ToText(recovery.original).c_str());
		ImGui::BulletText("copied %s", GetAge(recovery.time).c_str());
		ImGui::Spacing();

		bool isDone = false;

		if (ImGui::Button("Restore"))
		{
			Defer([this, recovery]() { Restore(recovery); });
			m_recoveries.clear();
			m_lastScene.clear();
			isDone = true;
		}

		ImGui::SameLine();

		if (ImGui::Button("Delete the copy"))
		{
			EditorAutosave::Remove(recovery);
			m_recoveries.erase(m_recoveries.begin());
			isDone = true;
		}

		ImGui::SameLine();

		// it is offered again at the next start
		if (ImGui::Button("Later") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			m_recoveries.clear();
			isDone = true;
		}

		if (isDone)
			ImGui::CloseCurrentPopup();
	}
	else
	{
		ImGui::TextUnformatted("Open the last scene again?");
		ImGui::BulletText("%s", ToText(m_lastScene).c_str());
		ImGui::Spacing();

		if (ImGui::Button("Open"))
		{
			Defer([this, path = m_lastScene]() { OpenPath(path); });
			m_lastScene.clear();
			ImGui::CloseCurrentPopup();
		}

		ImGui::SameLine();

		if (ImGui::Button("New scene") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			m_lastScene.clear();
			ImGui::CloseCurrentPopup();
		}
	}

	ImGui::EndPopup();
}
