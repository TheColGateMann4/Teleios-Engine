#include "EditorApplication.h"

#include "EditorCheck.h"
#include "EditorDialogs.h"
#include "EditorRotation.h"
#include "EditorViewport.h"

#include "Macros/KeyMacros.h"
#include "Scene/ComponentAccess.h"
#include "Scene/ComponentTypes.h"
#include "Scene/EntityFactory.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/UnsavedComponent.h"
#include "System/ContentPaths.h"
#include "System/Log.h"

#include <imgui.h>
#include <imgui_internal.h> // the dock builder, which makes the first layout

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	constexpr const char* issuesName = "Issues";
	constexpr const char* projectName = "Project";
	constexpr const char* questionName = "Unsaved changes";

	constexpr size_t maxMarked = 256; // selected entities which are outlined
	constexpr size_t maxMarkers = 512; // entities without a mesh which are marked

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	// the pose of an entity in the world, from the values of it and its parents
	DirectX::XMMATRIX GetWorld(const Registry& registry, Entity entity)
	{
		DirectX::XMMATRIX world = DirectX::XMMatrixIdentity();

		for (; !entity.IsNull(); entity = registry.Get<HierarchyComponent>(entity).parent)
			world = DirectX::XMMatrixMultiply(world, registry.Get<TransformComponent>(entity).CalculateLocalTransform());

		return world;
	}
}

EditorApplication::EditorApplication(unsigned int width, unsigned int height, EditorProject project, EditorOptions options)
	:
	Application(width, height, "Teleios Editor"),
	m_options(std::move(options)),
	m_project(std::move(project)),
	m_settings(m_options.settingsFolder)
{
	// the editor has its own windows and keys, and the camera only flies while the right button is held
	builtInTools.sceneInspector = false;
	builtInTools.input = false;
	builtInTools.renderer = false;
	builtInTools.profiler = false;
	builtInTools.audio = false;
	builtInTools.escapeKey = false;
	builtInTools.insertKey = false;
	builtInTools.demoKey = false;
	builtInTools.freeCamera = false;

	SetSimulating(false);

	std::error_code error;
	std::filesystem::create_directories(m_options.settingsFolder, error);

	ImguiLayer& imgui = graphics.GetRenderer().GetImguiLayer();
	imgui.SetDocking(true);
	imgui.SetIniFile(ToText(m_options.settingsFolder / "imgui.ini"));

	window.SetCloseHandler([this]() { return HandleClose(); });
}

EditorApplication::~EditorApplication()
{
	window.SetCloseHandler(nullptr);

	m_check.reset();
	m_document.reset();

	// the buses are gone before the scene is
	std::vector<Entity> sources;
	scene.GetRegistry().ForEach<AudioSourceComponent>([&](Entity entity, const AudioSourceComponent&) { sources.push_back(entity); });

	for (const Entity entity : sources)
		scene.GetRegistry().Remove<AudioSourceComponent>(entity);
}

void EditorApplication::InitializeScene()
{
	SceneLoadContext context;
	context.graphics = &graphics;
	context.physics = physics.get();
	context.audio = audio.get();
	context.findBus = [this](std::string_view name) { return FindBus(name); };

	m_document = std::make_unique<EditorDocument>(scene, std::move(context));
	m_document->SetViewCamera([this](Scene&, Entity sceneCamera) { return CreateViewCamera(sceneCamera); });

	LoadProjectTypes();

	std::error_code error;
	const bool isScene = !m_options.open.empty() && !std::filesystem::is_directory(m_options.open, error);

	const bool isOpened = isScene ? m_document->Open(m_options.open) : (m_document->New(), true);

	if (isOpened && !m_options.open.empty() && !m_options.isCheck)
		m_settings.AddRecent(m_options.open);

	if (m_options.isCheck)
		m_check = std::make_unique<EditorCheck>(*this, m_options.pictures, isScene);
}

AudioBus* EditorApplication::FindBus(std::string_view name)
{
	if (name.empty())
		return nullptr;

	auto found = m_buses.find(name);

	if (found == m_buses.end())
		found = m_buses.emplace(std::string(name), audio->CreateBus(std::string(name))).first;

	return found->second.get();
}

