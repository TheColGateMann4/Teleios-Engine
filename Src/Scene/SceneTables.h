#pragma once
#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"
#include "Scene/ComponentTypes.h"

#include <cstring>
#include <map>
#include <span>

class SceneAssets;

// tables of scene files: objects which components share by pointer are saved once, and shared again after loading.
// A table is a struct with the name in files, the type of its objects and two functions:
//
//	struct DoorSoundTable
//	{
//		using Type = DoorSound;
//		static constexpr const char* name = "doorSounds";
//		static void Write(SceneTableWriter& context, const DoorSound& sound);
//		static std::shared_ptr<DoorSound> Read(SceneTableReader& context);
//	};
//
// SceneTables::Register<DoorSoundTable>() at startup. A component calls context.tables.Add<DoorSoundTable>(sound) for
// the index which it saves, and context.tables.Get<DoorSoundTable>(index) when it is loaded.
// An entry may refer to tables which were registered before its own, and to no others
class SceneTableCollector;
class SceneTableContents;
struct PreparationNeeds;

namespace SceneTables
{
	constexpr std::uint32_t noIndex = std::numeric_limits<std::uint32_t>::max(); // of a null pointer
}

// what writes one entry
struct SceneTableWriter
{
	SceneTableWriter(ObjectWriter& writer_, SceneTableCollector& tables_)
		:
		writer(writer_),
		tables(tables_)
	{}

	SceneTableWriter(const SceneTableWriter&) = delete;
	SceneTableWriter& operator=(const SceneTableWriter&) = delete;
	SceneTableWriter& operator=(SceneTableWriter&&) = delete;

	ObjectWriter& writer; // of this table
	SceneTableCollector& tables;
};

// what reads one entry. Read has to consume the whole entry, also when it refuses it
struct SceneTableReader
{
	SceneTableReader(ObjectReader& reader_, const SceneTableContents& tables_, const SceneLoadContext& load_, SceneAssets& assets_)
		:
		reader(reader_),
		tables(tables_),
		load(load_),
		assets(assets_),
		issueCount(reader_.GetIssues().size())
	{}

	SceneTableReader(const SceneTableReader&) = delete;
	SceneTableReader& operator=(const SceneTableReader&) = delete;
	SceneTableReader& operator=(SceneTableReader&&) = delete;

	ObjectReader& reader; // of this table
	const SceneTableContents& tables;
	const SceneLoadContext& load;
	SceneAssets& assets; // of this load
	std::string problem; // why the entry is refused, empty for a usable one
	size_t issueCount = 0;

	// the components which use a refused entry are left out
	void Refuse(std::string reason);

	// throws for damaged data, refuses the entry for fields which can't be used
	template<class T>
	void ReadObject(T& object)
	{
		THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", !reader.Read(object));

		if (reader.GetIssues().size() > issueCount)
			Refuse(reader.GetIssues()[issueCount]);

		issueCount = reader.GetIssues().size();
	}
};

// large arrays are written as bytes, not value by value
namespace SceneTables
{
	template<class T>
	void WriteBlock(PacketWriter& writer, const std::vector<T>& values)
	{
		static_assert(std::is_trivially_copyable_v<T>);

		THROW_INTERNAL_ERROR_IF("An array of a scene is too large", values.size() > std::numeric_limits<std::uint32_t>::max());

		writer.Write(static_cast<std::uint32_t>(values.size()));
		writer.WriteBytes(std::as_bytes(std::span(values)));
	}

	template<class T>
	std::vector<T> ReadBlock(PacketReader& reader)
	{
		static_assert(std::is_trivially_copyable_v<T>);

		// checked against what is left before the memory is allocated
		const std::uint32_t count = reader.ReadCount(sizeof(T));
		const std::span<const std::byte> bytes = reader.ReadBytes(static_cast<size_t>(count) * sizeof(T));

		THROW_INTERNAL_ERROR_IF("An array of a scene is cut off", !reader.IsValid());

		std::vector<T> values(count);

		if (count != 0)
			std::memcpy(values.data(), bytes.data(), bytes.size());

		return values;
	}
}

