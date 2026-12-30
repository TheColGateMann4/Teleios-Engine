#include "AudioDebugWindow.h"

#include "Audio/AudioSystem.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace
{
	std::string BuildSourceFlags(const AudioDebugSourceInfo& info)
	{
		std::string flags;

		if (!info.isSpatial)
			flags = "2D";
		else if (info.isUsingCheapSpatial)
			flags = "Pan";
		else
			flags = "HRTF";

		if (info.isReflecting)
			flags += " Refl";

		if (info.isVirtualized)
			flags += " Virt";

		return flags;
	}
}

void AudioDebugWindow::Draw(const AudioSystem& audio, bool visible)
{
	if (!visible)
		return;

	if (ImGui::Begin("Audio"))
	{
		const AudioDebugStats stats = audio.GetDebugStats();
		const std::vector<AudioDebugSourceInfo> sources = audio.GetDebugSources();

		ImGui::Text("Device: %s", stats.hasDevice ? "connected" : "none (silent)");
		ImGui::Text("Output mode: %s", stats.outputMode == AudioOutputMode::Headphones ? "Headphones" : "Speakers");
		ImGui::Text("Geometry: %u", stats.geometryCount);
		ImGui::Text("Reverb volumes: %u", stats.reverbVolumeCount);

		char reverbOverlay[32];
		std::snprintf(reverbOverlay, sizeof(reverbOverlay), "%.0f%%", stats.reverbOverrideWeight * 100.0f);
		ImGui::Text("Reverb override:");
		ImGui::SameLine();
		ImGui::ProgressBar(std::clamp(stats.reverbOverrideWeight, 0.0f, 1.0f), ImVec2(-1.0f, 0.0f), reverbOverlay);

		ImGui::SeparatorText("Load");
		ImGui::Text("Audio thread: %.2f ms (peak %.2f ms)", stats.audioThreadMs, stats.audioThreadPeakMs);

		char loadOverlay[32];
		std::snprintf(loadOverlay, sizeof(loadOverlay), "%.1f%%", stats.audioThreadLoad * 100.0f);
		ImGui::ProgressBar(std::clamp(stats.audioThreadLoad, 0.0f, 1.0f), ImVec2(-1.0f, 0.0f), loadOverlay);

		ImGui::Text("Reflections simulation: %.2f ms", stats.simulationMs);
		ImGui::Text("Pathfinder: %.2f ms", stats.pathfinderMs);

		ImGui::SeparatorText("Voices");
		ImGui::Text("Active: %u / %u (Virtualized: %u)", stats.activeVoiceCount, stats.maxActiveVoices, stats.virtualizedVoiceCount);
		ImGui::Text("Reflecting: %u / %u", stats.reflectingSourceCount, stats.maxReflectingSources);

		ImGui::SeparatorText("Sources");

		static constexpr ImGuiTableFlags tableFlags =
			ImGuiTableFlags_Borders |
			ImGuiTableFlags_RowBg |
			ImGuiTableFlags_ScrollY |
			ImGuiTableFlags_SizingStretchProp;

		if (ImGui::BeginTable("AudioSources", 8, tableFlags, ImVec2(0.0f, 220.0f)))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthStretch, 0.4f);
			ImGui::TableSetupColumn("Bus", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("Pri", ImGuiTableColumnFlags_WidthStretch, 0.5f);
			ImGui::TableSetupColumn("Dist", ImGuiTableColumnFlags_WidthStretch, 0.8f);
			ImGui::TableSetupColumn("Vol", ImGuiTableColumnFlags_WidthStretch, 0.7f);
			ImGui::TableSetupColumn("Occlusion", ImGuiTableColumnFlags_WidthStretch, 1.2f);
			ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch, 1.2f);
			ImGui::TableSetupColumn("Flags", ImGuiTableColumnFlags_WidthStretch, 1.2f);
			ImGui::TableHeadersRow();

			for (size_t i = 0; i < sources.size(); i++)
			{
				const AudioDebugSourceInfo& info = sources[i];

				ImGui::TableNextRow();
				ImGui::PushID(static_cast<int>(i));

				ImGui::TableNextColumn();
				ImGui::Text("%zu", i);

				ImGui::TableNextColumn();
				ImGui::TextUnformatted(info.busName.empty() ? "Master" : info.busName.c_str());

				ImGui::TableNextColumn();
				ImGui::Text("%d", info.priority);

				ImGui::TableNextColumn();
				ImGui::Text("%.1f", info.distance);

				ImGui::TableNextColumn();
				ImGui::Text("%.2f", info.volume);

				ImGui::TableNextColumn();
				char occlusionOverlay[16];
				std::snprintf(occlusionOverlay, sizeof(occlusionOverlay), "%.2f", info.occlusion);
				ImGui::ProgressBar(std::clamp(info.occlusion, 0.0f, 1.0f), ImVec2(-1.0f, 0.0f), occlusionOverlay);

				ImGui::TableNextColumn();
				char pathOverlay[16];
				std::snprintf(pathOverlay, sizeof(pathOverlay), "%.2f", info.pathLevel);
				ImGui::ProgressBar(std::clamp(info.pathLevel, 0.0f, 1.0f), ImVec2(-1.0f, 0.0f), pathOverlay);

				ImGui::TableNextColumn();
				const std::string flags = BuildSourceFlags(info);
				ImGui::TextUnformatted(flags.c_str());

				ImGui::PopID();
			}

			ImGui::EndTable();
		}

		bool hasAnyPaths = false;
		for (const AudioDebugSourceInfo& info : sources)
		{
			if (!info.paths.empty())
			{
				hasAnyPaths = true;
				break;
			}
		}

		if (hasAnyPaths)
		{
			ImGui::SeparatorText("Path Waypoints");

			for (size_t i = 0; i < sources.size(); i++)
			{
				const AudioDebugSourceInfo& info = sources[i];

				if (info.paths.empty())
					continue;

				ImGui::PushID(static_cast<int>(i));

				if (ImGui::TreeNode("SourcePaths", "Source #%zu (%zu paths)", i, info.paths.size()))
				{
					for (size_t pathIndex = 0; pathIndex < info.paths.size(); pathIndex++)
					{
						const std::vector<DirectX::XMFLOAT3>& path = info.paths[pathIndex];

						ImGui::PushID(static_cast<int>(pathIndex));

						if (ImGui::TreeNode("Path", "Path %zu (%zu waypoints)", pathIndex, path.size()))
						{
							for (size_t waypointIndex = 0; waypointIndex < path.size(); waypointIndex++)
							{
								const DirectX::XMFLOAT3& point = path[waypointIndex];
								ImGui::BulletText("[%zu] (%.2f, %.2f, %.2f)", waypointIndex, point.x, point.y, point.z);
							}

							ImGui::TreePop();
						}

						ImGui::PopID();
					}

					ImGui::TreePop();
				}

				ImGui::PopID();
			}
		}
	}

	ImGui::End();
}
