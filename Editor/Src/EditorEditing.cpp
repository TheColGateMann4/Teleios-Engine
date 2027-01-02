// the menus, keys and questions of the editor which add and remove objects
#include "EditorApplication.h"

#include "EditorViewport.h"

#include "Macros/KeyMacros.h"
#include "Scene/SceneObjects.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>

namespace
{
	constexpr const char* viewportMenu = "viewport";
	constexpr const char* deleteQuestion = "Delete";
	constexpr const char* pickerName = "Choose an asset";

	constexpr unsigned int maxSettlingFrames = 120;

	std::string ToText(std::string_view text)
	{
		return std::string(text);
	}
}

void EditorApplication::DrawCreateMenu(DirectX::XMFLOAT2 point)
{
	const std::span<const SceneObjects::Entry> entries = SceneObjects::GetEntries();

	if (ImGui::MenuItem("Terrain..."))
		Defer([this, point]()
			{
				const ScreenView view = GetScreenView();

				if (view.projection._11 != 0.0f)
					m_terrain.AskForTerrain(FindSurface(m_picker, scene, view, point, [this](Entity entity) { return m_document->IsListed(entity); }));
			});

	const auto draw = [&](const SceneObjects::Entry& entry)
		{
			const std::string name = ToText(entry.name);

			if (!ImGui::MenuItem(entry.asset ? (name + "...").c_str() : name.c_str()))
				return;

			if (entry.asset)
			{
				m_choice = { name, *entry.asset, point };
				m_isChoiceNew = true;
				m_choiceSearch.clear();
			}
			else
				Defer([this, name, point]() { Create(name, point); });
		};

	std::vector<std::string_view> categories;

	for (const SceneObjects::Entry& entry : entries)
		if (entry.category.empty())
			draw(entry);
		else if (std::ranges::find(categories, entry.category) == categories.end())
			categories.push_back(entry.category);

	for (const std::string_view category : categories)
		if (ImGui::BeginMenu(ToText(category).c_str()))
		{
			for (const SceneObjects::Entry& entry : entries)
				if (entry.category == category)
					draw(entry);

			ImGui::EndMenu();
		}
}

bool EditorApplication::UpdateBrushes(DirectX::XMFLOAT2 point, float deltaTime)
{
	Input& input = window.input;

	if (!m_terrain.tool.IsActive())
		return false;

	const bool isControl = input.GetKey(VK_CONTROL);
	const bool isShift = input.GetKey(VK_SHIFT);

	if (const float wheel = input.GetMouseWheel(); wheel != 0.0f && (isControl || isShift) && !input.IsMouseCaptured())
		m_terrain.ChangeByWheel(wheel, isControl, isShift);

	const ScreenView view = GetScreenView();

	// the camera has no matrices before the first update of the scene
	if (view.projection._11 == 0.0f)
		return true;

	BrushInput brush;
	brush.point = point;
	brush.isPressed = input.GetKeyDown(VK_LBUTTON) && !input.IsMouseCaptured();
	brush.isDown = input.GetKey(VK_LBUTTON);
	brush.isCancelled = input.GetKeyDown(VK_ESCAPE) || input.GetKeyDown(VK_RBUTTON);
	brush.isInverted = isShift;
	brush.isFree = !input.IsMouseCaptured();
	brush.deltaTime = deltaTime;

	m_terrain.tool.Update(*m_document, view, brush);

	return true;
}

void EditorApplication::DrawEditItems(DirectX::XMFLOAT2 point)
{
	const bool isSelected = !m_document->GetSelection().empty();

	if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, isSelected))
		Defer([this]() { Duplicate(); });

	if (ImGui::MenuItem("Copy", "Ctrl+C", false, isSelected))
		Defer([this]() { m_clipboard.Copy(*m_document); });

	if (ImGui::MenuItem("Paste", "Ctrl+V", false, !m_clipboard.IsEmpty()))
		Defer([this]() { Paste(); });

	if (ImGui::MenuItem("Group", "Ctrl+G", false, isSelected))
		Defer([this]() { EditorObjects::Group(*m_document); });

	if (ImGui::MenuItem("Delete", "Del", false, isSelected))
		Defer([this]() { Delete(); });

	m_assetTools->DrawEditItems();

	// the menu of the bar has one of its own
	if (ImGui::IsWindowAppearing())
		m_contextPoint = point;
}

void EditorApplication::Create(const std::string& name, DirectX::XMFLOAT2 point, std::string asset)
{
	const ScreenView view = GetScreenView();

	if (view.projection._11 == 0.0f)
		return;

	const DirectX::XMFLOAT3 surface = FindSurface(m_picker, scene, view, point, [this](Entity entity) { return m_document->IsListed(entity); });

	if (EditorObjects::Create(*m_document, name, surface, std::move(asset)))
	{
		m_settling = Settling{ m_document->GetSelection(), surface.y + EditorObjects::GetHeight(name) };

		if (!m_document->GetSelection().empty())
			m_treePanel.ScrollTo(*m_document, m_document->GetSelection().back());
	}
}

void EditorApplication::Settle()
{
	if (!m_settling)
		return;

	// empties, lights and the like were made at their height already, only meshes are moved
	if (EditorObjects::Settle(*m_document, m_settling->ids, m_settling->height) || ++m_settling->frames >= maxSettlingFrames)
	{
		m_settling.reset();
		m_framesToLook = 2;
	}
}

void EditorApplication::Delete()
{
	if (m_document->GetSelection().empty())
		return;

	m_deleteLosses = m_document->DescribeDeleteLosses();

	if (m_deleteLosses.empty())
		m_document->Delete();
}

void EditorApplication::Paste()
{
	if (m_clipboard.Paste(*m_document))
		m_framesToLook = 2;
}

