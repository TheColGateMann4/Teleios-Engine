#include "EditorApplication.h"

#include "EditorCheck.h"
#include "EditorDialogs.h"
#include "EditorGrid.h"
#include "EditorMarks.h"
#include "EditorRotation.h"
#include "EditorUiCheck.h"
#include "EditorUiWorkspace.h"
#include "EditorViewport.h"

#include "Macros/KeyMacros.h"
#include "Scene/ComponentAccess.h"
#include "Scene/ComponentTypes.h"
#include "Scene/EntityFactory.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/EndpointComponent.h"
#include "Scene/Components/UiDocumentComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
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
	// the screens of the scene would cover the viewport, their files are opened in the UI editor
	builtInTools.sceneUi = false;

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
	m_uiCheck.reset();
	m_uiEditor.reset();
	m_assetTools.reset();
	// the neighbours go with their entities
	if (m_world)
	{
		m_world->Close();
		m_document->SetBeforeClear({});
		m_world.reset();
	}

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
	CreateAssetTools();
	CreateWorld();

	EditorUiWorkspace::Services services;
	services.window = window.GetHWnd();
	services.defer = [this](std::function<void()> action) { Defer(std::move(action)); };
	services.report = [this](const std::string& issue) { m_document->Report(issue); };
	services.saved = [this](const std::filesystem::path& path)
		{
			// the panel reads the files of UI documents
			m_endpointsPanel.Refresh();

			if (!m_options.isCheck)
				m_settings.AddRecent(path);

			// the list of documents
			if (!m_project.root.empty())
				m_project = EditorProjects::Scan(m_project.root);
		};

	m_uiEditor = std::make_unique<EditorUiWorkspace>(ui, m_options.settingsFolder, std::move(services));

	// UI screens of the scene
	const auto openScreen = [this](const std::string& document) { OpenUiScreen(document); };
	m_inspectorPanel.SetUiScreen({ &m_project, openScreen });
	m_treePanel.SetOpenAction([this, openScreen](std::uint64_t id)
		{
			const Entity entity = m_document->Find(id);

			if (const UiDocumentComponent* component = scene.GetRegistry().TryGet<UiDocumentComponent>(entity); component != nullptr && !component->document.empty())
				openScreen(component->document);
		});

	std::error_code error;
	const bool isDocument = EditorUiWorkspace::IsUiFile(m_options.open);
	const bool isWorld = m_options.open.extension() == ".data";
	const bool isScene = !isDocument && !isWorld && !m_options.open.empty() && !std::filesystem::is_directory(m_options.open, error);

	const bool isOpened = isScene ? m_document->Open(m_options.open) : (m_document->New(), true);

	if (isOpened && !m_options.open.empty() && !m_options.isCheck)
		m_settings.AddRecent(m_options.open);

	if (isDocument && !m_options.isUiCheck)
		m_uiEditor->Open(m_options.open);

	if (isWorld)
		OpenWorld(m_options.open);

	PrepareStart();

	if (m_options.isUiCheck)
		m_uiCheck = std::make_unique<EditorUiCheck>(*this, m_options.pictures, m_options.open);
	else if (m_options.isCheck)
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

void EditorApplication::CreateAssetTools()
{
	EditorAssetTools::Host host;
	host.window = window.GetHWnd();
	host.picker = &m_picker;
	host.document = [this]() -> EditorDocument& { return *m_document; };
	host.project = [this]() -> const EditorProject& { return m_project; };
	host.assets = [this]() -> std::span<const AssetInfo> { return m_assets; };
	host.reloadAssets = [this]()
		{
			if (!m_project.root.empty())
				m_project = EditorProjects::Scan(m_project.root);

			LoadAssetList();
		};
	host.view = [this]() { return GetScreenView(); };
	host.create = [this](const std::string& entry, DirectX::XMFLOAT2 point, std::string asset) { Create(entry, point, std::move(asset)); };
	host.reveal = [this](std::uint64_t id) { m_treePanel.ScrollTo(*m_document, id); };

	m_assetTools = std::make_unique<EditorAssetTools>(std::move(host));

	m_inspectorPanel.drawHeader = [this]() { m_assetTools->DrawInspectorHeader(); };
	m_inspectorPanel.drawOwnField = [this](const std::string& component, const EditorField& field) { return m_assetTools->DrawField(component, field); };
	m_treePanel.acceptDrop = [this](std::uint64_t id) { m_assetTools->AcceptTreeDrop(id); };
}

