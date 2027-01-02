#include "EditorUiWorkspace.h"

#include "EditorDialogs.h"

#include "Macros/KeyMacros.h"
#include "System/Input.h"

#include <imgui.h>
#include <imgui_internal.h> // the free middle of the dock space

#include <algorithm>
#include <cmath>
#include <format>

using EditorUiEditing::Kind;
using EditorUiLayout::Handle;

namespace
{
	constexpr size_t none = UiSource::none;

	constexpr const char* contextName = "uiElement";

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	ImVec2 ToVector(EditorUiLayout::Point point)
	{
		return { point.x, point.y };
	}
}

EditorUiWorkspace::EditorUiWorkspace(UiSystem& ui, std::filesystem::path settingsFolder, Services services)
	:
	m_services(std::move(services)),
	m_preview(ui, std::move(settingsFolder)),
	m_ui(ui)
{

}

bool EditorUiWorkspace::IsUiFile(const std::filesystem::path& path)
{
	return _wcsicmp(path.extension().c_str(), L".rml") == 0;
}

bool EditorUiWorkspace::IsActive() const
{
	return m_isActive && m_document.IsOpen();
}

void EditorUiWorkspace::SetActive(bool isActive)
{
	m_isActive = isActive;

	if (!IsActive())
	{
		m_canvas.Reset();
		m_preview.SetShown(false);
		m_ui.SetView(std::nullopt);
	}
}

bool EditorUiWorkspace::IsOpen() const
{
	return m_document.IsOpen();
}

bool EditorUiWorkspace::IsModified() const
{
	return m_document.IsModified();
}

const EditorUiDocument& EditorUiWorkspace::GetDocument() const
{
	return m_document;
}

void EditorUiWorkspace::RequestDiscard(std::function<void()> action)
{
	if (!IsModified())
	{
		m_services.defer(std::move(action));
		return;
	}

	SetActive(true);
	m_pending = std::move(action);
	m_question = Question::Discard;
}

void EditorUiWorkspace::Load(const std::filesystem::path& path)
{
	std::string problem;

	if (!m_document.Open(path, problem))
	{
		m_services.report(problem);
		return;
	}

	m_canvas.Reset();
	m_target.reset();
	m_texts.clear();
	m_changedOnDisk.clear();
	m_search.clear();
	m_collapsed.clear();
	SetActive(true);
	m_services.saved(m_document.GetPath());
}

void EditorUiWorkspace::Open(const std::filesystem::path& path)
{
	// the open one stays with its history
	if (m_document.IsOpen() && !m_document.GetPath().empty() && _wcsicmp(m_document.GetPath().c_str(), path.c_str()) == 0)
	{
		SetActive(true);
		return;
	}

	RequestDiscard([this, path = path]() { Load(path); });
}

void EditorUiWorkspace::New(const std::filesystem::path& folder)
{
	RequestDiscard([this, folder = folder]()
		{
			m_document.New(folder);
			m_canvas.Reset();
			m_target.reset();
			m_texts.clear();
			m_changedOnDisk.clear();
			SetActive(true);
		});
}

void EditorUiWorkspace::Save(std::function<void()> then)
{
	if (m_document.GetPath().empty())
	{
		SaveAs(std::move(then));
		return;
	}

	m_afterSave = std::move(then);

	// someone else wrote one of the files
	if (const std::vector<std::filesystem::path> changed = m_document.GetChangedOnDisk(); !changed.empty())
	{
		m_changedOnDisk = changed;
		m_savePath = m_document.GetPath();
		m_question = Question::Overwrite;
		SetActive(true);
		return;
	}

	SaveTo(m_document.GetPath());
}

void EditorUiWorkspace::SaveAs(std::function<void()> then)
{
	// a cancelled dialog keeps the document
	if (const std::optional<std::filesystem::path> path = EditorDialogs::SaveDocument(m_services.window, m_document.GetFolder()))
	{
		m_afterSave = std::move(then);
		SaveTo(*path);
	}
}

