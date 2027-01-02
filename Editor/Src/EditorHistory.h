#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/SceneFile.h"

class Scene;

// what a command works on. Entities are found by their ids only, since handles don't outlive a delete and its undo
struct EditorContext
{
	Scene& scene;
	const SceneLoadContext& load;
	std::function<Entity(std::uint64_t id)> find; // null if no living entity has the id
	std::vector<std::string>& issues; // what couldn't be done
};

class EditorCommand
{
public:
	EditorCommand() = default;
	EditorCommand(const EditorCommand&) = delete;
	EditorCommand& operator=(const EditorCommand&) = delete;
	virtual ~EditorCommand() = default;

public:
	// the first time and again after Undo. False of the first time: nothing was changed, the command is not kept
	virtual bool Do(EditorContext& context) = 0;
	virtual void Undo(EditorContext& context) = 0;

	// what it holds, in bytes
	virtual size_t GetSize() const = 0;

	// true if 'next', which was done already, is a part of the same step, which takes it over then
	virtual bool Merge(EditorCommand& next);

	// whether it changes names, places in the tree or which entities there are
	virtual bool ChangesTree() const;

	// whether materials which appear while it runs were made for objects, which an editor leaves out of a save once
	// nothing uses them. Not for commands which make materials of the user
	virtual bool MayAddMaterials() const;

	// whether it writes files besides the scene, so that the scene has to be saved with it, also with its undo
	virtual bool SavesAtOnce() const { return false; }

	// ids which were selected when it ran, which undo selects again
	std::vector<std::uint64_t> selection;
};

// the undo history. It is limited by the bytes of its commands, the oldest ones are forgotten first
class EditorHistory
{
public:
	static constexpr size_t defaultByteLimit = 256 * 1024 * 1024;

public:
	explicit EditorHistory(size_t byteLimit = defaultByteLimit);

public:
	// does the command and keeps it, false if it changed nothing. Commands with the same key other than 0 which follow
	// each other are one step, such as those of one drag of a slider
	bool Execute(std::unique_ptr<EditorCommand> command, EditorContext& context, std::uint64_t mergeKey = 0);

	// nullptr if there is nothing to undo or redo, else the command which was undone or done
	const EditorCommand* Undo(EditorContext& context);
	const EditorCommand* Redo(EditorContext& context);

	// undoes the last step and forgets it, for a drag which is taken back
	const EditorCommand* Discard(EditorContext& context);

	bool CanUndo() const;
	bool CanRedo() const;

	void Clear();

	// the state which was saved. A new history counts as saved
	void MarkSaved();
	bool IsSaved() const;
	// no state is the saved one, such as after work was taken from a copy
	void MarkUnsaved();

	// names what is there: the same after an undo and its redo
	std::uint64_t GetState() const;

	size_t GetSize() const;
	size_t GetUndoCount() const;

private:
	struct Step
	{
		std::unique_ptr<EditorCommand> command;
		std::uint64_t mergeKey = 0;
		// names the state before and after it
		std::uint64_t before = 0;
		std::uint64_t after = 0;
		size_t size = 0;
	};

private:
	void DropRedo();
	void Trim();

private:
	size_t m_byteLimit;
	size_t m_size = 0;
	std::vector<Step> m_steps;
	std::unique_ptr<EditorCommand> m_discarded;
	size_t m_position = 0; // steps which are done
	std::uint64_t m_baseState = 0; // before the first step
	std::uint64_t m_lastState = 0;
	std::uint64_t m_savedState = 0;
};
