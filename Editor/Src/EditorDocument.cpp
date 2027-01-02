#include "EditorDocument.h"

#include "Scene/ComponentAccess.h"
#include "Scene/EntityFactory.h"
#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/UnsavedComponent.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <unordered_set>

namespace
{
	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	std::string ReadBytes(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);

		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}
}

EditorDocument::EditorDocument(Scene& scene, SceneLoadContext context, size_t historyLimit)
	:
	m_scene(scene),
	m_context(std::move(context)),
	m_history(historyLimit)
{
	// components of games whose types are unknown must not get lost
	m_context.keepsUnknownComponents = true;
}

void EditorDocument::SetViewCamera(CreateViewCamera create)
{
	m_createViewCamera = std::move(create);
}

void EditorDocument::New()
{
	ClearScene();

	const DirectX::XMFLOAT3 position = { 0.0f, 3.0f, -8.0f };
	const DirectX::XMFLOAT3 rotation = { 0.3f, 0.0f, 0.0f };

	const Entity camera = m_context.graphics != nullptr ? EntityFactory::CreateCamera(*m_context.graphics, m_scene, position, rotation)
		: EntityFactory::CreateCamera(m_scene, position, rotation);
	const Entity sun = EntityFactory::CreateDirectionalLight(m_scene, { 0.9f, 0.5f, 0.0f }, { 2.6f, 2.45f, 2.2f });

	SetNewSceneLook(m_scene.GetEnvironment(), m_scene.GetPostProcess());

	// the names of a new scene, whatever was there before
	m_scene.SetName(camera, "Camera", 0);
	m_scene.SetName(sun, "Sun", 0);
	m_scene.SetActiveCamera(camera);

	m_path.clear();
	FinishNewScene();
}

void EditorDocument::SetNewSceneLook(SceneEnvironment& environment, PostProcessSettings& postProcess)
{
	// a calm look in which everything can be seen: a sky of two colours and light from all sides. Saved with the scene.
	// The picture is encoded to sRGB, so that textures look as their files do: the colours here are linear
	{
		environment.sky.mode = SkyMode::Gradient;
		environment.sky.zenith = { 0.022f, 0.075f, 0.26f };
		environment.sky.horizon = { 0.27f, 0.39f, 0.55f };
		environment.sky.ground = { 0.05f, 0.046f, 0.04f };
		environment.ambientSky = { 0.2f, 0.25f, 0.33f };
		environment.ambientGround = { 0.1f, 0.088f, 0.075f };

		postProcess.srgbOutput = true;
		postProcess.toneMapping = ToneMapping::Neutral;
	}
}

bool EditorDocument::Open(const std::filesystem::path& path)
{
	ClearScene();
	m_issues.clear();

	try
	{
		SceneLoadResult result = SceneFile::LoadFromFile(m_scene, path, m_context);

		// before the camera of the viewport takes the place of the one of the file
		FindSaveLosses(path, result.issues);

		for (std::string& issue : result.issues)
			Report(std::move(issue));
	}
	catch (const ErrorHandler::Exception& exception)
	{
		Report(std::format("{} can't be opened: {}", ToText(path), exception.what()));
		New();

		return false;
	}
	catch (const std::exception& exception)
	{
		Report(std::format("{} can't be opened: {}", ToText(path), exception.what()));
		New();

		return false;
	}

	m_path = path;
	FinishNewScene();

	return true;
}

bool EditorDocument::Restore(const std::filesystem::path& copy, const std::filesystem::path& original, std::vector<std::string> losses)
{
	if (!Open(copy))
		return false;

	m_path = original;
	m_saveLosses = std::move(losses);
	m_history.MarkUnsaved();

	return true;
}

bool EditorDocument::Save()
{
	return !m_path.empty() && SaveAs(m_path);
}