void EditorUiWorkspace::SaveTo(const std::filesystem::path& path)
{
	const std::function<void()> then = std::exchange(m_afterSave, {});
	std::string problem;

	if (!m_document.SaveAs(path, problem))
	{
		m_services.report(problem);
		return;
	}

	m_changedOnDisk.clear();
	m_services.saved(m_document.GetPath());

	if (then)
		m_services.defer(then);
}

void EditorUiWorkspace::Undo()
{
	m_document.Undo();
}

void EditorUiWorkspace::Redo()
{
	m_document.Redo();
}

void EditorUiWorkspace::Later(std::function<void()> change)
{
	m_changes.push_back(std::move(change));
}

void EditorUiWorkspace::Update(unsigned int dockSpace, const Input& input, float deltaTime)
{
	if (!IsActive())
		return;

	// what others write into the files
	m_diskTime += deltaTime;

	if (m_diskTime > 1.0f && m_question == Question::None)
	{
		m_diskTime = 0.0f;

		if (std::vector<std::filesystem::path> changed = m_document.GetChangedOnDisk(); !changed.empty() && changed != m_changedOnDisk)
		{
			m_changedOnDisk = std::move(changed);
			m_question = Question::Reload;
		}
	}

	if (const ImGuiDockNode* node = dockSpace != 0 ? ImGui::DockBuilderGetCentralNode(dockSpace) : nullptr)
		m_area = { node->Pos.x, node->Pos.y, node->Size.x, node->Size.y };

	if (m_area.width < 1.0f || m_area.height < 1.0f)
		return;

	m_view = EditorUiLayout::Fit(m_area, EditorUiLayout::resolutions[m_resolution], 16.0f);
	m_view.takesInput = m_reacts;

	m_ui.SetView(m_view);
	m_preview.SetBackdrop(m_hasBackdrop);
	m_preview.SetShown(true);
	m_preview.Refresh(m_document);

	m_wasDragging = m_canvas.IsDragging();
	UpdateCanvas(input);

	// a drag changed it
	m_preview.Refresh(m_document);

	for (const std::string& message : m_preview.TakeMessages())
		m_services.report(std::format("{}: {}", m_document.GetName(), message));
}

void EditorUiWorkspace::UpdateCanvas(const Input& input)
{
	if (m_reacts || !m_preview.IsLoaded())
	{
		m_canvas.Reset();
		return;
	}

	const POINTS mouse = input.GetMousePosition();
	const EditorUiLayout::Point window = { static_cast<float>(mouse.x), static_cast<float>(mouse.y) };
	const bool isFree = !input.IsMouseCaptured() && EditorUiLayout::IsInside(m_area, window) && m_question == Question::None;

	EditorUiCanvas::Input canvas;
	canvas.point = EditorUiLayout::ToLayout(m_view, window);
	canvas.isPressed = isFree && input.GetKeyDown(VK_LBUTTON);
	canvas.isDown = input.GetKey(VK_LBUTTON);
	canvas.isCancelled = input.GetKeyDown(VK_ESCAPE) || (m_canvas.IsDragging() && input.GetKeyDown(VK_RBUTTON));
	canvas.step = input.GetKey(VK_CONTROL) ? 8.0f : 1.0f;
	canvas.handleRadius = 6.0f / m_view.scale;
	canvas.dragThreshold = 4.0f / m_view.scale;

	m_canvas.Update(m_document, m_preview, canvas);

	if (isFree && !m_canvas.IsDragging() && input.GetKeyDown(VK_RBUTTON))
	{
		m_document.Select(m_preview.Pick(m_document.GetSource(), canvas.point));
		m_scrollsTree = true;
		ImGui::OpenPopup(contextName);
	}

	if (canvas.isPressed)
		m_scrollsTree = true;
}

