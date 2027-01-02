#pragma once
#include "EditorHistory.h"
#include "Scene/SceneFragment.h"

// the commands of the editor. All of them refer to entities by their ids

// changes components of some entities by any code, and keeps each one as bytes before and after. Fields and transforms
class EditorComponentCommand : public EditorCommand
{
public:
	// changes one component of an entity and reports what it couldn't use
	using Change = std::function<void(EditorContext& context, Entity entity)>;

	EditorComponentCommand(std::vector<std::uint64_t> ids, std::string component, Change change);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;
	virtual bool Merge(EditorCommand& next) override;
	virtual bool MayAddMaterials() const override { return true; }

private:
	struct Target
	{
		std::uint64_t id = 0;
		std::vector<std::byte> before;
		std::vector<std::byte> after;
	};

private:
	std::vector<std::uint64_t> m_ids;
	std::string m_component;
	Change m_change; // empty once it ran
	std::vector<Target> m_targets;
};

// the changes which EditorComponentCommand is given. Together with the other commands, the only callers of the
// functions of ComponentAccess which change something
namespace EditorChanges
{
	EditorComponentCommand::Change SetField(std::string component, std::string path, DynamicValue value);
	// only the numbers of a vector whose bit of the mask is set
	EditorComponentCommand::Change SetChannels(std::string component, std::string path, std::vector<float> values, unsigned int mask);
	// an empty path leaves a field out
	EditorComponentCommand::Change SetAsset(std::string component, std::string idPath, std::string pathPath, std::uint64_t id, std::string assetPath);
	EditorComponentCommand::Change SetCount(std::string component, std::string path, size_t count);
	EditorComponentCommand::Change RemoveElement(std::string component, std::string path, size_t index);
}

class EditorRenameCommand : public EditorCommand
{
public:
	EditorRenameCommand(std::uint64_t id, std::string name);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;
	virtual bool ChangesTree() const override;

private:
	std::uint64_t m_id;
	std::string m_name;
	std::optional<unsigned int> m_index; // chosen by the scene the first time
	std::string m_oldName;
	unsigned int m_oldIndex = 0;
};

// why the entities can't become children of the parent, empty if they can. Null parent: they become roots
std::string GetReparentProblem(const Scene& scene, std::span<const Entity> entities, Entity parent);

// moves entities to another parent and keeps where they are in the world
class EditorReparentCommand : public EditorCommand
{
public:
	EditorReparentCommand(std::vector<std::uint64_t> ids, std::optional<std::uint64_t> parent);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;
	virtual bool ChangesTree() const override;

private:
	struct Move
	{
		std::uint64_t id = 0;
		std::optional<std::uint64_t> oldParent;
		std::vector<std::uint64_t> following; // siblings behind it, which have to stay behind it
		std::vector<std::byte> transform;
	};

private:
	std::vector<std::uint64_t> m_ids;
	std::optional<std::uint64_t> m_parent;
	std::vector<Move> m_moves;
};

class EditorAddComponentCommand : public EditorCommand
{
public:
	virtual bool MayAddMaterials() const override { return true; }

	EditorAddComponentCommand(std::vector<std::uint64_t> ids, std::string component);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;

private:
	std::vector<std::uint64_t> m_ids;
	std::string m_component;
	std::vector<std::uint64_t> m_added; // those which didn't have it
};

class EditorRemoveComponentCommand : public EditorCommand
{
public:
	EditorRemoveComponentCommand(std::vector<std::uint64_t> ids, std::string component);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;

private:
	struct Removed
	{
		std::uint64_t id = 0;
		// the component, then those which changed or went with it, in the order in which they are loaded again
		std::vector<std::pair<std::string, std::vector<std::byte>>> components;
	};

private:
	std::vector<std::uint64_t> m_ids;
	std::string m_component;
	std::vector<Removed> m_removed;
};

// removes entities with everything below them, undo brings them back with their ids
class EditorDeleteCommand : public EditorCommand
{
public:
	explicit EditorDeleteCommand(std::vector<std::uint64_t> ids);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;
	virtual bool ChangesTree() const override;

private:
	std::vector<std::uint64_t> m_ids;
	std::optional<SceneFragment> m_fragment;
};

// entities made by any code, such as of a menu or a duplicate. Undo keeps them as a fragment for redo
class EditorCreateCommand : public EditorCommand
{
public:
	// makes the entities and returns those which have no other one of them above
	using Create = std::function<std::vector<Entity>(EditorContext& context)>;

	explicit EditorCreateCommand(Create create);

	virtual bool MayAddMaterials() const override { return true; }

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;
	virtual bool ChangesTree() const override;

	// the ids of the roots, after Do
	const std::vector<std::uint64_t>& GetIds() const;

private:
	Create m_create; // empty once it ran
	std::vector<std::uint64_t> m_ids;
	std::optional<SceneFragment> m_fragment;
};