void EditorApplication::LoadProjectTypes()
{
	m_assets.clear();

	try
	{
		m_assets = AssetIndex::Load(ContentPaths::GetContentFolder());
		std::ranges::sort(m_assets, {}, &AssetInfo::path);
	}
	catch (const ErrorHandler::Exception& exception)
	{
		m_document->Report(std::format("The list of assets can't be read: {}", exception.what()));
	}

	std::vector<std::string> issues;

	try
	{
		ComponentTypes::RegisterSchema(EditorProjects::LoadTypes(m_project, issues));
	}
	catch (const ErrorHandler::Exception& exception)
	{
		issues.push_back(std::format("The component types of the project can't be used: {}", exception.what()));
	}
	catch (const std::exception& exception)
	{
		issues.push_back(std::format("The component types of the project can't be used: {}", exception.what()));
	}

	for (std::string& issue : issues)
		m_document->Report(std::move(issue));
}

Entity EditorApplication::CreateViewCamera(Entity sceneCamera)
{
	DirectX::XMFLOAT3 position = { 0.0f, 3.0f, -8.0f };
	DirectX::XMFLOAT3 rotation = { 0.3f, 0.0f, 0.0f };
	CameraSettings settings;

	// it starts where the camera of the scene is
	if (!sceneCamera.IsNull())
	{
		DirectX::XMVECTOR scale, quaternion, translation;

		if (DirectX::XMMatrixDecompose(&scale, &quaternion, &translation, GetWorld(scene.GetRegistry(), sceneCamera)))
		{
			DirectX::XMStoreFloat3(&position, translation);

			DirectX::XMFLOAT4 value;
			DirectX::XMStoreFloat4(&value, quaternion);
			const DirectX::XMFLOAT3 degrees = EditorRotation::ToDegrees(value);
			rotation = { DirectX::XMConvertToRadians(degrees.x), DirectX::XMConvertToRadians(degrees.y), 0.0f };
		}

		settings = scene.GetRegistry().Get<CameraComponent>(sceneCamera).settings;
	}

	settings.matchViewportAspect = true;
	settings.aspectRatio = static_cast<float>(graphics.GetWidth()) / static_cast<float>(graphics.GetHeight());
	settings.farZ = (std::max)(settings.farZ, 1000.0f);

	m_viewCamera = EntityFactory::CreateCamera(scene, position, rotation, &settings);
	scene.GetRegistry().Add<UnsavedComponent>(m_viewCamera);
	scene.SetName(m_viewCamera, "Editor camera", 0);
	scene.SetActiveCamera(m_viewCamera);

	return m_viewCamera;
}

void EditorApplication::OpenPath(const std::filesystem::path& path)
{
	std::error_code error;

	if (!std::filesystem::exists(path, error))
	{
		m_document->Report(std::format("{} doesn't exist", ToText(path)));
		return;
	}

	const std::filesystem::path absolute = std::filesystem::absolute(path, error).lexically_normal();
	const bool isFolder = std::filesystem::is_directory(absolute, error);

	// a scene inside of the open project keeps it
	const std::filesystem::path inside = m_project.root.empty() ? std::filesystem::path() : absolute.lexically_relative(m_project.root);
	const bool isInside = !isFolder && !inside.empty() && *inside.begin() != "..";

	if (!isInside && EditorProjects::FindRoot(absolute) != m_project.root)
	{
		EditorProject project = EditorProjects::Scan(EditorProjects::FindRoot(absolute));

		// the library of assets is opened once, and what was loaded from it is kept by its path
		if (!project.contentFolder.empty() && EditorProjects::CheckContent(project.contentFolder).empty()
			&& !std::filesystem::equivalent(project.contentFolder, ContentPaths::GetContentFolder(), error))
		{
			Restart(absolute);
			return;
		}

		m_project = std::move(project);
		ContentPaths::SetAssetRoot(ToText(m_project.root));

		// no component of the old types may be left when they go
		m_document->New();
		m_document->ClearIssues();
		LoadProjectTypes();
	}

	if (isFolder)
		NewScene();
	else
		m_document->Open(absolute);

	m_settings.AddRecent(absolute);
}

