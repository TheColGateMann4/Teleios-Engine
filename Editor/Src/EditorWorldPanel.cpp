// the windows of EditorWorldWorkspace
#include "EditorWorldWorkspace.h"

#include "Scene/Scene.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	constexpr const char* cellMenuName = "regionMenu";
	constexpr const char* removeName = "Remove the region";
	constexpr const char* moveName = "Move to the region where it is";
	constexpr const char* discardName = "Unsaved world";

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	void Middle()
	{
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	}
}

void EditorWorldWorkspace::Draw()
{
	if (m_world.IsOpen())
	{
		DrawBorder();

		if (showsMap)
			DrawMap();
	}

	DrawQuestions();
}

void EditorWorldWorkspace::DrawMap()
{
	ImGui::SetNextWindowSize(ImVec2(440.0f, 420.0f), ImGuiCond_FirstUseEver);

	if (!ImGui::Begin(mapName, &showsMap))
	{
		ImGui::End();
		return;
	}

	ImGui::Text("%s%s", m_world.GetName().c_str(), m_world.IsModified() ? " *" : "");
	ImGui::SameLine();

	ImGui::BeginDisabled(!m_world.IsModified());

	if (ImGui::SmallButton("Save world"))
		m_services.defer([this]() { Save(); });

	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!m_world.CanUndo());

	if (ImGui::SmallButton("Undo"))
		m_services.defer([this]() { m_world.Undo(); });

	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!m_world.CanRedo());

	if (ImGui::SmallButton("Redo"))
		m_services.defer([this]() { m_world.Redo(); });

	ImGui::EndDisabled();

	// only while there are no regions, their scenes hold positions of the world
	{
		const WorldDescription& description = m_world.GetDescription();
		float size = description.regionSize;
		float origin[2] = { description.origin.x, description.origin.y };

		ImGui::BeginDisabled(!description.regions.empty());
		ImGui::SetNextItemWidth(80.0f);
		ImGui::InputFloat("Region size", &size, 0.0f, 0.0f, "%.0f m");

		if (ImGui::IsItemDeactivatedAfterEdit() && size > 0.0f)
			m_services.defer([this, size]() { m_world.SetRegionSize(size); });

		ImGui::SameLine();
		ImGui::SetNextItemWidth(130.0f);
		ImGui::InputFloat2("Origin", origin, "%.0f");

		if (ImGui::IsItemDeactivatedAfterEdit())
			m_services.defer([this, x = origin[0], z = origin[1]]() { m_world.SetOrigin({ x, z }); });

		ImGui::EndDisabled();
	}

	if (m_services.isImporting())
		ImGui::TextUnformatted("Importing...");
	else if (!m_unimported.empty())
	{
		ImGui::Text("%zu files changed since the last import", m_unimported.size());

		if (ImGui::IsItemHovered())
		{
			std::string text;

			for (const std::string& file : m_unimported)
				text += file + '\n';

			ImGui::SetTooltip("%s", text.c_str());
		}

		ImGui::SameLine();

		ImGui::BeginDisabled(m_world.IsModified() || m_document.IsModified());

		if (ImGui::SmallButton("Import for the game"))
			m_services.defer(m_services.importFiles);

		ImGui::EndDisabled();
	}
	else
		ImGui::TextDisabled("The game has all of it");

	DrawMapCanvas();
	DrawCellMenu();

	ImGui::End();
}