void EditorUiWorkspace::HandleKeys(const Input& input)
{
	if (!IsActive() || input.IsKeyboardCaptured() || m_question != Question::None || m_wasDragging || m_canvas.IsDragging())
		return;

	const bool isControl = input.GetKey(VK_CONTROL);
	const bool isShift = input.GetKey(VK_SHIFT);
	const size_t selected = m_document.GetSelected();

	if (isControl && input.GetKeyDown(KEY_Z))
		Later([this, isShift]() { isShift ? Redo() : Undo(); });
	else if (isControl && input.GetKeyDown(KEY_Y))
		Later([this]() { Redo(); });
	else if (isControl && input.GetKeyDown(KEY_S))
		m_services.defer([this, isShift]() { isShift ? SaveAs() : Save(); });
	else if (isControl && input.GetKeyDown(KEY_D) && selected != none)
		Later([this, selected]() { EditorUiEditing::Duplicate(m_document, selected); });
	else if (input.GetKeyDown(VK_DELETE) && selected != none)
		Later([this, selected]() { EditorUiEditing::Remove(m_document, selected); });
	else if (input.GetKeyDown(VK_ESCAPE) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup))
		m_document.Select(none);
	else if (!m_reacts && selected != none)
	{
		const float step = isShift ? 8.0f : 1.0f;
		const float dx = input.GetKeyRepeated(VK_RIGHT) ? 1.0f : input.GetKeyRepeated(VK_LEFT) ? -1.0f : 0.0f;
		const float dy = input.GetKeyRepeated(VK_DOWN) ? 1.0f : input.GetKeyRepeated(VK_UP) ? -1.0f : 0.0f;

		if (dx != 0.0f || dy != 0.0f)
			Later([this, dx, dy, step]() { m_canvas.Nudge(m_document, m_preview, dx, dy, step); });
	}
}

void EditorUiWorkspace::DrawModeBar()
{
	if (!m_document.IsOpen())
		return;

	ImGui::Separator();

	if (ImGui::MenuItem("Scene", nullptr, !IsActive()))
		SetActive(false);

	const std::string name = m_document.GetName() + (IsModified() ? "*" : "") + "###uiDocument";

	if (ImGui::MenuItem(name.c_str(), nullptr, IsActive()))
		SetActive(true);

	if (!IsActive())
		return;

	ImGui::Separator();
	ImGui::SetNextItemWidth(170.0f);

	if (ImGui::BeginCombo("##resolution", EditorUiLayout::resolutions[m_resolution].label))
	{
		for (size_t i = 0; i < std::size(EditorUiLayout::resolutions); i++)
			if (ImGui::Selectable(EditorUiLayout::resolutions[i].label, i == m_resolution))
				m_resolution = i;

		ImGui::EndCombo();
	}

	ImGui::Text("%.0f%%", m_view.scale * 100.0f);
	ImGui::Checkbox("Background", &m_hasBackdrop);
	ImGui::Checkbox("React", &m_reacts);

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("The document takes mouse and keys as in a game, clicks don't select");
}

void EditorUiWorkspace::DrawMenus()
{
	const size_t selected = m_document.GetSelected();
	const bool isMovable = selected != none && EditorUiEditing::IsMovable(m_document.GetSource(), selected);

	if (ImGui::BeginMenu("Edit"))
	{
		if (ImGui::MenuItem("Undo", "Ctrl+Z", false, m_document.CanUndo()))
			Later([this]() { Undo(); });

		if (ImGui::MenuItem("Redo", "Ctrl+Y", false, m_document.CanRedo()))
			Later([this]() { Redo(); });

		ImGui::Separator();

		if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, isMovable))
			Later([this, selected]() { EditorUiEditing::Duplicate(m_document, selected); });

		if (ImGui::MenuItem("Wrap in a panel", nullptr, false, isMovable))
			Later([this, selected]() { EditorUiEditing::Wrap(m_document, selected); });

		if (ImGui::MenuItem("Delete", "Del", false, isMovable))
			Later([this, selected]() { EditorUiEditing::Remove(m_document, selected); });

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Add"))
	{
		for (int kind = 0; kind <= static_cast<int>(Kind::List); kind++)
			if (ImGui::MenuItem(EditorUiEditing::GetLabel(static_cast<Kind>(kind))))
				Later([this, selected, kind]() { EditorUiEditing::Add(m_document, selected, static_cast<Kind>(kind)); });

		ImGui::EndMenu();
	}
}

