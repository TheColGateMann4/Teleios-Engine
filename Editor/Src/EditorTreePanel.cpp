#include "EditorTreePanel.h"

#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>

namespace
{
	constexpr const char* dragType = "entity";
}

void EditorTreePanel::ScrollTo(EditorDocument& document, std::uint64_t id)
{
	const Entity entity = document.Find(id);

	if (entity.IsNull())
		return;

	m_tree.Reveal(document.GetScene(), entity);
	m_scrollTo = id;
}

void EditorTreePanel::StartRename(std::uint64_t id)
{
	m_renamed = id;
	m_isRenameNew = true;
}

void EditorTreePanel::Reset()
{
	m_tree = {};
	m_search.clear();
	m_renamed.reset();
	m_scrollTo.reset();
	m_anchor.reset();
}

void EditorTreePanel::Draw(EditorDocument& document, const std::function<void()>& focusSelection, const std::function<void()>& drawEditItems)
{
	if (ImGui::Begin(name))
	{
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##search", "Search", &m_search);
		m_tree.SetSearch(m_search);

		if (ImGui::BeginChild("rows"))
		{
			if (m_renamed && m_isRenameNew)
				ScrollTo(document, *m_renamed);

			const std::vector<EditorTree::Row>& rows = m_tree.Update(document);

			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(rows.size()));

			std::optional<size_t> scrolled;

			if (m_scrollTo)
				if (const auto found = std::ranges::find(rows, *m_scrollTo, &EditorTree::Row::id); found != rows.end())
				{
					scrolled = static_cast<size_t>(found - rows.begin());
					clipper.IncludeItemByIndex(static_cast<int>(*scrolled));
				}

			while (clipper.Step())
				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
				{
					DrawRow(document, rows, static_cast<size_t>(i), focusSelection, drawEditItems);

					if (scrolled == static_cast<size_t>(i))
					{
						if (!ImGui::IsItemVisible())
							ImGui::SetScrollHereY();

						m_scrollTo.reset();
					}
				}

			// dropped below the rows it becomes a root, clicked there nothing stays selected
			const ImVec2 rest = ImGui::GetContentRegionAvail();

			ImGui::InvisibleButton("below", ImVec2((std::max)(rest.x, 1.0f), (std::max)(rest.y, ImGui::GetFrameHeight() * 2.0f)));

			if (ImGui::IsItemClicked())
				document.ClearSelection();

			AcceptDrop(document, std::nullopt);

			if (ImGui::BeginPopupContextItem("belowContext"))
			{
				drawEditItems();
				ImGui::EndPopup();
			}
		}

		ImGui::EndChild();
	}

	ImGui::End();

	if (m_change)
	{
		m_change();
		m_change = nullptr;
	}
}