void EditorDocument::FindSaveLosses(const std::filesystem::path& path, const std::vector<std::string>& loadIssues)
{
	// written as a save would write it. The issues alone don't tell: some of what they name is kept
	std::error_code error;
	const std::filesystem::path temporary = std::filesystem::temp_directory_path(error)
		/ std::format("TeleiosEditorOpen-{}-{}.scene", GetCurrentProcessId(), reinterpret_cast<std::uintptr_t>(this));

	std::vector<std::string> issues;
	bool isSame = false;

	try
	{
		m_scene.MoveBodiesToEntities();
		issues = SceneFile::SaveToFile(m_scene, temporary, m_context.assets).issues;
		isSame = ReadBytes(temporary) == ReadBytes(path);
	}
	catch (const ErrorHandler::Exception& exception)
	{
		issues.push_back(exception.what());
	}
	catch (const std::exception& exception)
	{
		issues.push_back(exception.what());
	}

	std::filesystem::remove(temporary, error);

	if (isSame)
		return;

	m_saveLosses = loadIssues;

	for (const std::string& issue : issues)
		m_saveLosses.push_back("Not saved: " + issue);

	if (m_saveLosses.empty())
		m_saveLosses.push_back("The file would not be written as it is, for example since an older version wrote it");
}

const std::vector<std::string>& EditorDocument::GetSaveLosses() const
{
	return m_saveLosses;
}

bool EditorDocument::LosesOnSaveTo(const std::filesystem::path& path) const
{
	std::error_code error;

	return !m_saveLosses.empty() && (path == m_path || std::filesystem::equivalent(path, m_path, error));
}

void EditorDocument::AcceptSaveLosses()
{
	m_saveLosses.clear();
}

bool EditorDocument::SaveAs(const std::filesystem::path& path)
{
	if (LosesOnSaveTo(path))
	{
		Report(std::format("{} was not saved: it would lose a part of the file", ToText(path)));

		return false;
	}

	PrepareSave();

	std::filesystem::path temporary = path;
	temporary += L".saving";

	bool isSaved = false;

	try
	{
		if (path.has_parent_path())
			std::filesystem::create_directories(path.parent_path());

		const std::unordered_set<std::string> unused = GetUnusedAddedMaterials();
		SceneSaveResult result = SceneFile::SaveToFile(m_scene, temporary, m_context.assets, &unused);

		std::filesystem::rename(temporary, path);
		isSaved = true;

		for (std::string& issue : result.issues)
			Report("Not saved: " + std::move(issue));
	}
	catch (const ErrorHandler::Exception& exception)
	{
		Report(std::format("{} could not be saved: {}", ToText(path), exception.what()));
	}
	catch (const std::exception& exception)
	{
		Report(std::format("{} could not be saved: {}", ToText(path), exception.what()));
	}

	FinishSave();

	if (!isSaved)
	{
		std::error_code error;
		std::filesystem::remove(temporary, error);

		return false;
	}

	m_path = path;
	m_saveLosses.clear();
	m_history.MarkSaved();

	return true;
}

SceneSaveResult EditorDocument::Serialize()
{
	PrepareSave();

	SceneSaveResult result;

	try
	{
		const std::unordered_set<std::string> unused = GetUnusedAddedMaterials();
		result = SceneFile::Save(m_scene, m_context.assets, &unused);
	}
	catch (...)
	{
		FinishSave();
		throw;
	}

	FinishSave();

	return result;
}

void EditorDocument::PrepareSave()
{
	// the file gets the camera of the scene as the active one, not the one of the viewport
	Entity camera = m_sceneCamera ? Find(*m_sceneCamera) : Entity();

	if (camera.IsNull() || !m_scene.GetRegistry().Has<CameraComponent>(camera))
		m_scene.GetRegistry().ForEach<CameraComponent>([&](Entity entity, const CameraComponent&)
			{
				if (IsListed(entity))
					camera = entity;
			});

	if (!camera.IsNull())
		m_scene.SetActiveCamera(camera);

	// bodies are saved where they are, also in the frame of a change
	m_scene.MoveBodiesToEntities();
}

void EditorDocument::FinishSave()
{
	if (m_scene.IsAlive(m_viewCamera))
		m_scene.SetActiveCamera(m_viewCamera);
}

std::unordered_set<std::string> EditorDocument::GetUnusedAddedMaterials() const
{
	std::unordered_set<std::string> unused = m_addedMaterials;

	m_scene.GetRegistry().ForEach<MaterialComponent>([&](Entity entity, const MaterialComponent& component)
		{
			// what only an unsaved one uses, such as an object of a neighbour region, is not for the file
			if (IsListed(entity))
				for (const std::string& name : component.materials)
					unused.erase(name);
		});

	return unused;
}

const std::filesystem::path& EditorDocument::GetPath() const
{
	return m_path;
}