void EditorApplication::Restart(const std::filesystem::path& path)
{
	std::wstring executable(32768, L'\0');
	executable.resize(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));

	std::wstring command = L"\"" + executable + L"\" \"" + path.wstring() + L"\" -settings \"" + m_options.settingsFolder.wstring() + L"\"";

	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process = {};

	if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
	{
		m_document->Report("The editor could not be started again for the other project");
		return;
	}

	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);

	RequestExit(EXIT_SUCCESS);
}

void EditorApplication::AskForScene()
{
	if (const std::optional<std::filesystem::path> path = EditorDialogs::OpenScene(window.GetHWnd(), m_project.root))
		OpenPath(*path);
}

void EditorApplication::AskForFolder()
{
	if (const std::optional<std::filesystem::path> path = EditorDialogs::OpenFolder(window.GetHWnd(), m_project.root))
		OpenPath(*path);
}

void EditorApplication::NewScene()
{
	m_document->ClearIssues();
	m_document->New();
}

bool EditorApplication::Save()
{
	return m_document->GetPath().empty() ? SaveAs() : m_document->Save();
}

bool EditorApplication::SaveAs()
{
	const std::filesystem::path folder = m_document->GetPath().empty() ? m_project.root : m_document->GetPath().parent_path();
	const std::optional<std::filesystem::path> path = EditorDialogs::SaveScene(window.GetHWnd(), folder);

	if (!path || !m_document->SaveAs(*path))
		return false;

	m_settings.AddRecent(*path);

	// the list of scenes
	if (!m_project.root.empty())
		m_project = EditorProjects::Scan(m_project.root);

	return true;
}

void EditorApplication::RequestDiscard(std::function<void()> action)
{
	if (!m_document->IsModified())
	{
		Defer(std::move(action));
		return;
	}

	m_pendingAction = std::move(action);
	m_isAsking = true;
}

void EditorApplication::Defer(std::function<void()> action)
{
	m_deferred.push_back(std::move(action));
}

bool EditorApplication::HandleClose()
{
	if (!m_document || !m_document->IsModified() || m_options.isCheck)
		return true;

	// a minimized window draws nothing, so the question would not be seen
	if (IsIconic(window.GetHWnd()))
		ShowWindow(window.GetHWnd(), SW_RESTORE);

	RequestDiscard([this]() { RequestExit(EXIT_SUCCESS); });

	return false;
}

void EditorApplication::OnUpdate(float deltaTime)
{
	// taken out, since an action may add new ones
	const std::vector<std::function<void()>> deferred = std::exchange(m_deferred, {});

	for (const std::function<void()>& action : deferred)
		action();

	if (m_document->GetLoadCount() != m_loadCount)
	{
		m_loadCount = m_document->GetLoadCount();
		m_picker.Clear();
		m_treePanel.Reset();
		m_inspectorPanel.Reset();
		m_markerHierarchy = 0;
	}

	// a check takes the input away, so that a run can't be disturbed
	if (!m_check)
		UpdateViewport(deltaTime);

	if (graphics.GetRenderer().GetImguiLayer().IsVisible())
	{
		if (!m_check)
			HandleKeys();

		DrawMenu();
		MakeLayout();
		m_treePanel.Draw(*m_document, [this]() { FocusSelection(); });
		m_inspectorPanel.Draw(*m_document, m_assets);
		DrawProject();
		DrawIssues();
		DrawQuestion();
		DrawMarks();
	}

	UpdateTitle();

	if (m_check)
		m_check->Update();
}

