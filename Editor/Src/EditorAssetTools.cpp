#include "EditorAssetTools.h"

#include "EditorMaterials.h"

#include "Assets/AssetLibrary.h"
#include "Error/ErrorHandler.h"
#include "Scene/Scene.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/PrefabComponent.h"
#include "System/ContentPaths.h"

#include <imgui.h>
#include <imgui_internal.h> // which window is under the mouse

#include <format>

namespace
{
	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	std::filesystem::path GetImporter()
	{
		std::wstring executable(32768, L'\0');
		executable.resize(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));

		return std::filesystem::path(executable).parent_path() / "AssetImporter.exe";
	}
}

EditorAssetTools::EditorAssetTools(Host host)
	:
	m_host(std::move(host))
{

}

void EditorAssetTools::Update()
{
	m_thumbnails.Update();

	const std::vector<std::function<void()>> changes = std::exchange(m_changes, {});

	for (const std::function<void()>& change : changes)
		change();

	for (std::string& line : m_import.Poll())
		if (!line.empty())
			m_host.document().Report("Import: " + std::move(line));

	if (m_wasImporting && !m_import.IsRunning())
		FinishImport();

	m_wasImporting = m_import.IsRunning();

	// files may have been copied into the project while another program was used
	const bool isFocused = GetForegroundWindow() == m_host.window;

	if ((isFocused && !m_wasFocused) || m_host.project().root != m_scannedRoot)
		FindNewFiles();

	m_wasFocused = isFocused;
}

void EditorAssetTools::Draw()
{
	if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		m_gesture++;

	DrawMaterials();
	DrawAssets();

	// released over the scene
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();

	if (payload != nullptr && payload->IsDataType(dragType) && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
	{
		const ImVec2 mouse = ImGui::GetMousePos();

		if (IsOverScene({ mouse.x, mouse.y }))
			Change([this, point = DirectX::XMFLOAT2(mouse.x, mouse.y), dropped = *static_cast<const EditorAssets::Payload*>(payload->Data)]()
				{ Drop(point, dropped); });
	}
}

void EditorAssetTools::Reset()
{
	m_changes.clear();
	m_material.clear();
	m_removed.clear();
	m_editedPath.clear();
	m_isRenaming = false;
	m_users.clear();
	m_usersRevision.reset();
	m_materialsRevision.reset();
	m_foldersFor.reset();
	m_afterImport = {};
}

void EditorAssetTools::Change(std::function<void()> change)
{
	m_changes.push_back(std::move(change));
}

bool EditorAssetTools::IsOverScene(DirectX::XMFLOAT2 point) const
{
	ImGuiWindow* hovered = nullptr;
	ImGui::FindHoveredWindowEx(ImVec2(point.x, point.y), false, &hovered, nullptr);

	return hovered == nullptr;
}

bool EditorAssetTools::Drop(DirectX::XMFLOAT2 point, const EditorAssets::Payload& payload)
{
	return EditorAssets::DropOnView(m_host.document(), *m_host.picker, m_host.view(), point, payload, m_host.create);
}

void EditorAssetTools::AcceptTreeDrop(std::uint64_t id)
{
	if (!ImGui::BeginDragDropTarget())
		return;

	if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(dragType))
		Change([this, id, dropped = *static_cast<const EditorAssets::Payload*>(payload->Data)]()
			{ EditorAssets::DropOnEntity(m_host.document(), id, dropped); });

	ImGui::EndDragDropTarget();
}

bool EditorAssetTools::DrawField(const std::string& component, const EditorField& field)
{
	const std::string& path = field.field.path;

	if (component != "MaterialList" || !path.starts_with("materials[") || field.field.value.kind != ValueKind::String)
		return false;

	const size_t mesh = std::stoull(path.substr(path.find('[') + 1));
	const std::string& current = field.field.value.text;
	const float button = ImGui::CalcTextSize("Edit").x + ImGui::GetStyle().FramePadding.x * 2.0f;

	ImGui::SetNextItemWidth(-(button + ImGui::GetStyle().ItemInnerSpacing.x));

	if (ImGui::BeginCombo("##material", EditorMaterials::GetLabel(current).c_str(), ImGuiComboFlags_HeightLarge))
	{
		if (ImGui::IsWindowAppearing())
		{
			m_pickerSearch.clear();
			ImGui::SetKeyboardFocusHere();
		}

		ImGui::SetNextItemWidth(-FLT_MIN);

		char search[128] = {};
		m_pickerSearch.copy(search, sizeof(search) - 1);

		if (ImGui::InputTextWithHint("##search", "Search", search, sizeof(search)))
			m_pickerSearch = search;

		for (const std::string& name : EditorMaterials::GetChoices(m_host.document().GetScene(), current))
		{
			const std::string label = EditorMaterials::GetLabel(name);

			if (!m_pickerSearch.empty() && !ContainsText(label, m_pickerSearch))
				continue;

			ImGui::PushID(name.c_str());

			if (ImGui::Selectable(label.c_str(), name == current))
				Change([this, mesh, name]() { EditorMaterials::Assign(m_host.document(), m_host.document().GetSelection(), mesh, name); });

			ImGui::PopID();
		}

		ImGui::EndCombo();
	}

	ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);

	if (ImGui::Button("Edit"))
		ShowMaterial(current);

	return true;
}

