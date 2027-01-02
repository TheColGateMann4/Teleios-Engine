#pragma once
#include "EditorCommands.h"
#include "Scene/MaterialAccess.h"

#include <filesystem>
#include <span>
#include <unordered_map>
#include <unordered_set>

// new values of the transform of an entity, relative to its parent
struct EditorTransform
{
	std::uint64_t id = 0;
	std::optional<DirectX::XMFLOAT3> position;
	std::optional<DirectX::XMFLOAT4> rotation;
	std::optional<DirectX::XMFLOAT3> scale;
};

// the scene which is edited: its file, what is selected and what can be undone. Every change goes through it, as a
// command of the history. It draws nothing and works on a scene with or without Graphics
class EditorDocument
{
public:
	// makes the camera of the viewport in the scene and activates it. 'sceneCamera' is the one of the file, null without
	using CreateViewCamera = std::function<Entity(Scene& scene, Entity sceneCamera)>;

	// the context of loads, with its graphics for a scene with meshes. The document is empty until New or Open
	EditorDocument(Scene& scene, SceneLoadContext context, size_t historyLimit = EditorHistory::defaultByteLimit);

public: // files
	// sky, light from all sides and post process of a new scene
	static void SetNewSceneLook(SceneEnvironment& environment, PostProcessSettings& postProcess);

	void SetViewCamera(CreateViewCamera create);
	// before the entities of the scene are removed, for who keeps some of its own in it
	void SetBeforeClear(std::function<void()> action);
	// materials which someone else added to the scene, left out of saves unless a listed entity uses them
	void LeaveOutMaterials(const std::vector<std::string>& names);
	// after they were taken out of the scene again
	void ForgetLeftOutMaterials(const std::vector<std::string>& names);
	// what a list of materials shows: without those of others which no listed entity uses, which the counts are of
	std::vector<MaterialAccess::Info> GetMaterials() const;

	// a camera and a sun
	void New();

	// false and a new scene if the file can't be read, the issues tell why
	bool Open(const std::filesystem::path& path);

	// the scene of a copy, such as one of an autosave, as unsaved work on 'original', which may be empty. 'losses' are
	// those which the original had when the copy was made
	bool Restore(const std::filesystem::path& copy, const std::filesystem::path& original, std::vector<std::string> losses);

	// the content of a file of the scene as it is now, as a save would write it. The file of the scene is not touched
	SceneSaveResult Serialize();

	// into the file it came from, false without one
	bool Save();

	// writes a temporary file first and then replaces, so a failure leaves the old one. False if it failed, or if it
	// is the opened file and that would lose something which was not accepted
	bool SaveAs(const std::filesystem::path& path);

	// what a save over the opened file would not keep, such as a sound whose clip is gone. Empty if it comes back as it is
	const std::vector<std::string>& GetSaveLosses() const;
	bool LosesOnSaveTo(const std::filesystem::path& path) const;
	void AcceptSaveLosses();

	const std::filesystem::path& GetPath() const; // empty for a scene which was never saved
	std::string GetName() const;
	bool IsModified() const;

public: // what couldn't be loaded, saved or changed
	const std::vector<std::string>& GetIssues() const;
	void Report(std::string issue);
	void ClearIssues();

public: // entities
	Scene& GetScene();
	const Scene& GetScene() const;
	// what loads and changes need. The only place which gives it
	const SceneLoadContext& GetContext() const;

	// null if no living entity has the id. Fast, unlike FindEntityById
	Entity Find(std::uint64_t id) const;

