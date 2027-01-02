// the window of assets
#include "EditorAssetTools.h"

#include "EditorMaterials.h"

#include "Scene/Scene.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>

namespace
{
	constexpr float pictureSide = 32.0f;

	// one symbol for each type, drawn where textures have their picture
	const char* GetSymbol(AssetType type)
	{
		switch (type)
		{
			case AssetType::Model: return "3D";
			case AssetType::Texture: return "TX";
			case AssetType::Audio: return "SND";
			case AssetType::Scene: return "SCN";
			case AssetType::Prefab: return "PRE";
			case AssetType::Data: return "DAT";
			case AssetType::Terrain: return "TER";
		}

		return "?";
	}

	std::string FormatSize(std::uint64_t bytes)
	{
		if (bytes < 1024)
			return std::format("{} B", bytes);

		if (bytes < 1024 * 1024)
			return std::format("{:.1f} KB", static_cast<double>(bytes) / 1024.0);

		return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
	}
}

void EditorAssetTools::DrawPicture(const AssetInfo& asset, float side)
{
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(side, side));

	ImDrawList& list = *ImGui::GetWindowDrawList();

	if (asset.type == AssetType::Texture)
		if (ImTextureData* texture = m_thumbnails.Get(asset))
		{
			list.AddImage(texture->GetTexRef(), corner, ImVec2(corner.x + side, corner.y + side));
			return;
		}

	const char* symbol = GetSymbol(asset.type);
	const ImVec2 text = ImGui::CalcTextSize(symbol);

	list.AddRect(corner, ImVec2(corner.x + side, corner.y + side), ImGui::GetColorU32(ImGuiCol_Border));
	list.AddText(ImVec2(corner.x + (side - text.x) * 0.5f, corner.y + (side - text.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), symbol);
}

void EditorAssetTools::DrawAssets()
{
	if (std::exchange(m_isAssetShown, false))
		ImGui::SetNextWindowFocus();

	if (ImGui::Begin(assetsName, nullptr, ImGuiWindowFlags_NoFocusOnAppearing))
	{
		const bool hasProject = !m_host.project().root.empty();

		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
		ImGui::InputTextWithHint("##search", "Search", &m_assetSearch);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);

		const auto getTypeName = [](int type) { return type == 0 ? std::string("all types") : std::string(GetAssetTypeName(static_cast<AssetType>(type))); };

		if (ImGui::BeginCombo("##type", getTypeName(m_typeFilter).c_str()))
		{
			for (int type = 0; type <= static_cast<int>(AssetType::Terrain); type++)
				if (ImGui::Selectable(getTypeName(type).c_str(), type == m_typeFilter))
					m_typeFilter = type;

			ImGui::EndCombo();
		}

		ImGui::SameLine();
		ImGui::BeginDisabled(!hasProject || IsImporting());

		if (ImGui::Button("Import"))
			Change([this]() { Import(m_host.project().root, {}); });

		ImGui::EndDisabled();

		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip(hasProject ? "Imports what changed in the asset list of the project" : "No folder of a game is open");

		if (IsImporting())
		{
			ImGui::SameLine();
			ImGui::TextUnformatted("importing...");
		}

		DrawNewFiles();

		const float details = (std::max)(ImGui::GetContentRegionAvail().x * 0.38f, ImGui::GetFontSize() * 12.0f);

		if (ImGui::BeginChild("assets", ImVec2(-details, 0.0f)))
			DrawAssetList();

		ImGui::EndChild();
		ImGui::SameLine();

		if (ImGui::BeginChild("details", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
			DrawAssetDetails();

		ImGui::EndChild();
	}

	ImGui::End();
}

void EditorAssetTools::DrawNewFiles()
{
	if (m_newFiles.empty())
		return;

	if (!ImGui::TreeNode("new", "%zu new files in the folder of the project", m_newFiles.size()))
		return;

	ImGui::BeginDisabled(IsImporting());

	if (ImGui::SmallButton("Import all of them"))
		Change([this]() { Import(m_host.project().root, m_newFiles); });

	if (ImGui::BeginChild("files", ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() * 5.0f)))
		for (const std::string& file : m_newFiles)
		{
			ImGui::PushID(file.c_str());

			if (ImGui::SmallButton("Import"))
				Change([this, file]() { Import(m_host.project().root, { file }); });

			ImGui::SameLine();
			ImGui::TextUnformatted(file.c_str());
			ImGui::PopID();
		}

	ImGui::EndChild();
	ImGui::EndDisabled();
	ImGui::TreePop();
}