void EditorWorldWorkspace::DrawMapCanvas()
{
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	ImVec2 size = ImGui::GetContentRegionAvail();
	size.x = (std::max)(size.x, 50.0f);
	size.y = (std::max)(size.y, 50.0f);

	const ImVec2 middle = { corner.x + size.x * 0.5f, corner.y + size.y * 0.5f };

	if (!m_isViewSet)
	{
		const WorldDescription& description = m_world.GetDescription();

		m_view = { 0.5f, 0.5f };

		if (!description.regions.empty())
		{
			const auto [lowX, highX] = std::ranges::minmax(description.regions, {}, &WorldRegionDescription::x);
			const auto [lowZ, highZ] = std::ranges::minmax(description.regions, {}, &WorldRegionDescription::z);

			const float width = static_cast<float>(highX.x - lowX.x + 1);
			const float depth = static_cast<float>(highZ.z - lowZ.z + 1);

			m_view = { static_cast<float>(lowX.x) + width * 0.5f, static_cast<float>(lowZ.z) + depth * 0.5f };
			m_zoom = std::clamp((std::min)(size.x / (width + 1.0f), size.y / (depth + 1.0f)), 16.0f, 96.0f);
		}

		m_isViewSet = true;
	}

	ImGui::InvisibleButton("map", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);

	const bool isHovered = ImGui::IsItemHovered();
	const ImGuiIO& io = ImGui::GetIO();

	if (isHovered && io.MouseWheel != 0.0f)
	{
		// what is under the mouse stays there
		const float x = m_view.x + (io.MousePos.x - middle.x) / m_zoom;
		const float z = m_view.y - (io.MousePos.y - middle.y) / m_zoom;

		m_zoom = std::clamp(m_zoom * std::pow(1.2f, io.MouseWheel), 8.0f, 256.0f);
		m_view = { x - (io.MousePos.x - middle.x) / m_zoom, z + (io.MousePos.y - middle.y) / m_zoom };
	}

	if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) || ImGui::IsMouseDragging(ImGuiMouseButton_Right)))
		m_view = { m_view.x - io.MouseDelta.x / m_zoom, m_view.y + io.MouseDelta.y / m_zoom };

	// +Z is up, as seen from above looking north
	const auto toScreen = [&](float x, float z)
		{
			return ImVec2(middle.x + (x - m_view.x) * m_zoom, middle.y - (z - m_view.y) * m_zoom);
		};

	const WorldRegionCoordinates hovered = { static_cast<int>(std::floor(m_view.x + (io.MousePos.x - middle.x) / m_zoom)),
		static_cast<int>(std::floor(m_view.y - (io.MousePos.y - middle.y) / m_zoom)) };

	ImDrawList& list = *ImGui::GetWindowDrawList();
	list.PushClipRect(corner, ImVec2(corner.x + size.x, corner.y + size.y), true);
	list.AddRectFilled(corner, ImVec2(corner.x + size.x, corner.y + size.y), IM_COL32(24, 26, 30, 255));

	const int firstX = static_cast<int>(std::floor(m_view.x - size.x * 0.5f / m_zoom));
	const int lastX = static_cast<int>(std::floor(m_view.x + size.x * 0.5f / m_zoom));
	const int firstZ = static_cast<int>(std::floor(m_view.y - size.y * 0.5f / m_zoom));
	const int lastZ = static_cast<int>(std::floor(m_view.y + size.y * 0.5f / m_zoom));

	for (int x = firstX; x <= lastX; x++)
		for (int z = firstZ; z <= lastZ; z++)
		{
			const WorldRegionCoordinates place = { x, z };
			const ImVec2 low = toScreen(static_cast<float>(x), static_cast<float>(z + 1));
			const ImVec2 high = toScreen(static_cast<float>(x + 1), static_cast<float>(z));
			const ImVec2 inner = { low.x + 1.0f, low.y + 1.0f };
			const ImVec2 innerHigh = { high.x - 1.0f, high.y - 1.0f };

			if (m_world.FindRegion(place) == nullptr)
			{
				list.AddRect(inner, innerHigh, IM_COL32(60, 64, 72, 255));

				if (isHovered && place == hovered && m_zoom > 40.0f)
					list.AddText(ImVec2(low.x + m_zoom * 0.5f - 4.0f, low.y + m_zoom * 0.5f - 8.0f), IM_COL32(200, 200, 200, 255), "+");

				continue;
			}

			const bool isOpen = m_open == place;
			const bool isMissing = m_world.IsMissing(place);

			const ImU32 color = isMissing ? IM_COL32(140, 44, 40, 255) : isOpen ? IM_COL32(70, 110, 160, 255) : IM_COL32(74, 92, 70, 255);
			list.AddRectFilled(inner, innerHigh, color);

			if (isOpen)
				list.AddRect(inner, innerHigh, IM_COL32(255, 200, 40, 255), 0.0f, 0, 3.0f);
			else if (m_neighbours.IsShown(place))
				list.AddRect(inner, innerHigh, IM_COL32(150, 180, 140, 255));

			if (m_zoom > 40.0f)
			{
				std::string name = isMissing ? std::string("missing") : ToText(m_world.GetScenePath(place).stem());

				if (isOpen && m_document.IsModified())
					name += " *";

				list.PushClipRect(inner, innerHigh, true);
				list.AddText(ImVec2(low.x + 4.0f, low.y + 3.0f), IM_COL32(255, 255, 255, 255), std::format("{}, {}", x, z).c_str());
				list.AddText(ImVec2(low.x + 4.0f, low.y + 3.0f + ImGui::GetTextLineHeight()), IM_COL32(220, 220, 220, 255), name.c_str());
				list.PopClipRect();
			}
		}

	list.PopClipRect();

	if (isHovered && m_world.FindRegion(hovered) != nullptr)
		ImGui::SetTooltip("%s", m_world.IsMissing(hovered) ? "The scene file of this region is missing"
			: ToText(m_world.GetScenePath(hovered).lexically_relative(m_world.GetRoot())).c_str());

	// a region which is dragged to a free place moves there
	if (ImGui::IsItemActivated() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && m_world.FindRegion(hovered) != nullptr)
		m_dragged = hovered;

	if (m_dragged && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
	{
		if (isHovered && *m_dragged != hovered && m_world.FindRegion(hovered) == nullptr)
			m_services.defer([this, from = *m_dragged, to = hovered]() { MoveRegion(from, to); });

		m_dragged.reset();
	}

	if (isHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_world.FindRegion(hovered) != nullptr)
		m_services.defer([this, hovered]() { OpenRegion(hovered); });

	const bool isRightClick = isHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right)
		&& ImGui::GetMouseDragDelta(ImGuiMouseButton_Right).x == 0.0f && ImGui::GetMouseDragDelta(ImGuiMouseButton_Right).y == 0.0f;

	if (isRightClick || (isHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_world.FindRegion(hovered) == nullptr))
	{
		m_cell = hovered;
		ImGui::OpenPopup(cellMenuName);
	}
}

