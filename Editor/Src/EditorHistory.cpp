#include "EditorHistory.h"

bool EditorCommand::Merge(EditorCommand&)
{
	return false;
}

bool EditorCommand::MayAddMaterials() const
{
	return false;
}

bool EditorCommand::ChangesTree() const
{
	return false;
}

EditorHistory::EditorHistory(size_t byteLimit)
	:
	m_byteLimit(byteLimit)
{

}

bool EditorHistory::Execute(std::unique_ptr<EditorCommand> command, EditorContext& context, std::uint64_t mergeKey)
{
	if (!command->Do(context))
		return false;

	const bool isAtEnd = m_position == m_steps.size();

	DropRedo();

	// not into the saved state: it has to stay one which undo reaches
	if (mergeKey != 0 && isAtEnd && m_position > 0 && m_steps.back().mergeKey == mergeKey && m_steps.back().after != m_savedState
		&& m_steps.back().command->Merge(*command))
	{
		Step& step = m_steps.back();

		m_size -= step.size;
		step.size = step.command->GetSize();
		m_size += step.size;
		step.after = ++m_lastState;
	}
	else
	{
		Step step;
		step.mergeKey = mergeKey;
		step.before = GetState();
		step.after = ++m_lastState;
		step.size = command->GetSize();
		step.command = std::move(command);

		m_size += step.size;
		m_steps.push_back(std::move(step));
		m_position++;
	}

	Trim();

	return true;
}

const EditorCommand* EditorHistory::Undo(EditorContext& context)
{
	if (!CanUndo())
		return nullptr;

	Step& step = m_steps[m_position - 1];
	step.command->Undo(context);

	// a drag which goes on after it is a new step
	step.mergeKey = 0;
	m_position--;

	return step.command.get();
}

const EditorCommand* EditorHistory::Redo(EditorContext& context)
{
	if (!CanRedo())
		return nullptr;

	Step& step = m_steps[m_position];
	step.command->Do(context);
	m_position++;

	return step.command.get();
}

const EditorCommand* EditorHistory::Discard(EditorContext& context)
{
	if (!CanUndo())
		return nullptr;

	Undo(context);

	// kept until the next step, so that the caller can still ask it
	m_discarded = std::move(m_steps[m_position].command);
	DropRedo();

	return m_discarded.get();
}

bool EditorHistory::CanUndo() const
{
	return m_position > 0;
}

bool EditorHistory::CanRedo() const
{
	return m_position < m_steps.size();
}

void EditorHistory::Clear()
{
	m_steps.clear();
	m_discarded.reset();
	m_position = 0;
	m_size = 0;
	m_baseState = ++m_lastState;
	m_savedState = m_baseState;
}

void EditorHistory::MarkSaved()
{
	m_savedState = GetState();

	// what comes next doesn't belong to what is in the file
	if (m_position > 0)
		m_steps[m_position - 1].mergeKey = 0;
}

bool EditorHistory::IsSaved() const
{
	return m_savedState == GetState();
}

void EditorHistory::MarkUnsaved()
{
	m_savedState = (std::numeric_limits<std::uint64_t>::max)();
}

size_t EditorHistory::GetSize() const
{
	return m_size;
}

size_t EditorHistory::GetUndoCount() const
{
	return m_position;
}

std::uint64_t EditorHistory::GetState() const
{
	return m_position == 0 ? m_baseState : m_steps[m_position - 1].after;
}

void EditorHistory::DropRedo()
{
	while (m_steps.size() > m_position)
	{
		m_size -= m_steps.back().size;
		m_steps.pop_back();
	}
}

void EditorHistory::Trim()
{
	// the last step stays, whatever its size is
	while (m_size > m_byteLimit && m_steps.size() > 1 && m_position > 1)
	{
		m_size -= m_steps.front().size;
		m_baseState = m_steps.front().after;
		m_steps.erase(m_steps.begin());
		m_position--;
	}
}