void EditorApplication::CreateWorld()
{
	EditorWorldWorkspace::Services services;
	services.defer = [this](std::function<void()> action) { Defer(std::move(action)); };
	services.openScene = [this](const std::filesystem::path& path) { RequestOpen(path); };
	services.setCamera = [this](DirectX::XMFLOAT3 position, float pitch) { SetCameraPose({ position, pitch, 0.0f }); };
	services.importFiles = [this]() { m_assetTools->Import(m_world->GetWorld().GetRoot(), {}); };
	services.isImporting = [this]() { return m_assetTools->IsImporting(); };
	services.getContentFolder = [this]()
		{
			// as the imports of the asset tools choose it
			const std::filesystem::path& root = m_world->GetWorld().GetRoot();

			return root == m_project.root && !m_project.contentFolder.empty() ? m_project.contentFolder : root / "Build" / "Content";
		};

	m_world = std::make_unique<EditorWorldWorkspace>(*m_document, jobs, std::move(services));
	m_treePanel.isMarked = [this](std::uint64_t id) { return m_world->IsOutside(id); };
}

void EditorApplication::AskForWorld(bool isNew)
{
	const std::optional<std::filesystem::path> path = isNew ? EditorDialogs::SaveWorld(window.GetHWnd(), m_project.root)
		: EditorDialogs::OpenWorld(window.GetHWnd(), m_project.root);

	if (!path)
		return;

	std::error_code error;

	// the dialog asked about a file which is there
	if (!isNew || std::filesystem::exists(*path, error))
		m_world->RequestDiscard([this, path = *path]() { OpenWorld(path); });
	else
		m_world->RequestDiscard([this, path = *path]() { RequestDiscard([this, path]() { NewWorld(path); }); });
}

void EditorApplication::NewWorld(const std::filesystem::path& file)
{
	std::error_code error;
	const std::filesystem::path absolute = std::filesystem::absolute(file, error).lexically_normal();

	const std::filesystem::path inside = m_project.root.empty() ? std::filesystem::path() : absolute.lexically_relative(m_project.root);

	// scenes of regions can only be opened in the project of the world, which a new one may not have yet
	if (inside.empty() || *inside.begin() == "..")
	{
		std::filesystem::path root = EditorProjects::FindRoot(absolute.parent_path() / "new.scene");

		// a folder of assets belongs to the one above it
		for (std::filesystem::path folder = absolute.parent_path(); folder.has_relative_path(); folder = folder.parent_path())
			if (folder.filename() == "Assets")
			{
				root = folder.parent_path();
				break;
			}

		std::filesystem::create_directories(root, error);

		if (!UseProject(root, true))
			return;
	}

	if (m_world->New(m_project.root, absolute) && !m_options.isCheck)
		m_settings.AddRecent(absolute);
}

void EditorApplication::OpenWorld(const std::filesystem::path& file)
{
	std::error_code error;
	const std::filesystem::path absolute = std::filesystem::absolute(file, error).lexically_normal();

	// a world of another game needs that game
	const std::filesystem::path inside = m_project.root.empty() ? std::filesystem::path() : absolute.lexically_relative(m_project.root);
	const bool isInside = !inside.empty() && *inside.begin() != "..";

	if (!isInside && !UseProject(absolute, false))
		return;

	m_uiEditor->SetActive(false);

	if (m_world->Open(m_project.root.empty() ? EditorProjects::FindRoot(absolute) : m_project.root, absolute) && !m_options.isCheck)
		m_settings.AddRecent(absolute);
}

void EditorApplication::LoadAssetList()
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
}