void EditorTreePanel::DrawRow(EditorDocument& document, const std::vector<EditorTree::Row>& rows, size_t index,
	const std::function<void()>& focusSelection, const std::function<void()>& drawEditItems)
{
	const EditorTree::Row& row = rows[index];

	// destroyed since the rows were made
	if (!document.IsListed(row.entity))
		return;

	const std::string text = document.GetScene().GetDisplayName(row.entity);
	const float indent = ImGui::GetStyle().IndentSpacing * static_cast<float>(row.depth);

	// ImGui indents by the default spacing when given 0
	if (row.depth > 0)
		ImGui::Indent(indent);

	ImGui::PushID(static_cast<int>(row.id));

	if (m_renamed == row.id)
	{
		if (m_isRenameNew)
		{
			m_rename = text;
			ImGui::SetKeyboardFocusHere();
			m_isRenameNew = false;
		}

		ImGui::SetNextItemWidth(-FLT_MIN);
		const bool isEntered = ImGui::InputText("##name", &m_rename, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);

		if (isEntered || ImGui::IsItemDeactivated())
		{
			if (!ImGui::IsKeyPressed(ImGuiKey_Escape))
				m_change = [&document, id = row.id, value = m_rename]() { document.Rename(id, value); };

			m_renamed.reset();
		}
	}
	else
	{
		// rows are not nested in each other, so nothing is pushed which would have to be popped
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;

		if (document.IsSelected(row.id))
			flags |= ImGuiTreeNodeFlags_Selected;

		if (!row.hasChildren)
			flags |= ImGuiTreeNodeFlags_Leaf;

		ImGui::SetNextItemOpen(row.isOpen);

		if (!row.isMatch)
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));

		const bool marked = isMarked && isMarked(row.id);

		if (marked)
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.55f, 0.25f, 1.0f));

		ImGui::TreeNodeEx("##node", flags, marked ? "%s  (outside of the region)" : "%s", text.c_str());

		if (marked)
			ImGui::PopStyleColor();

		if (m_open && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			m_open(row.id);

		if (!row.isMatch)
			ImGui::PopStyleColor();

		if (row.hasChildren && ImGui::IsItemToggledOpen())
			m_tree.SetOpen(row.id, !row.isOpen);
		// on release, so that a drag of several selected ones doesn't select only one first. Not on the arrow
		else if (ImGui::IsItemDeactivated() && ImGui::IsItemHovered() && ImGui::GetMouseDragDelta().x == 0.0f && ImGui::GetMouseDragDelta().y == 0.0f
			&& (!row.hasChildren || ImGui::GetMousePos().x >= ImGui::GetItemRectMin().x + ImGui::GetTreeNodeToLabelSpacing()))
			Click(document, rows, index);

		if (ImGui::BeginDragDropSource())
		{
			ImGui::SetDragDropPayload(dragType, &row.id, sizeof(row.id));

			if (document.IsSelected(row.id) && document.GetSelection().size() > 1)
				ImGui::Text("%zu entities", document.GetSelection().size());
			else
				ImGui::TextUnformatted(text.c_str());

			ImGui::EndDragDropSource();
		}

		AcceptDrop(document, row.id);

		if (acceptDrop)
			acceptDrop(row.id);

		if (ImGui::BeginPopupContextItem("context"))
		{
			if (!document.IsSelected(row.id))
				document.Select(row.id);

			if (ImGui::MenuItem("Rename", "F2"))
				StartRename(row.id);

			if (ImGui::MenuItem("Look at", "F"))
				focusSelection();

			const bool hasParent = !document.GetScene().GetRegistry().Get<HierarchyComponent>(row.entity).parent.IsNull();

			if (ImGui::MenuItem("Move to the top", nullptr, false, hasParent))
				m_change = [&document]() { document.Reparent(document.GetSelection(), std::nullopt); };

			if (ImGui::MenuItem("Select children", nullptr, false, row.hasChildren))
			{
				std::vector<std::uint64_t> children;

				for (const Entity child : document.GetScene().GetRegistry().Get<HierarchyComponent>(row.entity).children)
					if (document.IsListed(child))
						children.push_back(document.GetScene().GetRegistry().Get<IdComponent>(child).id);

				m_tree.SetOpen(row.id, true);
				document.SetSelection(std::move(children));
			}

			ImGui::Separator();
			drawEditItems();

			ImGui::EndPopup();
		}
	}

	ImGui::PopID();

	if (row.depth > 0)
		ImGui::Unindent(indent);
}

void EditorTreePanel::Click(EditorDocument& document, const std::vector<EditorTree::Row>& rows, size_t index)
{
	const std::uint64_t id = rows[index].id;

	if (ImGui::GetIO().KeyShift && m_anchor)
	{
		const auto anchor = std::ranges::find(rows, *m_anchor, &EditorTree::Row::id);

		if (anchor != rows.end())
		{
			const size_t first = static_cast<size_t>(anchor - rows.begin());
			std::vector<std::uint64_t> ids;

			for (size_t i = (std::min)(first, index); i <= (std::max)(first, index); i++)
				ids.push_back(rows[i].id);

			document.SetSelection(std::move(ids));
			return;
		}
	}

	if (ImGui::GetIO().KeyCtrl)
		document.ToggleSelection(id);
	else
		document.Select(id);

	m_anchor = id;
}

void EditorTreePanel::AcceptDrop(EditorDocument& document, std::optional<std::uint64_t> parent)
{
	if (!ImGui::BeginDragDropTarget())
		return;

	if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(dragType, ImGuiDragDropFlags_AcceptBeforeDelivery))
	{
		const std::uint64_t dragged = *static_cast<const std::uint64_t*>(payload->Data);

		// all selected ones move together if one of them is dragged
		std::vector<std::uint64_t> ids = document.IsSelected(dragged) ? document.GetSelection() : std::vector<std::uint64_t>{ dragged };
		std::vector<Entity> entities;

		for (const std::uint64_t id : ids)
			if (const Entity entity = document.Find(id); !entity.IsNull())
				entities.push_back(entity);

		const std::string problem = GetReparentProblem(document.GetScene(), entities, parent ? document.Find(*parent) : Entity());

		// why it can't be dropped here
		if (!problem.empty())
			ImGui::SetTooltip("%s", problem.c_str());
		else if (payload->IsDelivery())
			m_change = [&document, ids = std::move(ids), parent]() { document.Reparent(ids, parent); };
	}

	ImGui::EndDragDropTarget();
}