void EditorApplication::UpdateViewport(float deltaTime)
{
	const bool isHeld = window.input.GetKey(VK_RBUTTON) && (m_isLooking || !window.input.IsMouseCaptured());

	if (isHeld != m_isLooking)
	{
		m_isLooking = isHeld;
		SetCursorLocked(isHeld);
	}

	if (m_isLooking)
		scene.UpdateFreeCamera(window.input, true, deltaTime);

	if (m_isLooking || window.input.IsMouseCaptured() || !window.input.GetKeyDown(VK_LBUTTON))
		return;

	const ScreenView view = ScenePicking::GetView(scene.GetActiveCameraComponent(), graphics.GetWidth(), graphics.GetHeight());

	// the camera has no matrices before the first update of the scene
	if (view.projection._11 == 0.0f)
		return;

	const POINTS mouse = window.input.GetMousePosition();

	PickOptions options;
	options.isPickable = [this](Entity entity) { return m_document->IsListed(entity); };

	const std::vector<PickHit> hits = m_picker.Pick(scene, view, { static_cast<float>(mouse.x), static_cast<float>(mouse.y) }, options);
	const bool isAdding = window.input.GetKey(VK_CONTROL);

	if (hits.empty())
	{
		if (!isAdding)
			m_document->ClearSelection();

		return;
	}

	const Entity entity = ResolvePick(*m_document, hits.front().entity);

	if (entity.IsNull())
		return;

	const std::uint64_t id = scene.GetRegistry().Get<IdComponent>(entity).id;

	if (isAdding)
		m_document->ToggleSelection(id);
	else
		m_document->Select(id);

	m_treePanel.ScrollTo(*m_document, id);
}

void EditorApplication::FocusSelection()
{
	const std::optional<EditorSphere> sphere = GetBoundingSphere(scene, m_document->GetSelectedEntities());

	if (!sphere || !scene.IsAlive(m_viewCamera))
		return;

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(m_viewCamera);

	DirectX::XMFLOAT3 forward;
	DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::g_XMIdentityR2, transform.GetQuaternionRotation()));

	const float fov = scene.GetRegistry().Get<CameraComponent>(m_viewCamera).settings.fovAngleY;

	transform.SetPosition(GetViewPosition(*sphere, forward, fov));
}

void EditorApplication::DrawMarks()
{
	DebugDraw& debugDraw = scene.GetDebugDraw();
	const Registry& registry = scene.GetRegistry();

	const ScreenView view = ScenePicking::GetView(scene.GetActiveCameraComponent(), graphics.GetWidth(), graphics.GetHeight());

	if (view.projection._11 == 0.0f)
		return;

	// what has no mesh is only seen by its mark
	if (scene.GetHierarchyRevision() != m_markerHierarchy || m_document->GetTreeRevision() != m_markerTree)
	{
		m_markers.clear();

		registry.ForEach<IdComponent>([&](Entity entity, const IdComponent&)
			{
				if (m_markers.size() < maxMarkers && m_document->IsListed(entity) && !registry.Has<MeshComponent>(entity)
					&& registry.Get<HierarchyComponent>(entity).children.empty())
					m_markers.push_back(entity);
			});

		m_markerHierarchy = scene.GetHierarchyRevision();
		m_markerTree = m_document->GetTreeRevision();
	}

	const auto mark = [&](Entity entity, float pixels, DebugColor color)
		{
			DirectX::XMFLOAT3 position;
			DirectX::XMStoreFloat3(&position, GetWorld(registry, entity).r[3]);

			// nothing behind the camera
			if (const float size = ScenePicking::GetWorldSize(view, position, pixels); size > 0.0f)
				debugDraw.Sphere(position, size, { color, 0.0f, DebugDepth::AlwaysVisible });
		};

	for (const Entity entity : m_markers)
		if (m_document->IsListed(entity))
			mark(entity, 7.0f, { 0.3f, 0.8f, 1.0f, 0.7f });

	// everything below the selected ones, a model shows itself only through its parts
	std::vector<Entity> open = m_document->GetSelectedEntities();
	const size_t selected = open.size();
	const Entity primary = open.empty() ? Entity() : open.back();

	for (size_t i = 0; i < open.size() && i < maxMarked; i++)
	{
		const Entity entity = open[i];

		if (!m_document->IsListed(entity))
			continue;

		const DebugColor color = entity == primary || i >= selected ? DebugColor{ 1.0f, 0.55f, 0.0f } : DebugColor{ 0.85f, 0.3f, 0.0f };

		const std::vector<Entity>& children = registry.Get<HierarchyComponent>(entity).children;
		open.insert(open.end(), children.begin(), children.end());

		const MeshComponent* mesh = registry.TryGet<MeshComponent>(entity);

		if (mesh != nullptr && mesh->initialized && mesh->sceneIndex < scene.GetWorldBounds().size())
			debugDraw.BoundingBox(scene.GetWorldBounds()[mesh->sceneIndex], { color, 0.0f, DebugDepth::AlwaysVisible });
		else if (children.empty())
			mark(entity, 12.0f, color);
	}
}