struct SceneTableType
{
	std::string name; // written into files, so it has to stay
	std::function<void(SceneTableWriter&, const void*)> write;
	std::function<std::shared_ptr<void>(SceneTableReader&)> read;

	// optional, for loading in the background: reads one entry like read, and adds what that will need. May run on a worker
	std::function<void(ObjectReader&, PreparationNeeds&)> collect;
};

namespace SceneTables
{
	// throws for a name which is registered already
	void Register(SceneTableType type);

	// in the order of reading
	const std::vector<SceneTableType>& GetAll();

	// what the entries of the tables need, with the reader standing where SceneTableContents::Read starts
	void CollectNeeds(PacketReader reader, PreparationNeeds& needs);

	template<class Table>
	SceneTableType Create()
	{
		SceneTableType type;
		type.name = Table::name;

		type.write = [](SceneTableWriter& context, const void* object)
			{
				Table::Write(context, *static_cast<const typename Table::Type*>(object));
			};

		type.read = [](SceneTableReader& context) -> std::shared_ptr<void> { return Table::Read(context); };

		// a table may have a static Collect, see SceneTableType::collect
		if constexpr (requires { &Table::Collect; })
			type.collect = &Table::Collect;

		return type;
	}

	template<class Table>
	void Register()
	{
		Register(Create<Table>());
	}
}

// the objects which the saved components refer to
class SceneTableCollector
{
public:
	// the assets of the save, which have to outlive this
	explicit SceneTableCollector(SceneAssets& assets);

public:
	SceneAssets& GetAssets();

	// index of the object in its table, noIndex for null
	template<class Table>
	std::uint32_t Add(std::shared_ptr<const typename Table::Type> object)
	{
		return Add(Table::name, std::move(object));
	}

	// nothing at all if there are no objects, so that such a file has no tables
	void Write(PacketWriter& writer);

	// the objects themselves as a load would have them, to be asked after Write, which adds more of them
	SceneTableContents GetContents() const;

private:
	struct Objects
	{
		std::vector<std::shared_ptr<const void>> list;
		std::unordered_map<const void*, std::uint32_t> indices;
	};

private:
	std::uint32_t Add(const char* name, std::shared_ptr<const void> object);

private:
	SceneAssets& m_assets;
	std::map<std::string, Objects, std::less<>> m_tables;
};

struct SceneTableEntry
{
	std::shared_ptr<void> object; // null if it was refused
	std::string problem;
};

// the tables of a loaded file
class SceneTableContents
{
	friend class SceneTableCollector;

public:
	// why the first refused entry can't be used, empty if there is none
	std::string FindProblem() const;

	// all of what is left in the reader. Throws for damaged data, tables which are not registered are skipped
	static SceneTableContents Read(PacketReader& reader, const SceneLoadContext& load, SceneAssets& assets);

public:
	// throws for an index which the table doesn't have
	template<class Table>
	const SceneTableEntry& Get(std::uint32_t index) const
	{
		const std::span<const SceneTableEntry> entries = GetEntries<Table>();

		THROW_INTERNAL_ERROR_IF("An entry of a table of the scene doesn't exist", index >= entries.size());

		return entries[index];
	}

	// to put other objects in place of some
	template<class Table>
	std::span<SceneTableEntry> ChangeEntries()
	{
		const auto found = m_tables.find(std::string_view(Table::name));

		return found == m_tables.end() ? std::span<SceneTableEntry>() : std::span<SceneTableEntry>(found->second);
	}

	template<class Table>
	std::span<const SceneTableEntry> GetEntries() const
	{
		const auto found = m_tables.find(std::string_view(Table::name));

		return found == m_tables.end() ? std::span<const SceneTableEntry>() : std::span<const SceneTableEntry>(found->second);
	}

private:
	std::map<std::string, std::vector<SceneTableEntry>, std::less<>> m_tables;
};