std::string EditorDocument::GetName() const
{
	return m_path.empty() ? "Untitled" : ToText(m_path.filename());
}

bool EditorDocument::IsModified() const
{
	return !m_history.IsSaved();
}

const std::vector<std::string>& EditorDocument::GetIssues() const
{
	return m_issues;
}

void EditorDocument::Report(std::string issue)
{
	m_issues.push_back(std::move(issue));
}

void EditorDocument::ClearIssues()
{
	m_issues.clear();
}

Scene& EditorDocument::GetScene()
{
	return m_scene;
}

const Scene& EditorDocument::GetScene() const
{
	return m_scene;
}

const SceneLoadContext& EditorDocument::GetContext() const
{
	return m_context;
}

Entity EditorDocument::Find(std::uint64_t id) const
{
	if (m_idRevision != m_scene.GetHierarchyRevision())
	{
		m_ids.clear();

		m_scene.GetRegistry().ForEach<IdComponent>([&](Entity entity, const IdComponent& component)
			{
				if (m_scene.IsAlive(entity))
					m_ids.emplace(component.id, entity);
			});

		m_idRevision = m_scene.GetHierarchyRevision();
	}

	const auto found = m_ids.find(id);

	// destroyed entities are only removed by the next update
	return found != m_ids.end() && m_scene.IsAlive(found->second) ? found->second : Entity();
}

bool EditorDocument::IsListed(Entity entity) const
{
	return m_scene.IsAlive(entity) && !m_scene.GetRegistry().Has<UnsavedComponent>(entity);
}

const std::vector<std::uint64_t>& EditorDocument::GetSelection() const
{
	return m_selection;
}

std::vector<Entity> EditorDocument::GetSelectedEntities() const
{
	std::vector<Entity> entities;

	for (const std::uint64_t id : m_selection)
		if (const Entity entity = Find(id); !entity.IsNull())
			entities.push_back(entity);

	return entities;
}

bool EditorDocument::IsSelected(std::uint64_t id) const
{
	return m_selected.contains(id);
}

void EditorDocument::Select(std::uint64_t id)
{
	SetSelection({ id });
}

void EditorDocument::ToggleSelection(std::uint64_t id)
{
	if (m_selected.erase(id) != 0)
		std::erase(m_selection, id);
	else
	{
		m_selected.insert(id);
		m_selection.push_back(id);
	}

	m_revision++;
}

void EditorDocument::SetSelection(std::vector<std::uint64_t> ids)
{
	if (ids == m_selection)
		return;

	m_selection = std::move(ids);
	m_selected = std::unordered_set<std::uint64_t>(m_selection.begin(), m_selection.end());
	m_revision++;
}

void EditorDocument::ClearSelection()
{
	SetSelection({});
}

bool EditorDocument::SetField(const std::string& component, const std::string& path, const DynamicValue& value, std::uint64_t mergeKey)
{
	return ChangeSelected(component, EditorChanges::SetField(component, path, value), mergeKey);
}

bool EditorDocument::SetChannels(const std::string& component, const std::string& path, std::vector<float> values, unsigned int mask, std::uint64_t mergeKey)
{
	return ChangeSelected(component, EditorChanges::SetChannels(component, path, std::move(values), mask), mergeKey);
}

bool EditorDocument::SetAsset(const std::string& component, const std::string& idPath, const std::string& pathPath, std::uint64_t id, const std::string& assetPath)
{
	return ChangeSelected(component, EditorChanges::SetAsset(component, idPath, pathPath, id, assetPath));
}

bool EditorDocument::SetCount(const std::string& component, const std::string& path, size_t count)
{
	return ChangeSelected(component, EditorChanges::SetCount(component, path, count));
}

bool EditorDocument::RemoveElement(const std::string& component, const std::string& path, size_t index)
{
	return ChangeSelected(component, EditorChanges::RemoveElement(component, path, index));
}

bool EditorDocument::ChangeSelected(const std::string& component, EditorComponentCommand::Change change, std::uint64_t mergeKey)
{
	return Execute(std::make_unique<EditorComponentCommand>(GetSelectedWith(component), component, std::move(change)), mergeKey);
}

bool EditorDocument::AddComponent(const std::string& component)
{
	return Execute(std::make_unique<EditorAddComponentCommand>(m_selection, component));
}