void EditorApplication::HandleKeys()
{
	Input& input = window.input;

	// not while text is typed or a question is open
	if (input.IsKeyboardCaptured() || m_isAsking || m_isLooking)
		return;

	const bool isControl = input.GetKey(VK_CONTROL);
	const bool isShift = input.GetKey(VK_SHIFT);

	if (isControl && input.GetKeyDown(KEY_Z))
		Defer([this, isShift]() { isShift ? m_document->Redo() : m_document->Undo(); });
	else if (isControl && input.GetKeyDown(KEY_Y))
		Defer([this]() { m_document->Redo(); });
	else if (isControl && input.GetKeyDown(KEY_S))
		Defer([this, isShift]() { isShift ? SaveAs() : Save(); });
	else if (isControl && input.GetKeyDown(KEY_N))
		RequestDiscard([this]() { NewScene(); });
	else if (isControl && input.GetKeyDown(KEY_O))
		RequestDiscard([this]() { AskForScene(); });
	else if (!isControl && input.GetKeyDown(KEY_F))
		FocusSelection();
	else if (input.GetKeyDown(VK_F2) && !m_document->GetSelection().empty())
	{
		const std::uint64_t id = m_document->GetSelection().back();

		m_treePanel.ScrollTo(*m_document, id);
		m_treePanel.StartRename(id);
	}
	else if (input.GetKeyDown(VK_ESCAPE) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup))
		m_document->ClearSelection();
}

void EditorApplication::DrawMenu()
{
	if (!ImGui::BeginMainMenuBar())
		return;

	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("New", "Ctrl+N"))
			RequestDiscard([this]() { NewScene(); });

		if (ImGui::MenuItem("Open...", "Ctrl+O"))
			RequestDiscard([this]() { AskForScene(); });

		if (ImGui::MenuItem("Open folder..."))
			RequestDiscard([this]() { AskForFolder(); });

		if (ImGui::BeginMenu("Open recent", !m_settings.GetRecent().empty()))
		{
			for (const std::filesystem::path& path : m_settings.GetRecent())
				if (ImGui::MenuItem(ToText(path).c_str()))
					RequestDiscard([this, path = path]() { OpenPath(path); });

			ImGui::EndMenu();
		}

		ImGui::Separator();

		if (ImGui::MenuItem("Save", "Ctrl+S"))
			Defer([this]() { Save(); });

		if (ImGui::MenuItem("Save as...", "Ctrl+Shift+S"))
			Defer([this]() { SaveAs(); });

		ImGui::Separator();

		if (ImGui::MenuItem("Exit"))
			RequestDiscard([this]() { RequestExit(EXIT_SUCCESS); });

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Edit"))
	{
		if (ImGui::MenuItem("Undo", "Ctrl+Z", false, m_document->GetHistory().CanUndo()))
			Defer([this]() { m_document->Undo(); });

		if (ImGui::MenuItem("Redo", "Ctrl+Y", false, m_document->GetHistory().CanRedo()))
			Defer([this]() { m_document->Redo(); });

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("View"))
	{
		if (ImGui::MenuItem("Look at selection", "F", false, !m_document->GetSelection().empty()))
			FocusSelection();

		if (ImGui::MenuItem("Reset layout"))
			m_isLayoutReset = true;

		ImGui::EndMenu();
	}

	ImGui::EndMainMenuBar();
}