void EditorUiWorkspace::DrawElementMenu(size_t element)
{
	const bool isMovable = EditorUiEditing::IsMovable(m_document.GetSource(), element);

	if (ImGui::BeginMenu("Add"))
	{
		for (int kind = 0; kind <= static_cast<int>(Kind::List); kind++)
			if (ImGui::MenuItem(EditorUiEditing::GetLabel(static_cast<Kind>(kind))))
				Later([this, element, kind]() { EditorUiEditing::Add(m_document, element, static_cast<Kind>(kind)); });

		ImGui::EndMenu();
	}

	if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, isMovable))
		Later([this, element]() { EditorUiEditing::Duplicate(m_document, element); });

	if (ImGui::MenuItem("Wrap in a panel", nullptr, false, isMovable))
		Later([this, element]() { EditorUiEditing::Wrap(m_document, element); });

	if (ImGui::MenuItem("Delete", "Del", false, isMovable))
		Later([this, element]() { EditorUiEditing::Remove(m_document, element); });

	if (ImGui::MenuItem("Select parent", nullptr, false, isMovable))
		Later([this, element]()
			{
				m_document.Select(m_document.GetSource().GetElements()[element].parent);
				m_scrollsTree = true;
			});
}

void EditorUiWorkspace::DrawContextMenu()
{
	if (!ImGui::BeginPopup(contextName))
		return;

	if (const size_t selected = m_document.GetSelected(); selected != none)
		DrawElementMenu(selected);

	ImGui::EndPopup();
}

void EditorUiWorkspace::DrawMarks()
{
	ImDrawList& list = *ImGui::GetBackgroundDrawList();

	const auto toWindow = [this](const UiBounds& bounds) { return EditorUiLayout::ToWindow(m_view, bounds); };

	const auto rectangle = [&list](const UiBounds& bounds, ImU32 color, float thickness)
		{
			list.AddRect({ bounds.x, bounds.y }, { bounds.x + bounds.width, bounds.y + bounds.height }, color, 0.0f, 0, thickness);
		};

	// the edge of the output of the game
	rectangle(toWindow({ 0.0f, 0.0f, static_cast<float>(m_view.width), static_cast<float>(m_view.height) }), IM_COL32(120, 130, 150, 160), 1.0f);

	if (m_reacts || !m_preview.IsLoaded())
		return;

	const UiSource& source = m_document.GetSource();
	const size_t selected = m_document.GetSelected();

	const ImVec2 mouse = ImGui::GetMousePos();

	if (!ImGui::GetIO().WantCaptureMouse && EditorUiLayout::IsInside(m_area, { mouse.x, mouse.y }) && !m_canvas.IsDragging())
		if (const size_t over = m_preview.Pick(source, EditorUiLayout::ToLayout(m_view, { mouse.x, mouse.y })); over != selected && over != none)
			if (const UiElement element = m_preview.FindElement(over))
				rectangle(toWindow(element.GetBounds()), IM_COL32(150, 215, 255, 200), 1.0f);

	// all rows of a data-for, which share their template
	for (const UiElement& element : m_preview.FindElements(selected))
	{
		const UiBox box = element.GetBox();

		// a band between an outer and an inner rectangle
		const auto grow = [](const UiBounds& b, const float (&edges)[4], float sign)
			{
				return UiBounds{ b.x - edges[3] * sign, b.y - edges[0] * sign,
					b.width + (edges[1] + edges[3]) * sign, b.height + (edges[0] + edges[2]) * sign };
			};

		const UiBounds padding = grow(box.border, box.borderWidth, -1.0f);

		rectangle(toWindow(grow(box.border, box.margin, 1.0f)), IM_COL32(255, 170, 60, 150), 1.0f);
		rectangle(toWindow(grow(padding, box.padding, -1.0f)), IM_COL32(100, 220, 130, 170), 1.0f);
		rectangle(toWindow(box.border), IM_COL32(255, 140, 20, 255), 2.0f);
	}

	if (selected != none && m_preview.IsAbsolute(selected))
		if (const UiElement element = m_preview.FindElement(selected))
			for (const auto& [handle, point] : EditorUiLayout::GetHandles(toWindow(element.GetBounds())))
			{
				list.AddRectFilled({ point.x - 4.0f, point.y - 4.0f }, { point.x + 4.0f, point.y + 4.0f }, IM_COL32(255, 255, 255, 255));
				list.AddRect({ point.x - 4.0f, point.y - 4.0f }, { point.x + 4.0f, point.y + 4.0f }, IM_COL32(255, 140, 20, 255));
			}

	if (const std::optional<EditorUiLayout::Place>& place = m_canvas.GetPlace())
	{
		const UiBounds from = toWindow({ place->from.x, place->from.y, 0.0f, 0.0f });
		const UiBounds to = toWindow({ place->to.x, place->to.y, 0.0f, 0.0f });

		list.AddLine(ToVector({ from.x, from.y }), ToVector({ to.x, to.y }), IM_COL32(60, 230, 255, 255), 3.0f);
	}
}