void EditorWorldWorkspace::DrawCellMenu()
{
	if (!ImGui::BeginPopup(cellMenuName))
		return;

	if (m_cell)
	{
		const WorldRegionCoordinates place = *m_cell;

		ImGui::TextDisabled("%d, %d", place.x, place.z);
		ImGui::Separator();

		if (m_world.FindRegion(place) != nullptr)
		{
			if (ImGui::MenuItem("Open", nullptr, false, !m_world.IsMissing(place)))
				m_services.defer([this, place]() { OpenRegion(place); });

			if (ImGui::MenuItem("Remove from the world..."))
				m_removed = place;
		}
		else
		{
			if (ImGui::MenuItem("New region here"))
				m_services.defer([this, place]() { NewRegion(place); });

			const auto list = [&](const char* label, bool isMove)
				{
					if (!ImGui::BeginMenu(label, !m_world.GetDescription().regions.empty()))
						return;

					for (const WorldRegionDescription& region : m_world.GetDescription().regions)
					{
						const WorldRegionCoordinates from = { region.x, region.z };
						const std::string name = std::format("{}, {}  {}", region.x, region.z, ToText(m_world.GetScenePath(from).stem()));

						if (ImGui::MenuItem(name.c_str(), nullptr, false, !m_world.IsMissing(from)))
							m_services.defer([this, from, place, isMove]() { isMove ? MoveRegion(from, place) : CopyRegion(from, place); });
					}

					ImGui::EndMenu();
				};

			list("Copy of a region here", false);
			list("Move a region here", true);
		}
	}

	ImGui::EndPopup();
}