void EditorAssetTools::DrawInspectorHeader()
{
	const EditorDocument& document = m_host.document();
	const std::vector<Entity> selected = document.GetSelectedEntities();

	if (selected.size() != 1)
		return;

	const PrefabComponent* prefab = document.GetScene().GetRegistry().TryGet<PrefabComponent>(selected.front());

	if (prefab == nullptr)
		return;

	ImGui::TextDisabled("Instance of %s", prefab->prefab.path.c_str());
	ImGui::SameLine();

	if (ImGui::SmallButton("Show"))
		ShowAsset(prefab->prefab.path, AssetType::Prefab);
}

void EditorAssetTools::DrawEditItems()
{
	const bool canMake = m_host.document().GetSelection().size() == 1 && !m_host.project().root.empty() && !IsImporting();

	if (ImGui::MenuItem("Make a prefab of it", nullptr, false, canMake))
		Change([this]() { MakePrefab(); });
}

std::string EditorAssetTools::MakePrefab()
{
	EditorDocument& document = m_host.document();
	const std::vector<Entity> selected = document.GetSelectedEntities();

	if (selected.size() != 1)
		return {};

	const std::string path = EditorAssets::WritePrefab(document, selected.front(), m_host.project().root);

	if (!path.empty())
		Import(m_host.project().root, { path }, {}, [this, path]() { ShowAsset(path, AssetType::Prefab); });

	return path;
}

std::filesystem::path EditorAssetTools::GetContentTarget(const std::filesystem::path& root) const
{
	const EditorProject& project = m_host.project();

	return root == project.root && !project.contentFolder.empty() ? project.contentFolder : root / "Build" / "Content";
}

void EditorAssetTools::Import(const std::filesystem::path& root, std::vector<std::string> files, const AssetSettings& settings,
	std::function<void()> then)
{
	if (root.empty())
	{
		m_host.document().Report("Nothing can be imported: no folder of a game is open");
		return;
	}

	if (IsImporting())
		return;

	m_importRoot = root;
	m_importContent = GetContentTarget(root);
	m_afterImport = std::move(then);
	m_import.Start(EditorAssets::MakeImport(GetImporter(), root, m_importContent, files, settings));
	m_wasImporting = true;
}

bool EditorAssetTools::IsImporting() const
{
	return m_import.IsRunning();
}

bool EditorAssetTools::HasImportFailed() const
{
	return m_import.HasFailed();
}

void EditorAssetTools::FinishImport()
{
	EditorDocument& document = m_host.document();
	std::error_code error;

	try
	{
		bool isUsed = std::filesystem::equivalent(m_importContent, ContentPaths::GetContentFolder(), error);

		// a project which had no content of its own so far
		if (!isUsed)
		{
			if (const std::string problem = EditorProjects::CheckContent(m_importContent); problem.empty())
			{
				ContentPaths::SetContentFolder(ToText(m_importContent));
				isUsed = true;
			}
			else
				document.Report("The imported files are not used: " + problem);
		}

		if (isUsed)
			AssetLibrary::ReopenShared();
	}
	catch (const ErrorHandler::Exception& exception)
	{
		document.Report(std::format("The imported files can't be opened: {}", exception.what()));
	}
	catch (const std::exception& exception)
	{
		document.Report(std::format("The imported files can't be opened: {}", exception.what()));
	}

	m_host.reloadAssets();
	m_foldersFor.reset();
	m_host.picker->Clear();
	m_thumbnails.Clear();
	document.NotifyChanged();
	FindNewFiles();

	const std::function<void()> then = std::exchange(m_afterImport, {});

	if (then && !m_import.HasFailed())
		then();
}

void EditorAssetTools::FindNewFiles()
{
	m_scannedRoot = m_host.project().root;
	m_newFiles = m_scannedRoot.empty() ? std::vector<std::string>() : EditorAssets::FindNewFiles(m_scannedRoot);
}

void EditorAssetTools::ShowMaterial(const std::string& name)
{
	m_material = name;
	m_materialSearch.clear();
	m_isRenaming = false;
	m_isMaterialShown = true;
}

void EditorAssetTools::ShowAsset(const std::string& path, AssetType type)
{
	m_asset = path;
	m_assetType = type;
	m_assetSearch.clear();
	m_typeFilter = 0;
	m_usersRevision.reset();
	m_isAssetShown = true;
	m_isScrollWanted = true;
}