	// not for the camera of the viewport and for what is gone
	bool IsListed(Entity entity) const;

public: // selection, by id, in the order in which they were selected
	const std::vector<std::uint64_t>& GetSelection() const;
	std::vector<Entity> GetSelectedEntities() const; // those which are there
	bool IsSelected(std::uint64_t id) const;
	void Select(std::uint64_t id); // only this one
	void ToggleSelection(std::uint64_t id);
	void SetSelection(std::vector<std::uint64_t> ids);
	void ClearSelection();

public: // changes of the selected entities, each one is a step of undo
	bool SetField(const std::string& component, const std::string& path, const DynamicValue& value, std::uint64_t mergeKey = 0);
	// only the numbers of a vector whose bit of the mask is set, the others stay as they are for each entity
	bool SetChannels(const std::string& component, const std::string& path, std::vector<float> values, unsigned int mask, std::uint64_t mergeKey = 0);
	// both fields of a reference to an asset as one step, an empty path of a field leaves it out
	bool SetAsset(const std::string& component, const std::string& idPath, const std::string& pathPath, std::uint64_t id, const std::string& assetPath);
	bool SetCount(const std::string& component, const std::string& path, size_t count);
	bool RemoveElement(const std::string& component, const std::string& path, size_t index);
	bool AddComponent(const std::string& component);
	bool RemoveComponent(const std::string& component);

	bool Rename(std::uint64_t id, std::string name);

	// of any entities, not only selected ones
	bool SetTransforms(std::vector<EditorTransform> transforms, std::uint64_t mergeKey = 0);

	// null parent: they become roots. False and an issue if they can't
	bool Reparent(std::vector<std::uint64_t> ids, std::optional<std::uint64_t> parent);

	// of the selected ones, with everything below them
	bool Delete();
	// what an undo of Delete would not bring back, empty if all of it
	std::vector<std::string> DescribeDeleteLosses() const;

	// entities made by the function, which are selected then
	bool Create(EditorCreateCommand::Create create);

public: // history
	bool Execute(std::unique_ptr<EditorCommand> command, std::uint64_t mergeKey = 0);
	bool Undo();
	bool Redo();
	// undoes the last step for good, there is nothing to redo then
	bool DiscardStep();
	const EditorHistory& GetHistory() const;

	// after a change of the scene which is part of the last step, so that panels read it again
	void NotifyChanged();

public: // change counters, for what the panels keep
	std::uint64_t GetRevision() const; // of the scene: every change, undo and load
	std::uint64_t GetTreeRevision() const; // of names, places and which entities there are
	std::uint64_t GetLoadCount() const; // of New and Open

private:
	bool ChangeSelected(const std::string& component, EditorComponentCommand::Change change, std::uint64_t mergeKey = 0);
	void FindSaveLosses(const std::filesystem::path& path, const std::vector<std::string>& loadIssues);
	void ClearScene();
	void FinishNewScene();
	// for the time of a save: the camera of the scene is the active one and bodies are where their entities are
	void PrepareSave();
	void FinishSave();
	// added materials which nothing uses
	std::unordered_set<std::string> GetUnusedAddedMaterials() const;
	EditorContext MakeContext();
	std::vector<std::uint64_t> GetSelectedWith(const std::string& component) const;
	void Changed(const EditorCommand& command);

private:
	Scene& m_scene;
	SceneLoadContext m_context;
	CreateViewCamera m_createViewCamera;
	std::function<void()> m_beforeClear;
	EditorHistory m_history;

	std::filesystem::path m_path;
	std::vector<std::string> m_issues;
	std::vector<std::string> m_saveLosses; // of m_path
	std::unordered_set<std::string> m_addedMaterials; // by commands since the scene was opened
	std::unordered_set<std::string> m_otherMaterials; // see LeaveOutMaterials

	Entity m_viewCamera;
	std::optional<std::uint64_t> m_sceneCamera; // the active one of the saved scene

	std::vector<std::uint64_t> m_selection;
	std::unordered_set<std::uint64_t> m_selected; // the same, for the tree

	// made again after entities came or went
	mutable std::unordered_map<std::uint64_t, Entity> m_ids;
	mutable std::optional<std::uint64_t> m_idRevision;

	std::uint64_t m_revision = 0;
	std::uint64_t m_treeRevision = 0;
	std::uint64_t m_loadCount = 0;
};