void EditorUiWorkspace::Draw(const std::vector<AssetInfo>& assets)
{
	if (IsActive())
	{
		// before the panels, whose windows go over them
		DrawMarks();
		DrawContextMenu();

		// a layout of before these windows were there has no place for them: they take those of the scene
		const auto dockBeside = [](const char* name, const char* sibling)
			{
				if (ImGui::FindWindowSettingsByID(ImHashStr(name)) != nullptr)
					return;

				if (const ImGuiWindow* window = ImGui::FindWindowByName(sibling); window != nullptr && window->DockId != 0)
					ImGui::SetNextWindowDockID(window->DockId, ImGuiCond_FirstUseEver);
			};

		dockBeside(treeName, "Scene");
		DrawTree();
		dockBeside(inspectorName, "Inspector");
		DrawInspector(assets);
		dockBeside(samplesName, "Issues");
		DrawSamples();
	}

	DrawQuestions();
	CommitGoneField();

	for (const std::function<void()>& change : std::exchange(m_changes, {}))
		change();
}

void EditorUiWorkspace::DrawSamples()
{
	if (!ImGui::Begin(samplesName))
	{
		ImGui::End();
		return;
	}

	const std::vector<UiPreviewModelInfo> models = m_preview.GetModels();

	if (models.empty())
		ImGui::TextDisabled("The document reads nothing of a game (data-model)");

	// a field for a value of any type, which 'set' gets once it was changed
	const auto edit = [this](const char* label, UiValue value, const std::function<void(const UiValue&)>& set)
		{
			bool isChanged = false;

			if (bool* flag = std::get_if<bool>(&value))
				isChanged = ImGui::Checkbox(label, flag);
			else if (std::int64_t* integer = std::get_if<std::int64_t>(&value))
				isChanged = ImGui::DragScalar(label, ImGuiDataType_S64, integer);
			else if (double* number = std::get_if<double>(&value))
				isChanged = ImGui::DragScalar(label, ImGuiDataType_Double, number, 0.5f);
			else
				CommitText(label, std::get<std::string>(value), [set](const std::string& text) { set(UiValue(text)); });

			if (isChanged)
				Later([set, value]() { set(value); });
		};

	for (const UiPreviewModelInfo& model : models)
	{
		if (!ImGui::CollapsingHeader(model.name.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
			continue;

		ImGui::PushID(model.name.c_str());

		for (const UiPreviewValue& value : model.values)
		{
			ImGui::SetNextItemWidth(220.0f);
			edit(value.name.c_str(), value.value,
				[this, model = model.name, name = value.name](const UiValue& changed) { m_preview.SetValue(model, name, changed); });
		}

		for (const UiPreviewList& list : model.lists)
		{
			ImGui::PushID(list.name.c_str());

			int rows = static_cast<int>(list.rows.size());
			ImGui::SetNextItemWidth(80.0f);

			if (ImGui::DragInt(std::format("rows of {}", list.name).c_str(), &rows, 0.2f, 0, 1000))
				Later([this, model = model.name, name = list.name, rows]() { m_preview.SetListSize(model, name, static_cast<size_t>((std::max)(rows, 0))); });

			// the first ones, a long list is filled by its size
			constexpr size_t maxShown = 8;

			if (!list.columns.empty() && ImGui::BeginTable("cells", static_cast<int>((std::min)(list.columns.size(), static_cast<size_t>(16))),
				ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable))
			{
				for (size_t column = 0; column < (std::min)(list.columns.size(), static_cast<size_t>(16)); column++)
					ImGui::TableSetupColumn(list.columns[column].c_str());

				ImGui::TableHeadersRow();

				for (size_t row = 0; row < (std::min)(list.rows.size(), maxShown); row++)
				{
					ImGui::TableNextRow();

					for (size_t column = 0; column < (std::min)(list.columns.size(), static_cast<size_t>(16)); column++)
					{
						ImGui::TableNextColumn();
						ImGui::PushID(static_cast<int>(row * 16 + column));
						ImGui::SetNextItemWidth(-1.0f);

						edit("##cell", list.rows[row][column], [this, model = model.name, name = list.name, row, key = list.columns[column]](const UiValue& changed)
							{
								m_preview.SetCell(model, name, row, key, changed);
							});

						ImGui::PopID();
					}
				}

				ImGui::EndTable();
			}

			ImGui::PopID();
		}

		for (const std::string& command : model.commands)
			ImGui::BulletText("command %s()", command.c_str());

		ImGui::PopID();
	}

	if (!m_preview.GetCommands().empty())
		ImGui::Text("Last called: %s", m_preview.GetCommands().back().c_str());

	ImGui::End();
}

void EditorUiWorkspace::DrawQuestions()
{
	constexpr const char* names[] = { "", "Unsaved changes of the UI", "Changed on the disk", "A file was changed on the disk" };

	const char* name = names[static_cast<size_t>(m_question)];

	if (m_question == Question::None)
		return;

	if (!ImGui::IsPopupOpen(name))
		ImGui::OpenPopup(name);

	if (!ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	const auto close = [this]()
		{
			m_question = Question::None;
			ImGui::CloseCurrentPopup();
		};

	if (m_question == Question::Discard)
	{
		ImGui::Text("Unsaved changes:");

		for (const std::filesystem::path& path : m_document.GetModifiedFiles())
			ImGui::BulletText("%s", ToText(path.filename()).c_str());

		if (ImGui::Button("Save"))
		{
			// after this frame, since saving may show a dialog. A cancelled or failed save keeps the document
			m_services.defer([this, action = m_pending]() { Save(action); });
			m_pending = {};
			close();
		}

		ImGui::SameLine();

		if (ImGui::Button("Don't save"))
		{
			// the changes are gone, also if the action keeps the document
			std::string problem;

			if (m_document.GetPath().empty())
				m_document.Close();
			else if (!m_document.Reload(problem))
				m_document.Close();

			if (m_pending)
				m_services.defer(m_pending);

			m_pending = {};
			close();
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			m_pending = {};
			close();
		}
	}
	else
	{
		for (const std::filesystem::path& path : m_changedOnDisk)
			ImGui::BulletText("%s", ToText(path).c_str());

		if (m_question == Question::Overwrite)
		{
			ImGui::Text("Saving overwrites what was written there.");

			if (ImGui::Button("Overwrite"))
			{
				m_services.defer([this, path = m_savePath]() { SaveTo(path); });
				close();
			}

			ImGui::SameLine();

			if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
			{
				m_afterSave = {};
				close();
			}
		}
		else
		{
			ImGui::Text(IsModified() ? "Reading it again drops your unsaved changes and the history." : "Reading it again drops the history.");

			if (ImGui::Button("Read again"))
			{
				Later([this]()
					{
						std::string problem;

						if (!m_document.Reload(problem))
							m_services.report(problem);

						m_changedOnDisk.clear();
					});
				close();
			}

			ImGui::SameLine();

			if (ImGui::Button("Keep mine") || ImGui::IsKeyPressed(ImGuiKey_Escape))
				close();
		}
	}

	ImGui::EndPopup();
}