void EditorApplication::MakeLayout()
{
	const unsigned int dockSpace = graphics.GetRenderer().GetImguiLayer().GetDockSpaceId();

	if (dockSpace == 0 || (m_isLayoutMade && !m_isLayoutReset))
		return;

	const ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockSpace);

	if (node == nullptr)
		return;

	// once, and only without a layout of the user from the ini file
	if (m_isLayoutReset || (!node->IsSplitNode() && ImGui::FindWindowSettingsByID(ImHashStr(EditorTreePanel::name)) == nullptr))
	{
		ImGui::DockBuilderRemoveNode(dockSpace);
		ImGui::DockBuilderAddNode(dockSpace, static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_DockSpace)
			| static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_PassthruCentralNode));
		ImGui::DockBuilderSetNodeSize(dockSpace, ImGui::GetMainViewport()->WorkSize);

		ImGuiID rest = dockSpace;
		const ImGuiID left = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Left, 0.18f, nullptr, &rest);
		const ImGuiID right = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Right, 0.31f, nullptr, &rest);
		const ImGuiID bottom = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Down, 0.22f, nullptr, &rest);

		ImGui::DockBuilderDockWindow(EditorTreePanel::name, left);
		ImGui::DockBuilderDockWindow(EditorInspectorPanel::name, right);
		ImGui::DockBuilderDockWindow(issuesName, bottom);
		ImGui::DockBuilderDockWindow(projectName, bottom);
		ImGui::DockBuilderFinish(dockSpace);
	}

	m_isLayoutMade = true;
	m_isLayoutReset = false;
}

void EditorApplication::DrawProject()
{
	if (ImGui::Begin(projectName))
	{
		if (m_project.root.empty())
			ImGui::TextDisabled("No folder of a game is open: File > Open folder");
		else
		{
			ImGui::TextUnformatted(ToText(m_project.root).c_str());

			if (m_project.contentFolder.empty())
				ImGui::TextWrapped("The folder has no imported assets (Build/Content or Content), those of the editor are used");

			ImGui::Text("%zu scenes, %zu files with component types", m_project.scenes.size(), m_project.types.size());
			ImGui::Separator();

			for (const std::filesystem::path& path : m_project.scenes)
			{
				const std::string label = ToText(path.lexically_relative(m_project.root));

				if (ImGui::Selectable(label.c_str(), path == m_document->GetPath(), ImGuiSelectableFlags_AllowDoubleClick)
					&& ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					RequestDiscard([this, path = path]() { OpenPath(path); });
			}
		}
	}

	ImGui::End();
}

void EditorApplication::DrawIssues()
{
	const std::vector<std::string>& issues = m_document->GetIssues();

	m_shownIssues = (std::min)(m_shownIssues, issues.size());

	// new ones come to the front
	if (issues.size() > m_shownIssues)
	{
		for (size_t i = m_shownIssues; i < issues.size(); i++)
			Log::Write(LogLevel::Warning, "editor", issues[i]);

		ImGui::SetNextWindowFocus();
		m_shownIssues = issues.size();
	}

	if (ImGui::Begin(issuesName))
	{
		if (issues.empty())
			ImGui::TextDisabled("No issues");
		else if (ImGui::SmallButton("Clear"))
			Defer([this]() { m_document->ClearIssues(); });

		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(issues.size()));

		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
				ImGui::TextUnformatted(issues[static_cast<size_t>(i)].c_str());
	}

	ImGui::End();
}

void EditorApplication::DrawQuestion()
{
	if (m_isAsking && !ImGui::IsPopupOpen(questionName))
		ImGui::OpenPopup(questionName);

	if (!ImGui::BeginPopupModal(questionName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::Text("%s has unsaved changes.", m_document->GetName().c_str());
	ImGui::Spacing();

	const auto close = [this]()
		{
			m_pendingAction = nullptr;
			m_isAsking = false;
			ImGui::CloseCurrentPopup();
		};

	if (ImGui::Button("Save"))
	{
		// after this frame, since saving may show a dialog
		Defer([this, action = m_pendingAction]()
			{
				// a cancelled or failed save keeps the scene
				if (Save() && action)
					Defer(action);
			});

		close();
	}

	ImGui::SameLine();

	if (ImGui::Button("Don't save"))
	{
		if (m_pendingAction)
			Defer(m_pendingAction);

		close();
	}

	ImGui::SameLine();

	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		close();

	ImGui::EndPopup();
}

void EditorApplication::UpdateTitle()
{
	std::wstring title = m_document->GetPath().empty() ? L"Untitled" : m_document->GetPath().filename().wstring();

	if (m_document->IsModified())
		title += L'*';

	if (!m_project.root.empty())
		title += L" - " + m_project.root.filename().wstring();

	title += L" - Teleios Editor";

	if (title != m_title)
	{
		SetWindowTextW(window.GetHWnd(), title.c_str());
		m_title = std::move(title);
	}
}