void EditorWorldWorkspace::DrawQuestions()
{
	if (m_removed && !ImGui::IsPopupOpen(removeName))
		ImGui::OpenPopup(removeName);

	Middle();

	if (ImGui::BeginPopupModal(removeName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		bool isDone = false;

		if (m_removed)
		{
			ImGui::Text("Take the region %d, %d out of the world?", m_removed->x, m_removed->z);
			ImGui::TextUnformatted("Its scene file stays where it is, nothing of it is deleted:");
			ImGui::BulletText("%s", ToText(m_world.GetScenePath(*m_removed).lexically_relative(m_world.GetRoot())).c_str());
			ImGui::Spacing();

			if (ImGui::Button("Remove"))
			{
				m_services.defer([this, place = *m_removed]() { RemoveRegion(place); });
				isDone = true;
			}

			ImGui::SameLine();

			if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
				isDone = true;
		}

		if (isDone || !m_removed)
		{
			m_removed.reset();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	if (!m_moveQuestion.empty() && !ImGui::IsPopupOpen(moveName))
		ImGui::OpenPopup(moveName);

	Middle();

	if (ImGui::BeginPopupModal(moveName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted("Move, with everything below them:");
		ImGui::TextUnformatted(m_moveQuestion.c_str());
		ImGui::TextUnformatted("The files of those regions and the open one are saved now, with all its changes.");
		ImGui::TextUnformatted("References between objects which move and those which stay are lost until undone.");
		ImGui::TextUnformatted("Undo takes them back while this region stays open.");
		ImGui::Spacing();

		bool isDone = false;

		if (ImGui::Button("Move and save"))
		{
			m_services.defer([this]() { MoveSelected(); });
			isDone = true;
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
			isDone = true;

		if (isDone)
		{
			m_moveQuestion.clear();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	if (m_pending && !ImGui::IsPopupOpen(discardName))
		ImGui::OpenPopup(discardName);

	Middle();

	if (ImGui::BeginPopupModal(discardName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("The world %s has unsaved changes.", m_world.GetName().c_str());
		ImGui::Spacing();

		bool isDone = false;

		if (ImGui::Button("Save"))
		{
			m_services.defer([this, action = m_pending]()
				{
					if (Save() && action)
						action();
				});
			isDone = true;
		}

		ImGui::SameLine();

		if (ImGui::Button("Don't save"))
		{
			if (m_pending)
				m_services.defer(m_pending);

			isDone = true;
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
			isDone = true;

		if (isDone)
		{
			m_pending = nullptr;
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}
}

void EditorWorldWorkspace::DrawIssues()
{
	if (!m_world.IsOpen() || !m_open)
		return;

	if (!m_outside.empty())
	{
		ImGui::Text(m_outside.size() == 1 ? "%zu object stands outside of the region:" : "%zu objects stand outside of the region:", m_outside.size());
		ImGui::SameLine();

		if (ImGui::SmallButton("Select them"))
		{
			std::vector<std::uint64_t> ids;

			for (const EditorRegions::Outside& outside : m_outside)
				ids.push_back(outside.id);

			m_document.SetSelection(std::move(ids));
		}

		ImGui::SameLine();

		if (ImGui::SmallButton("Move to the region where it is"))
			AskToMove();

		const size_t shown = (std::min)(m_outside.size(), size_t(6));

		for (size_t i = 0; i < shown; i++)
		{
			const EditorRegions::Outside& outside = m_outside[i];
			const Entity entity = m_document.Find(outside.id);

			if (entity.IsNull())
				continue;

			const std::string label = std::format("{} is in {}, {}{}##{}", m_document.GetScene().GetDisplayName(entity),
				outside.region.x, outside.region.z, m_world.FindRegion(outside.region) == nullptr ? ", where is no region" : "", outside.id);

			if (ImGui::Selectable(label.c_str(), m_document.IsSelected(outside.id)))
				m_document.Select(outside.id);
		}

		ImGui::Separator();
	}

	if (!m_seams.empty())
	{
		float largest = 0.0f;
		bool isSameGrid = false;

		for (const EditorRegions::Seam& seam : m_seams)
		{
			largest = (std::max)(largest, seam.difference);
			isSameGrid = isSameGrid || seam.isSameGrid;
		}

		ImGui::Text(m_seams.size() == 1 ? "%zu edge of the terrain doesn't fit the neighbour (red), by up to %.2f m"
			: "%zu edges of the terrain don't fit their neighbours (red), by up to %.2f m", m_seams.size(), largest);
		ImGui::SameLine();
		ImGui::BeginDisabled(!isSameGrid);

		if (ImGui::SmallButton("Take over the neighbour's heights"))
			m_services.defer([this]() { TakeSeams(); });

		ImGui::EndDisabled();
		ImGui::Separator();
	}

	for (const WorldRegionDescription& region : m_world.GetDescription().regions)
		if (const std::string problem = m_neighbours.GetProblem({ region.x, region.z }); !problem.empty())
			ImGui::TextWrapped("The region %d, %d can't be shown: %s", region.x, region.z, problem.c_str());
}

void EditorWorldWorkspace::DrawViewItems()
{
	if (!m_world.IsOpen())
		return;

	ImGui::Separator();
	ImGui::MenuItem("Map", nullptr, &showsMap);
	ImGui::MenuItem("Neighbour regions", nullptr, &showsNeighbours);

	ImGui::SetNextItemWidth(100.0f);
	ImGui::SliderInt("Neighbour distance", &rings, 1, maxRings, "%d regions");
}