void EditorApplication::LoadProjectTypes()
{
	LoadAssetList();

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

void EditorApplication::OpenUiScreen(const std::string& document)
{
	// not while a panel is drawn
	Defer([this, document]()
		{
			const std::string file = SceneEndpoints::FindDocument(document);

			if (file.empty())
				m_document->Report(std::format("{} doesn't exist", document));
			else
				RequestOpen(std::filesystem::path(reinterpret_cast<const char8_t*>(file.c_str())));
		});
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

	if (absolute.extension() == ".data")
	{
		m_world->RequestDiscard([this, absolute]() { OpenWorld(absolute); });
		return;
	}

	// it needs nothing of the project of the scene
	if (EditorUiWorkspace::IsUiFile(absolute))
	{
		m_uiEditor->Open(absolute);
		return;
	}

	m_uiEditor->SetActive(false);

	const bool isFolder = std::filesystem::is_directory(absolute, error);

	if (!UseProject(absolute, isFolder))
		return;

	if (isFolder)
		NewScene();
	else
		m_document->Open(absolute);

	m_settings.AddRecent(absolute);
}

bool EditorApplication::UseProject(const std::filesystem::path& absolute, bool isFolder, const std::filesystem::path& restore)
{
	std::error_code error;

	// a scene inside of the open project keeps it
	const std::filesystem::path inside = m_project.root.empty() ? std::filesystem::path() : absolute.lexically_relative(m_project.root);
	const bool isInside = !isFolder && !inside.empty() && *inside.begin() != "..";

	if (isInside || EditorProjects::FindRoot(absolute) == m_project.root)
		return true;

	EditorProject project = EditorProjects::Scan(EditorProjects::FindRoot(absolute));

	// the library of assets is opened once, and what was loaded from it is kept by its path
	if (!project.contentFolder.empty() && EditorProjects::CheckContent(project.contentFolder).empty()
		&& !std::filesystem::equivalent(project.contentFolder, ContentPaths::GetContentFolder(), error))
	{
		m_uiEditor->RequestDiscard([this, absolute, restore]() { Restart(absolute, restore); });
		return false;
	}

	// the world of the other game
	m_world->Close();

	m_project = std::move(project);
	ContentPaths::SetAssetRoot(ToText(m_project.root));

	// no component of the old types may be left when they go
	m_clipboard.Clear();
	m_document->New();
	m_document->ClearIssues();
	LoadProjectTypes();

	return true;
}

void EditorApplication::Restart(const std::filesystem::path& path, const std::filesystem::path& restore)
{
	std::wstring executable(32768, L'\0');
	executable.resize(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));

	std::wstring command = L"\"" + executable + L"\" \"" + path.wstring() + L"\" -settings \"" + m_options.settingsFolder.wstring() + L"\"";

	if (!restore.empty())
		command += L" -restore \"" + restore.wstring() + L"\"";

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

	Exit();
}

void EditorApplication::AskForScene()
{
	if (const std::optional<std::filesystem::path> path = EditorDialogs::OpenScene(window.GetHWnd(), m_project.root))
		RequestOpen(*path);
}

void EditorApplication::RequestOpen(const std::filesystem::path& path)
{
	// a world stays beside the scene, and asks about its own changes
	if (EditorUiWorkspace::IsUiFile(path) || path.extension() == ".data")
		Defer([this, path]() { OpenPath(path); });
	else
		RequestDiscard([this, path]() { OpenPath(path); });
}

void EditorApplication::RequestExitAsking()
{
	// one question after the other
	m_uiEditor->RequestDiscard([this]() { RequestDiscard([this]() { m_world->RequestDiscard([this]() { Exit(); }); }); });
}

void EditorApplication::AskForFolder()
{
	if (const std::optional<std::filesystem::path> path = EditorDialogs::OpenFolder(window.GetHWnd(), m_project.root))
		OpenPath(*path);
}

void EditorApplication::NewScene()
{
	m_uiEditor->SetActive(false);
	m_document->ClearIssues();
	m_document->New();
}

void EditorApplication::Save(std::function<void()> then)
{
	m_world->Save();

	// nothing of the scene to save, and no file to ask for
	if (m_document->GetPath().empty() && !m_document->IsModified() && m_world->GetWorld().IsOpen())
	{
		if (then)
			Defer(std::move(then));

		return;
	}

	if (m_document->GetPath().empty())
	{
		SaveAs(std::move(then));
		return;
	}

	m_afterSave = std::move(then);
	SaveTo(m_document->GetPath());
}

void EditorApplication::SaveAs(std::function<void()> then)
{
	const std::filesystem::path folder = m_document->GetPath().empty() ? m_project.root : m_document->GetPath().parent_path();

	// a cancelled dialog keeps the scene
	if (const std::optional<std::filesystem::path> path = EditorDialogs::SaveScene(window.GetHWnd(), folder))
	{
		m_afterSave = std::move(then);
		SaveTo(*path);
	}
}