void EditorAssetTools::DrawAssetList()
{
	const std::optional<AssetType> type = m_typeFilter == 0 ? std::nullopt : std::optional(static_cast<AssetType>(m_typeFilter));

	if (m_foldersFor != std::pair(m_assetSearch, m_typeFilter))
	{
		m_folders = EditorAssets::Group(m_host.assets(), m_assetSearch, type);
		m_foldersFor = std::pair(m_assetSearch, m_typeFilter);
	}

	for (const EditorAssets::Folder& folder : m_folders)
	{
		if (!ImGui::CollapsingHeader(folder.path.empty() ? "(root)" : folder.path.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
			continue;

		for (const EditorAssets::Entry& entry : folder.entries)
		{
			ImGui::PushID(entry.path.c_str());
			ImGui::PushID(static_cast<int>(entry.type));

			const ImVec2 start = ImGui::GetCursorPos();
			const bool isChosen = entry.path == m_asset && entry.type == m_assetType;

			if (ImGui::Selectable("##asset", isChosen, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, pictureSide)))
			{
				m_asset = entry.path;
				m_assetType = entry.type;
				m_usersRevision.reset();
			}

			if (isChosen && std::exchange(m_isScrollWanted, false))
				ImGui::SetScrollHereY();

			// asked for the picture only once it is seen
			const bool isSeen = ImGui::IsItemVisible();

			if (ImGui::BeginDragDropSource())
			{
				const EditorAssets::Payload payload = EditorAssets::MakeAssetPayload(entry.path, entry.type);
				ImGui::SetDragDropPayload(dragType, &payload, sizeof(payload));
				ImGui::TextUnformatted(entry.path.c_str());
				ImGui::EndDragDropSource();
			}

			ImGui::SetCursorPos(start);

			if (isSeen)
				DrawPicture(*entry.variants.front(), pictureSide);
			else
				ImGui::Dummy(ImVec2(pictureSide, pictureSide));

			ImGui::SameLine();
			ImGui::TextUnformatted(entry.path.c_str() + entry.path.find_last_of('/') + 1);
			ImGui::PopID();
			ImGui::PopID();
		}
	}
}

void EditorAssetTools::DrawAssetDetails()
{
	const std::span<const AssetInfo> assets = m_host.assets();

	std::vector<const AssetInfo*> variants;

	for (const AssetInfo& asset : assets)
		if (asset.type == m_assetType && asset.path == m_asset)
			variants.push_back(&asset);

	if (variants.empty())
	{
		ImGui::TextDisabled("Drag a model, prefab or sound into the scene, a texture onto an object");
		return;
	}

	DrawPicture(*variants.front(), pictureSide * 3.0f);
	ImGui::TextWrapped("%s", m_asset.c_str());
	ImGui::Text("%s", std::string(GetAssetTypeName(m_assetType)).c_str());

	for (const AssetInfo* asset : variants)
	{
		std::string settings;

		for (const auto& [name, value] : asset->settings)
			settings += std::format(" {}={}", name, value);

		ImGui::Text("%s%s", FormatSize(asset->size).c_str(), settings.empty() ? "" : settings.c_str());
	}

	EditorDocument& document = m_host.document();

	if (m_usersRevision != document.GetRevision())
	{
		m_users = EditorAssets::FindUsers(document, m_asset, m_assetType, assets);
		m_usersRevision = document.GetRevision();
	}

	ImGui::Separator();
	ImGui::Text("Used by %zu objects", m_users.size());

	if (!m_users.empty())
	{
		ImGui::SameLine();

		if (ImGui::SmallButton("Select them"))
			Change([this, ids = m_users]()
				{
					m_host.document().SetSelection(ids);
					m_host.reveal(ids.front());
				});

		for (size_t i = 0; i < (std::min)(m_users.size(), size_t(32)); i++)
			if (const Entity entity = document.Find(m_users[i]); !entity.IsNull())
				ImGui::BulletText("%s", document.GetScene().GetDisplayName(entity).c_str());
	}
}