void EditorApplication::Duplicate()
{
	if (EditorObjects::Duplicate(*m_document))
		m_framesToLook = 2;
}

void EditorApplication::DrawViewportMenu()
{
	if (m_menuPoint)
	{
		m_contextPoint = *m_menuPoint;
		ImGui::SetNextWindowPos(ImVec2(m_menuPoint->x, m_menuPoint->y));
		ImGui::OpenPopup(viewportMenu);
		m_menuPoint.reset();
	}

	if (!ImGui::BeginPopup(viewportMenu))
		return;

	const DirectX::XMFLOAT2 point = m_contextPoint;

	if (ImGui::BeginMenu("Create"))
	{
		DrawCreateMenu(point);
		ImGui::EndMenu();
	}

	ImGui::Separator();
	DrawEditItems(point);

	ImGui::EndPopup();
}

void EditorApplication::DrawAssetPicker()
{
	if (!m_choice)
		return;

	if (m_isChoiceNew)
		ImGui::OpenPopup(pickerName);

	ImGui::SetNextWindowSize(ImVec2(620.0f, 420.0f), ImGuiCond_Appearing);

	if (!ImGui::BeginPopupModal(pickerName))
		return;

	if (m_isChoiceNew)
	{
		ImGui::SetKeyboardFocusHere();
		m_isChoiceNew = false;
	}

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##search", "Search", &m_choiceSearch);

	bool isClosed = false;

	if (ImGui::BeginChild("assets", ImVec2(0.0f, -ImGui::GetFrameHeightWithSpacing())))
	{
		bool hasOne = false;

		for (const AssetInfo& asset : m_assets)
		{
			if (asset.type != m_choice->type || (!m_choiceSearch.empty() && !ContainsText(asset.path, m_choiceSearch)))
				continue;

			hasOne = true;
			ImGui::PushID(static_cast<int>(asset.id.GetValue()));

			if (ImGui::Selectable(asset.path.c_str()))
			{
				Defer([this, name = m_choice->name, point = m_choice->point, path = asset.path]() { Create(name, point, path); });
				isClosed = true;
			}

			ImGui::PopID();
		}

		if (!hasOne)
			ImGui::TextDisabled("No such assets are imported");
	}

	ImGui::EndChild();

	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		isClosed = true;

	if (isClosed)
	{
		m_choice.reset();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void EditorApplication::DrawDeleteQuestion()
{
	if (!m_deleteLosses.empty() && !ImGui::IsPopupOpen(deleteQuestion))
		ImGui::OpenPopup(deleteQuestion);

	if (!ImGui::BeginPopupModal(deleteQuestion, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::TextUnformatted("An undo of this delete would not bring back:");

	for (size_t i = 0; i < (std::min)(m_deleteLosses.size(), size_t(16)); i++)
		ImGui::BulletText("%s", m_deleteLosses[i].c_str());

	bool isClosed = false;

	if (ImGui::Button("Delete anyway"))
	{
		Defer([this]() { m_document->Delete(); });
		isClosed = true;
	}

	ImGui::SameLine();

	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		isClosed = true;

	if (isClosed)
	{
		m_deleteLosses.clear();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void EditorApplication::DrawGizmoBar()
{
	ImGui::Separator();

	const auto mode = [this](const char* label, GizmoMode value, const char* tip)
		{
			if (ImGui::RadioButton(label, m_gizmo.mode == value))
				m_gizmo.mode = value;

			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", tip);
		};

	mode("Move", GizmoMode::Move, "W");
	mode("Rotate", GizmoMode::Rotate, "E");
	mode("Scale", GizmoMode::Scale, "R");

	ImGui::Separator();

	if (ImGui::SmallButton(m_gizmo.isLocal ? "Local" : "World"))
		m_gizmo.isLocal = !m_gizmo.isLocal;

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Axes of the handles (X). Scale always uses those of the entity");

	if (ImGui::SmallButton(m_gizmo.isAroundEach ? "Each" : "Middle"))
		m_gizmo.isAroundEach = !m_gizmo.isAroundEach;

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Several turn and scale around their middle or each around itself (C)");

	if (ImGui::BeginMenu("Snap"))
	{
		ImGui::TextDisabled("Steps while Ctrl is held");
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat("move", &m_gizmo.moveStep, 0.01f, 0.01f, 100.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat("rotate", &m_gizmo.rotateStep, 0.5f, 1.0f, 90.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat("scale", &m_gizmo.scaleStep, 0.01f, 0.01f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::EndMenu();
	}
}

void EditorApplication::HandleEditKeys()
{
	Input& input = window.input;

	if (input.GetKey(VK_CONTROL))
	{
		if (input.GetKeyDown(KEY_D))
			Defer([this]() { Duplicate(); });
		else if (input.GetKeyDown(KEY_C))
			Defer([this]() { m_clipboard.Copy(*m_document); });
		else if (input.GetKeyDown(KEY_V))
			Defer([this]() { Paste(); });
		else if (input.GetKeyDown(KEY_G))
			Defer([this]() { EditorObjects::Group(*m_document); });

		return;
	}

	if (input.GetKeyDown(VK_DELETE))
		Defer([this]() { Delete(); });
	else if (input.GetKeyDown(KEY_W))
		m_gizmo.mode = GizmoMode::Move;
	else if (input.GetKeyDown(KEY_E))
		m_gizmo.mode = GizmoMode::Rotate;
	else if (input.GetKeyDown(KEY_R))
		m_gizmo.mode = GizmoMode::Scale;
	else if (input.GetKeyDown(KEY_X))
		m_gizmo.isLocal = !m_gizmo.isLocal;
	else if (input.GetKeyDown(KEY_C))
		m_gizmo.isAroundEach = !m_gizmo.isAroundEach;
}