void EditorApplication::SaveTo(const std::filesystem::path& path)
{
	if (m_document->LosesOnSaveTo(path))
	{
		m_lossPath = path;
		return;
	}

	const std::function<void()> then = std::exchange(m_afterSave, {});

	if (!m_document->SaveAs(path))
		return;

	m_settings.AddRecent(path);
	m_world->NotifyFilesChanged();

	// the list of scenes
	if (!m_project.root.empty())
		m_project = EditorProjects::Scan(m_project.root);

	if (then)
		Defer(then);
}

void EditorApplication::DrawLossQuestion()
{
	constexpr const char* name = "Saving loses a part of the file";

	if (m_lossPath && !ImGui::IsPopupOpen(name))
		ImGui::OpenPopup(name);

	if (!ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::Text("%s could not be read completely. Saving over it loses:", m_document->GetName().c_str());
	ImGui::Spacing();

	const std::vector<std::string>& losses = m_document->GetSaveLosses();
	constexpr size_t maxShown = 16;

	for (size_t i = 0; i < (std::min)(losses.size(), maxShown); i++)
		ImGui::BulletText("%s", losses[i].c_str());

	if (losses.size() > maxShown)
		ImGui::Text("and %zu more, see Issues", losses.size() - maxShown);

	ImGui::Spacing();

	if (ImGui::Button("Save anyway"))
	{
		Defer([this, path = *m_lossPath]()
			{
				m_document->AcceptSaveLosses();
				SaveTo(path);
			});

		m_lossPath.reset();
		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();

	if (ImGui::Button("Save as..."))
	{
		Defer([this, then = m_afterSave]() { SaveAs(then); });

		m_lossPath.reset();
		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();

	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
	{
		m_afterSave = {};
		m_lossPath.reset();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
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
	if (!m_document || (!m_document->IsModified() && !m_uiEditor->IsModified() && !m_world->GetWorld().IsModified()) || m_options.isCheck)
	{
		if (m_autosave)
			m_autosave->Discard();

		return true;
	}

	// a minimized window draws nothing, so the question would not be seen
	if (IsIconic(window.GetHWnd()))
		ShowWindow(window.GetHWnd(), SW_RESTORE);

	RequestExitAsking();

	return false;
}

void EditorApplication::OnUpdate(float deltaTime)
{
	// taken out, since an action may add new ones
	const std::vector<std::function<void()>> deferred = std::exchange(m_deferred, {});

	// before the actions, so that the scene was updated once since an object was made
	Settle();

	for (const std::function<void()>& action : deferred)
		action();

	if (m_document->GetLoadCount() != m_loadCount)
	{
		m_loadCount = m_document->GetLoadCount();
		m_settling.reset();
		m_choice.reset();
		m_deleteLosses.clear();
		m_terrain.Reset();
		m_picker.Clear();
		m_treePanel.Reset();
		m_inspectorPanel.Reset();
		m_assetTools->Reset();
		m_markerHierarchy = 0;
		m_framesToLook = 0;
		m_navigation = Navigation::None;
	}

	// neighbours come and go before the scene is updated
	m_world->Update();

	// after the scene was updated with what was made, so that its boxes are where it is
	if (m_framesToLook > 0 && !m_settling && --m_framesToLook == 0)
		LookAtNew();
	m_assetTools->Update();

	// Escape which takes a drag back doesn't clear the selection too
	const bool wasDragging = m_gizmo.IsDragging() || m_terrain.tool.IsStroking();

	m_uiEditor->Update(graphics.GetRenderer().GetImguiLayer().GetDockSpaceId(), window.input, deltaTime);

	const bool isEditingUi = m_uiEditor->IsActive();
	const bool isChecking = m_check || m_uiCheck;

	// a check takes the input away, so that a run can't be disturbed
	if (!isChecking && !isEditingUi)
		UpdateViewport(deltaTime);

	if (graphics.GetRenderer().GetImguiLayer().IsVisible())
	{
		if (!isChecking && !wasDragging)
			HandleKeys();

		DrawMenu();
		MakeLayout();
		if (!isEditingUi)
		{
			// marks and handles first, the menus go over them
			if (m_showsGrid && scene.IsAlive(m_viewCamera))
				EditorGrid::Draw(scene.GetDebugDraw(), scene.GetRegistry().Get<TransformComponent>(m_viewCamera).GetPosition());

			DrawMarks();

			m_treePanel.Draw(*m_document, [this]() { FocusSelection(); }, [this]() { DrawEditItems(GetMiddle()); });
			m_inspectorPanel.Draw(*m_document, m_assets);
			m_endpointsPanel.Draw(*m_document, [this](std::uint64_t id)
				{
					m_document->Select(id);
					m_treePanel.ScrollTo(*m_document, id);
				});
			m_settingsPanel.Draw(*m_document);
			m_assetTools->Draw();
			m_terrain.Draw(*m_document, m_assets);
			m_world->Draw();
		}

		m_uiEditor->Draw(m_assets);
		DrawProject();
		DrawIssues();

		if (!isEditingUi)
		{
			DrawCameraSpeed(deltaTime);
			DrawViewportMenu();
		}

		DrawAssetPicker();
		m_terrain.DrawDialog(*m_document);
		DrawDeleteQuestion();
		DrawLossQuestion();
		DrawQuestion();
		DrawStartQuestion();
	}

	if (m_autosave)
		m_autosave->Update(*m_document, m_project.root, deltaTime, !m_gizmo.IsDragging() && !m_terrain.tool.IsStroking() && !ImGui::IsAnyItemActive(), &m_world->GetWorld());

	UpdateTitle();

	if (m_check)
		m_check->Update();

	if (m_uiCheck)
		m_uiCheck->Update();
}

DirectX::XMFLOAT2 EditorApplication::GetMiddle() const
{
	return { static_cast<float>(graphics.GetWidth()) * 0.5f, static_cast<float>(graphics.GetHeight()) * 0.5f };
}

ScreenView EditorApplication::GetScreenView() const
{
	return ScenePicking::GetView(const_cast<Scene&>(scene).GetActiveCameraComponent(), graphics.GetWidth(), graphics.GetHeight());
}

void EditorApplication::UpdateViewport(float deltaTime)
{
	Input& input = window.input;

	const POINTS mouse = input.GetMousePosition();
	const DirectX::XMFLOAT2 point = { static_cast<float>(mouse.x), static_cast<float>(mouse.y) };

	if (UpdateNavigation(point))
		return;

	// flying starts with a press which is not on a window and not the one which takes a drag back
	const bool isPressed = !m_gizmo.IsDragging() && input.GetKeyDown(VK_RBUTTON) && !input.IsMouseCaptured();
	const bool isHeld = m_isLooking ? input.GetKey(VK_RBUTTON) : isPressed && input.GetKey(VK_RBUTTON);

	// pressed and released within one frame
	if (isPressed && !input.GetKey(VK_RBUTTON))
		m_menuPoint = point;

	if (isHeld != m_isLooking)
	{
		if (isHeld)
		{
			m_rightPoint = point;
			m_rightMoved = 0.0f;
			m_rightTime = 0.0f;
		}
		else if (m_rightTime < 0.3f && m_rightMoved < 5.0f)
			m_menuPoint = m_rightPoint;

		m_isLooking = isHeld;
		SetCursorLocked(isHeld);
	}

	if (m_isLooking)
	{
		const POINTS moved = input.GetMouseDelta();
		m_rightMoved += std::abs(static_cast<float>(moved.x)) + std::abs(static_cast<float>(moved.y));
		m_rightTime += deltaTime;

		if (const float wheel = input.GetMouseWheel(); wheel != 0.0f)
			ChangeCameraSpeed(wheel);

		scene.UpdateFreeCamera(input, true, deltaTime);

		return;
	}

	if (UpdateBrushes(point, deltaTime))
		return;

	GizmoInput gizmo;
	gizmo.point = point;
	gizmo.isPressed = input.GetKeyDown(VK_LBUTTON) && !input.IsMouseCaptured();
	gizmo.isDown = input.GetKey(VK_LBUTTON);
	gizmo.isCancelled = input.GetKeyDown(VK_ESCAPE) || input.GetKeyDown(VK_RBUTTON);
	gizmo.isSnapping = input.GetKey(VK_CONTROL);
	gizmo.isFree = !input.IsMouseCaptured();

	UseMouse(gizmo, input.GetKey(VK_CONTROL));
}

void EditorApplication::UseMouse(const GizmoInput& input, bool isAdding)
{
	const ScreenView view = GetScreenView();

	// the camera has no matrices before the first update of the scene
	if (view.projection._11 == 0.0f)
		return;

	if (m_gizmo.Update(*m_document, view, input) || !input.isPressed)
		return;

	PickOptions options;
	options.isPickable = [this](Entity entity) { return m_document->IsListed(entity); };

	const std::vector<PickHit> hits = m_picker.Pick(scene, view, input.point, options);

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

	const ScreenView view = GetScreenView();

	if (view.projection._11 == 0.0f)
		return;

	// what has no mesh is only seen by its mark
	if (scene.GetHierarchyRevision() != m_markerHierarchy || m_document->GetTreeRevision() != m_markerTree)
	{
		m_markers.clear();

		registry.ForEach<IdComponent>([&](Entity entity, const IdComponent&)
			{
				if (m_markers.size() >= maxMarkers || !m_document->IsListed(entity))
					return;

				// cameras and lights have small meshes which show nothing of what they are
				const bool isAlways = registry.Has<CameraComponent>(entity) || registry.Has<PointLightComponent>(entity);

				if (isAlways || (!registry.Has<MeshComponent>(entity) && (registry.Get<HierarchyComponent>(entity).children.empty()
					|| EditorMarks::GetIcon(registry, entity) != EditorMarks::Icon::Empty)))
					m_markers.push_back(entity);
			});

		m_markerHierarchy = scene.GetHierarchyRevision();
		m_markerTree = m_document->GetTreeRevision();
	}

	// behind the windows, over the scene
	ImDrawList& list = *ImGui::GetBackgroundDrawList();

	for (const Entity entity : m_markers)
	{
		if (!m_document->IsListed(entity))
			continue;

		const bool isSelected = m_document->IsSelected(registry.Get<IdComponent>(entity).id);

		if (m_showsAllShapes && !isSelected)
			EditorMarks::DrawShape(scene, entity, { 0.3f, 0.8f, 1.0f, 0.6f });

		DirectX::XMFLOAT3 position;
		DirectX::XMStoreFloat3(&position, GetWorld(registry, entity).r[3]);

		const std::optional<DirectX::XMFLOAT3> screen = ScenePicking::ToScreen(view, position);

		if (!m_showsIcons || !screen)
			continue;

		const ImU32 color = isSelected ? IM_COL32(255, 160, 30, 255) : IM_COL32(150, 215, 255, 255);

		EditorMarks::DrawIcon(list, { screen->x, screen->y }, EditorMarks::GetIcon(registry, entity), color);

		if (const EndpointComponent* component = registry.TryGet<EndpointComponent>(entity))
		{
			float line = screen->y - 7.0f;

			for (const EntityEndpoint& endpoint : component->endpoints)
			{
				list.AddText(ImVec2(screen->x + 14.0f, line), color, endpoint.name.c_str());
				line += ImGui::GetTextLineHeight();
			}
		}
	}

	// bodies of what has a mesh, only when all shapes are asked for
	if (m_showsAllShapes)
		scene.GetRegistry().ForEach<PhysicsComponent>([&](Entity entity, const PhysicsComponent&)
			{
				if (m_document->IsListed(entity) && registry.Has<MeshComponent>(entity))
					EditorMarks::DrawShape(scene, entity, { 0.3f, 1.0f, 0.5f, 0.6f });
			});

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

		EditorMarks::DrawShape(scene, entity, color);
	}

	// the handles rest while a brush is chosen
	if (m_terrain.tool.IsActive())
		m_terrain.DrawRing(*m_document, debugDraw);
	else
		EditorMarks::DrawGizmo(list, m_gizmo.GetShapes(*m_document, view), m_gizmo.GetActive());
}

void EditorApplication::HandleKeys()
{
	Input& input = window.input;

	// not while text is typed, a question is open or something is dragged
	if (input.IsKeyboardCaptured() || m_isAsking || m_isLooking || m_gizmo.IsDragging() || m_terrain.tool.IsStroking() || m_terrain.IsAsking() || !m_deleteLosses.empty() || m_lossPath || m_choice
		|| !m_recoveries.empty() || !m_lastScene.empty() || m_world->IsAsking())
		return;

	if (m_uiEditor->IsActive())
	{
		if (input.GetKey(VK_CONTROL) && input.GetKeyDown(KEY_O))
			Defer([this]() { AskForScene(); });
		else if (input.GetKey(VK_CONTROL) && input.GetKeyDown(KEY_N))
			m_uiEditor->New(m_project.root);
		else
			m_uiEditor->HandleKeys(input);

		return;
	}

	HandleEditKeys();

	if (!input.GetKey(VK_CONTROL))
		for (unsigned int key = '1'; key <= '9'; key++)
			if (input.GetKeyDown(key))
				m_terrain.HandleKey(*m_document, key);

	const bool isControl = input.GetKey(VK_CONTROL);
	const bool isShift = input.GetKey(VK_SHIFT);

	if (isControl && input.GetKeyDown(KEY_Z))
		Defer([this, isShift]() { isShift ? m_document->Redo() : m_document->Undo(); });
	else if (isControl && input.GetKeyDown(KEY_Y))
		Defer([this]() { m_document->Redo(); });
	else if (isControl && input.GetKeyDown(KEY_S))
		Defer([this, isShift]() { isShift ? SaveAs({}) : Save(); });
	else if (isControl && input.GetKeyDown(KEY_N))
		RequestDiscard([this]() { NewScene(); });
	else if (isControl && input.GetKeyDown(KEY_O))
		Defer([this]() { AskForScene(); });
	else if (!isControl && input.GetKeyDown(KEY_F))
		FocusSelection();
	else if (input.GetKeyDown(VK_NUMPAD1))
		ViewAlong(isControl ? EditorAxisView::Back : EditorAxisView::Front);
	else if (input.GetKeyDown(VK_NUMPAD3))
		ViewAlong(isControl ? EditorAxisView::Left : EditorAxisView::Right);
	else if (input.GetKeyDown(VK_NUMPAD7))
		ViewAlong(isControl ? EditorAxisView::Bottom : EditorAxisView::Top);
	else if (input.GetKeyDown(VK_F2) && !m_document->GetSelection().empty())
	{
		const std::uint64_t id = m_document->GetSelection().back();

		m_treePanel.ScrollTo(*m_document, id);
		m_treePanel.StartRename(id);
	}
	else if (input.GetKeyDown(VK_ESCAPE) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup))
	{
		// first the brush, then the selection
		if (!m_terrain.HandleKey(*m_document, VK_ESCAPE))
			m_document->ClearSelection();
	}
}

void EditorApplication::DrawMenu()
{
	if (!ImGui::BeginMainMenuBar())
		return;

	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("New", "Ctrl+N"))
			RequestDiscard([this]() { NewScene(); });

		if (ImGui::MenuItem("New UI document"))
			m_uiEditor->New(m_project.root);

		if (ImGui::MenuItem("Open...", "Ctrl+O"))
			Defer([this]() { AskForScene(); });

		if (ImGui::MenuItem("New world..."))
			Defer([this]() { AskForWorld(true); });

		if (ImGui::MenuItem("Open world..."))
			Defer([this]() { AskForWorld(false); });

		if (ImGui::MenuItem("Close world", nullptr, false, m_world->GetWorld().IsOpen()))
			m_world->RequestDiscard([this]() { m_world->Close(); });

		if (ImGui::MenuItem("Open folder..."))
			RequestDiscard([this]() { AskForFolder(); });

		if (ImGui::BeginMenu("Open recent", !m_settings.GetRecent().empty()))
		{
			for (const std::filesystem::path& path : m_settings.GetRecent())
				if (ImGui::MenuItem(ToText(path).c_str()))
					RequestOpen(path);

			ImGui::EndMenu();
		}

		ImGui::Separator();

		if (ImGui::MenuItem("Save", "Ctrl+S"))
			Defer([this]() { m_uiEditor->IsActive() ? m_uiEditor->Save() : Save(); });

		if (ImGui::MenuItem("Save as...", "Ctrl+Shift+S"))
			Defer([this]() { m_uiEditor->IsActive() ? m_uiEditor->SaveAs() : SaveAs({}); });

		ImGui::Separator();

		if (ImGui::MenuItem("Exit"))
			RequestExitAsking();

		ImGui::EndMenu();
	}

	// a UI document has menus of its own
	const bool isEditingUi = m_uiEditor->IsActive();

	if (isEditingUi)
		m_uiEditor->DrawMenus();

	if (!isEditingUi && ImGui::BeginMenu("Edit"))
	{
		if (ImGui::MenuItem("Undo", "Ctrl+Z", false, m_document->GetHistory().CanUndo()))
			Defer([this]() { m_document->Undo(); });

		if (ImGui::MenuItem("Redo", "Ctrl+Y", false, m_document->GetHistory().CanRedo()))
			Defer([this]() { m_document->Redo(); });

		ImGui::Separator();
		DrawEditItems(GetMiddle());

		ImGui::EndMenu();
	}

	if (!isEditingUi && ImGui::BeginMenu("Create"))
	{
		DrawCreateMenu(GetMiddle());
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("View"))
	{
		if (ImGui::MenuItem("Look at selection", "F", false, !m_document->GetSelection().empty()))
			FocusSelection();

		if (ImGui::BeginMenu("Look from"))
		{
			const auto item = [this](const char* label, const char* key, EditorAxisView view)
				{
					if (ImGui::MenuItem(label, key))
						ViewAlong(view);
				};

			item("Front", "Num 1", EditorAxisView::Front);
			item("Back", "Ctrl+Num 1", EditorAxisView::Back);
			item("Right", "Num 3", EditorAxisView::Right);
			item("Left", "Ctrl+Num 3", EditorAxisView::Left);
			item("Top", "Num 7", EditorAxisView::Top);
			item("Bottom", "Ctrl+Num 7", EditorAxisView::Bottom);

			ImGui::EndMenu();
		}

		ImGui::Separator();
		ImGui::MenuItem("Grid", nullptr, &m_showsGrid);
		ImGui::MenuItem("Icons", nullptr, &m_showsIcons);
		ImGui::MenuItem("Shapes of all", nullptr, &m_showsAllShapes);

		if (ImGui::MenuItem("Reset layout"))
			m_isLayoutReset = true;

		m_world->DrawViewItems();

		ImGui::EndMenu();
	}

	m_uiEditor->DrawModeBar();

	if (!isEditingUi)
		DrawGizmoBar();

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
		ImGuiID bottom = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Down, 0.22f, nullptr, &rest);
		// the map is tall, so it shares the column of the inspector
		ImGuiID upper = right;
		const ImGuiID bottomRight = ImGui::DockBuilderSplitNode(upper, ImGuiDir_Down, 0.4f, nullptr, &upper);

		ImGui::DockBuilderDockWindow(EditorTreePanel::name, left);
		ImGui::DockBuilderDockWindow(EditorEndpointsPanel::name, left);
		ImGui::DockBuilderDockWindow(EditorInspectorPanel::name, upper);
		ImGui::DockBuilderDockWindow(EditorSettingsPanel::name, upper);
		ImGui::DockBuilderDockWindow(EditorAssetTools::materialsName, upper);
		ImGui::DockBuilderDockWindow(EditorAssetTools::assetsName, bottom);
		ImGui::DockBuilderDockWindow(EditorTerrainPanel::name, upper);
		ImGui::DockBuilderDockWindow(issuesName, bottom);
		ImGui::DockBuilderDockWindow(projectName, bottom);
		ImGui::DockBuilderDockWindow(EditorWorldWorkspace::mapName, bottomRight);
		ImGui::DockBuilderDockWindow(EditorUiWorkspace::treeName, left);
		ImGui::DockBuilderDockWindow(EditorUiWorkspace::inspectorName, upper);
		ImGui::DockBuilderDockWindow(EditorUiWorkspace::samplesName, bottom);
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
					RequestOpen(path);
			}

			ImGui::SeparatorText("UI documents");

			for (const std::filesystem::path& path : m_project.documents)
				if (ImGui::Selectable(ToText(path.lexically_relative(m_project.root)).c_str(), path == m_uiEditor->GetDocument().GetPath(),
					ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					RequestOpen(path);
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
		m_world->DrawIssues();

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
		// a cancelled or failed save keeps the scene
		Defer([this, action = m_pendingAction]() { Save(action); });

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

	if (m_uiEditor->IsActive())
	{
		const std::filesystem::path& document = m_uiEditor->GetDocument().GetPath();
		title = (document.empty() ? std::wstring(L"Untitled.rml") : document.filename().wstring()) + (m_uiEditor->IsModified() ? L"*" : L"");
	}

	if (const EditorWorldDocument& world = m_world->GetWorld(); world.IsOpen())
		title += L" - " + world.GetPath().stem().wstring() + (world.IsModified() ? L"*" : L"");

	if (!m_project.root.empty())
		title += L" - " + m_project.root.filename().wstring();

	title += L" - Teleios Editor";

	if (title != m_title)
	{
		SetWindowTextW(window.GetHWnd(), title.c_str());
		m_title = std::move(title);
	}
}