bool EditorDocument::RemoveComponent(const std::string& component)
{
	return Execute(std::make_unique<EditorRemoveComponentCommand>(m_selection, component));
}

bool EditorDocument::Rename(std::uint64_t id, std::string name)
{
	return Execute(std::make_unique<EditorRenameCommand>(id, std::move(name)));
}

bool EditorDocument::SetTransforms(std::vector<EditorTransform> transforms, std::uint64_t mergeKey)
{
	std::vector<std::uint64_t> ids;

	for (const EditorTransform& transform : transforms)
		ids.push_back(transform.id);

	EditorComponentCommand::Change change = [transforms = std::move(transforms)](EditorContext& context, Entity entity)
		{
			const auto found = std::ranges::find(transforms, GetEntityId(context.scene, entity), &EditorTransform::id);

			if (found == transforms.end())
				return;

			const auto set = [&](const char* path, const DynamicValue& value)
				{
					for (std::string& issue : ComponentAccess::Set(context.scene, entity, "Transform", path, value, context.load))
						context.issues.push_back(std::move(issue));
				};

			if (found->position)
				set("position", DynamicValue::Make(*found->position));

			if (found->rotation)
				set("rotation", DynamicValue::Make(*found->rotation));

			if (found->scale)
				set("scale", DynamicValue::Make(*found->scale));
		};

	return Execute(std::make_unique<EditorComponentCommand>(std::move(ids), "Transform", std::move(change)), mergeKey);
}

bool EditorDocument::DiscardStep()
{
	EditorContext context = MakeContext();
	const EditorCommand* command = m_history.Discard(context);

	if (command == nullptr)
		return false;

	Changed(*command);

	return true;
}

bool EditorDocument::Reparent(std::vector<std::uint64_t> ids, std::optional<std::uint64_t> parent)
{
	return Execute(std::make_unique<EditorReparentCommand>(std::move(ids), parent));
}

bool EditorDocument::Delete()
{
	if (!Execute(std::make_unique<EditorDeleteCommand>(m_selection)))
		return false;

	ClearSelection();

	return true;
}

std::vector<std::string> EditorDocument::DescribeDeleteLosses() const
{
	const std::vector<Entity> entities = GetSelectedEntities();

	if (entities.empty())
		return {};

	return SceneFragment::Capture(m_scene, entities, m_context.assets).GetIssues();
}

bool EditorDocument::Create(EditorCreateCommand::Create create)
{
	std::unique_ptr<EditorCreateCommand> command = std::make_unique<EditorCreateCommand>(std::move(create));
	const EditorCreateCommand* added = command.get();

	if (!Execute(std::move(command)))
		return false;

	SetSelection(added->GetIds());

	return true;
}

bool EditorDocument::Execute(std::unique_ptr<EditorCommand> command, std::uint64_t mergeKey)
{
	command->selection = m_selection;

	const EditorCommand* added = command.get();
	const bool changesTree = added->ChangesTree();

	EditorContext context = MakeContext();

	const bool savesAtOnce = added->SavesAtOnce();

	// such a command writes other files, which only fits to a scene which can be saved over its own
	if (savesAtOnce && (m_path.empty() || LosesOnSaveTo(m_path)))
	{
		Report("This needs a scene which is saved, and which can be saved without losing a part of it");

		return false;
	}

	const bool mayAddMaterials = added->MayAddMaterials();
	const std::unordered_set<std::string> materials = mayAddMaterials ? m_scene.GetMaterialNames() : std::unordered_set<std::string>();

	if (!m_history.Execute(std::move(command), context, mergeKey))
		return false;

	if (mayAddMaterials)
		for (const std::string& name : m_scene.GetMaterialNames())
			if (!materials.contains(name))
				m_addedMaterials.insert(name);

	m_revision++;

	if (changesTree)
		m_treeRevision++;

	if (savesAtOnce)
		SaveAs(m_path);

	return true;
}

bool EditorDocument::Undo()
{
	EditorContext context = MakeContext();
	const EditorCommand* command = m_history.Undo(context);

	if (command == nullptr)
		return false;

	Changed(*command);

	// what the step was about, if it is there
	if (std::ranges::any_of(command->selection, [this](std::uint64_t id) { return !Find(id).IsNull(); }))
		SetSelection(command->selection);

	if (command->SavesAtOnce())
		SaveAs(m_path);

	return true;
}

