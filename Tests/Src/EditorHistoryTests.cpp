// the undo history of the editor, with commands which only count
#include "EditorTestTools.h"

#include <doctest/doctest.h>

namespace
{
	// adds to a number, and merges with one of the same number
	class AddCommand : public EditorCommand
	{
	public:
		AddCommand(int& value, int added, size_t size = 100)
			:
			m_value(value),
			m_added(added),
			m_size(size)
		{}

		virtual bool Do(EditorContext&) override
		{
			m_value += m_added;
			return m_added != 0;
		}

		virtual void Undo(EditorContext&) override
		{
			m_value -= m_added;
		}

		virtual size_t GetSize() const override
		{
			return m_size;
		}

		virtual bool Merge(EditorCommand& next) override
		{
			m_added += static_cast<AddCommand&>(next).m_added;
			return true;
		}

	private:
		int& m_value;
		int m_added;
		size_t m_size;
	};

	struct Numbers
	{
		Scene scene;
		SceneLoadContext load;
		std::vector<std::string> issues;
		EditorContext context{ scene, load, [](std::uint64_t) { return Entity(); }, issues };
		int value = 0;

		bool Add(EditorHistory& history, int added, std::uint64_t key = 0, size_t size = 100)
		{
			return history.Execute(std::make_unique<AddCommand>(value, added, size), context, key);
		}
	};
}

TEST_SUITE("EditorHistory")
{
	TEST_CASE("steps are undone and done again, and a new one drops what was undone")
	{
		Numbers numbers;
		EditorHistory history;

		CHECK(history.IsSaved());
		CHECK_FALSE(history.CanUndo());
		CHECK_FALSE(numbers.Add(history, 0));
		CHECK_FALSE(history.CanUndo());

		numbers.Add(history, 1);
		numbers.Add(history, 10);
		CHECK_FALSE(history.IsSaved());

		CHECK(history.Undo(numbers.context) != nullptr);
		CHECK(numbers.value == 1);
		CHECK(history.CanRedo());
		CHECK(history.Redo(numbers.context) != nullptr);
		CHECK(numbers.value == 11);

		history.Undo(numbers.context);
		numbers.Add(history, 100);
		CHECK_FALSE(history.CanRedo());
		CHECK(numbers.value == 101);
		CHECK(history.GetSize() == 200);
	}

	TEST_CASE("it knows which state was saved")
	{
		Numbers numbers;
		EditorHistory history;

		numbers.Add(history, 1);
		history.MarkSaved();
		CHECK(history.IsSaved());

		history.Undo(numbers.context);
		CHECK_FALSE(history.IsSaved());
		history.Redo(numbers.context);
		CHECK(history.IsSaved());

		// another step in the place of the saved one is not the saved state
		history.Undo(numbers.context);
		numbers.Add(history, 1);
		CHECK_FALSE(history.IsSaved());

		history.Clear();
		CHECK(history.IsSaved());
		CHECK(history.GetSize() == 0);
	}

	TEST_CASE("steps of one drag are one")
	{
		Numbers numbers;
		EditorHistory history;

		numbers.Add(history, 1, 7);
		numbers.Add(history, 2, 7);
		numbers.Add(history, 3, 7);
		CHECK(history.GetUndoCount() == 1);

		// another key, and no key
		numbers.Add(history, 10, 8);
		numbers.Add(history, 100);
		numbers.Add(history, 100);
		CHECK(history.GetUndoCount() == 4);

		while (history.Undo(numbers.context) != nullptr)
		{}

		CHECK(numbers.value == 0);

		// a saved state stays one which undo reaches
		history.Clear();
		numbers.Add(history, 1, 9);
		history.MarkSaved();
		numbers.Add(history, 1, 9);
		CHECK(history.GetUndoCount() == 2);
		history.Undo(numbers.context);
		CHECK(history.IsSaved());
	}

	TEST_CASE("the oldest steps are forgotten at the limit of bytes")
	{
		Numbers numbers;
		EditorHistory history(250);

		history.MarkSaved();

		for (int i = 0; i < 5; i++)
			numbers.Add(history, 1);

		CHECK(history.GetUndoCount() == 2);
		CHECK(history.GetSize() == 200);

		while (history.Undo(numbers.context) != nullptr)
		{}

		CHECK(numbers.value == 3);
		// the saved state is gone with the steps
		CHECK_FALSE(history.IsSaved());

		// one which is larger than the limit can still be undone
		numbers.Add(history, 1, 0, 1000);
		CHECK(history.CanUndo());
	}
}