bool EditorDocument::Redo()
{
	EditorContext context = MakeContext();
	const EditorCommand* command = m_history.Redo(context);

	if (command == nullptr)
		return false;

	Changed(*command);

	if (command->SavesAtOnce())
		SaveAs(m_path);

	return true;
}

const EditorHistory& EditorDocument::GetHistory() const
{
	return m_history;
}

void EditorDocument::NotifyChanged()
{
	m_revision++;
}

std::uint64_t EditorDocument::GetRevision() const
{
	return m_revision;
}

std::uint64_t EditorDocument::GetTreeRevision() const
{
	return m_treeRevision;
}

std::uint64_t EditorDocument::GetLoadCount() const
{
	return m_loadCount;
}

void EditorDocument::SetBeforeClear(std::function<void()> action)
{
	m_beforeClear = std::move(action);
}

void EditorDocument::LeaveOutMaterials(const std::vector<std::string>& names)
{
	m_addedMaterials.insert(names.begin(), names.end());
	m_otherMaterials.insert(names.begin(), names.end());
}

void EditorDocument::ForgetLeftOutMaterials(const std::vector<std::string>& names)
{
	for (const std::string& name : names)
	{
		m_addedMaterials.erase(name);
		m_otherMaterials.erase(name);
	}
}

std::vector<MaterialAccess::Info> EditorDocument::GetMaterials() const
{
	std::vector<MaterialAccess::Info> materials = MaterialAccess::GetMaterials(m_scene);

	if (m_otherMaterials.empty())
		return materials;

	for (MaterialAccess::Info& material : materials)
		material.userCount = static_cast<size_t>(std::ranges::count_if(MaterialAccess::GetUsers(m_scene, material.name),
			[this](Entity entity) { return IsListed(entity); }));

	std::erase_if(materials, [this](const MaterialAccess::Info& material)
		{
			return material.userCount == 0 && m_otherMaterials.contains(material.name);
		});

	return materials;
}

void EditorDocument::ClearScene()
{
	if (m_beforeClear)
		m_beforeClear();

	// the history holds shared objects of the scene, so it goes first
	m_history.Clear();
	m_saveLosses.clear();
	m_selection.clear();
	m_selected.clear();

	m_scene.RemoveAllEntities(m_context.graphics);

	// materials of the scene before would be saved with the next one
	std::unordered_set<std::string> materials = m_scene.GetMaterialNames();
	m_scene.ReleaseUnusedMaterials(m_context.graphics, materials);
	m_addedMaterials.clear();
	m_otherMaterials.clear();

	// names are counted per scene, not on from the one before
	m_scene.ResetNameCounters();

	m_scene.GetEnvironment() = {};
	m_scene.GetPostProcess() = {};
	m_scene.SetTimeScale(1.0f);

	m_viewCamera = {};
	m_sceneCamera.reset();
}

void EditorDocument::FinishNewScene()
{
	Entity camera = m_scene.GetActiveCamera();

	if (!IsListed(camera))
	{
		camera = {};
		m_scene.GetRegistry().ForEach<CameraComponent>([&](Entity entity, const CameraComponent&)
			{
				if (IsListed(entity))
					camera = entity;
			});
	}

	if (!camera.IsNull())
		m_sceneCamera = m_scene.GetRegistry().Get<IdComponent>(camera).id;

	if (m_createViewCamera)
		m_viewCamera = m_createViewCamera(m_scene, camera);

	m_revision++;
	m_treeRevision++;
	m_loadCount++;
}

EditorContext EditorDocument::MakeContext()
{
	return { m_scene, m_context, [this](std::uint64_t id) { return Find(id); }, m_issues };
}

std::vector<std::uint64_t> EditorDocument::GetSelectedWith(const std::string& component) const
{
	std::vector<std::uint64_t> ids;

	for (const std::uint64_t id : m_selection)
	{
		const Entity entity = Find(id);

		if (entity.IsNull())
			continue;

		const std::vector<ComponentAccess::Component> components = ComponentAccess::GetComponents(m_scene, entity);
		const auto found = std::ranges::find(components, component, &ComponentAccess::Component::name);

		if (found != components.end() && found->isEditable)
			ids.push_back(id);
	}

	return ids;
}

void EditorDocument::Changed(const EditorCommand& command)
{
	m_revision++;

	if (command.ChangesTree())
		m_treeRevision++;
}
