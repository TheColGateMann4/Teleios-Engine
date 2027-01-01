#include "SceneTables.h"

#include "Assets/AssetPath.h"
#include "Scene/SceneTableTypes.h"

#include <algorithm>
#include <format>
#include <ranges>

namespace
{
	std::vector<SceneTableType>& GetTypes()
	{
		static std::vector<SceneTableType> types = CreateEngineSceneTables();

		return types;
	}
}

void SceneTables::Register(SceneTableType type)
{
	THROW_INTERNAL_ERROR_IF("A scene table needs a name and its functions", type.name.empty() || !type.write || !type.read);
	THROW_INTERNAL_ERROR_IF(("A scene table is registered twice: " + type.name).c_str(),
		std::ranges::find(GetTypes(), type.name, &SceneTableType::name) != GetTypes().end());

	GetTypes().push_back(std::move(type));
}

const std::vector<SceneTableType>& SceneTables::GetAll()
{
	return GetTypes();
}

void SceneTableReader::Refuse(std::string reason)
{
	// the first reason is the one which tells the most
	if (problem.empty())
		problem = std::move(reason);
}

SceneTableCollector::SceneTableCollector(const AssetLibrary* library)
	:
	m_pLibrary(library),
	m_isLibraryOpened(library != nullptr)
{

}

const AssetLibrary* SceneTableCollector::GetLibrary()
{
	if (!m_isLibraryOpened)
	{
		m_pLibrary = AssetPaths::GetLibrary();
		m_isLibraryOpened = true;
	}

	return m_pLibrary;
}

std::uint32_t SceneTableCollector::Add(const char* name, std::shared_ptr<const void> object)
{
	if (object == nullptr)
		return SceneTables::noIndex;

	Objects& objects = m_tables[name];
	const auto [found, isNew] = objects.indices.try_emplace(object.get(), static_cast<std::uint32_t>(objects.list.size()));

	if (isNew)
		objects.list.push_back(std::move(object));

	return found->second;
}

void SceneTableCollector::Write(PacketWriter& writer)
{
	std::vector<std::pair<std::string, std::vector<std::byte>>> written;

	// backwards, since writing an entry adds to the tables before its own
	for (const SceneTableType& type : std::views::reverse(SceneTables::GetAll()))
	{
		const auto found = m_tables.find(type.name);

		if (found == m_tables.end())
			continue;

		ObjectWriter table;
		table.GetValues().Write(static_cast<std::uint32_t>(found->second.list.size()));

		SceneTableWriter context(table, *this);

		for (size_t i = 0; i < found->second.list.size(); i++)
			type.write(context, found->second.list[i].get());

		written.emplace_back(type.name, table.Finish());
	}

	THROW_INTERNAL_ERROR_IF("A component uses a scene table which is not registered", written.size() != m_tables.size());

	if (written.empty())
		return;

	writer.Write(static_cast<std::uint32_t>(written.size()));

	for (const auto& [name, data] : written)
	{
		writer.WriteString(name);
		writer.Write(static_cast<std::uint64_t>(data.size()));
		writer.WriteBytes(data);
	}
}

SceneTableContents SceneTableContents::Read(PacketReader& reader, const SceneLoadContext& load)
{
	SceneTableContents contents;

	if (reader.IsAtEnd())
		return contents;

	std::map<std::string, std::span<const std::byte>, std::less<>> blocks;

	const std::uint32_t tableCount = reader.ReadCount(sizeof(std::uint32_t) + sizeof(std::uint64_t));

	for (std::uint32_t i = 0; i < tableCount; i++)
	{
		std::string name = reader.ReadString();
		const std::uint64_t size = reader.Read<std::uint64_t>();

		THROW_INTERNAL_ERROR_IF("A table of the scene is cut off", !reader.IsValid() || size > reader.GetRemaining());

		const std::span<const std::byte> block = reader.ReadBytes(static_cast<size_t>(size));

		THROW_INTERNAL_ERROR_IF("A table of the scene appears twice", !blocks.emplace(std::move(name), block).second);
	}

	THROW_INTERNAL_ERROR_IF("There is data after the end of the scene", tableCount == 0 || !reader.IsValid() || !reader.IsAtEnd());

	for (const SceneTableType& type : SceneTables::GetAll())
	{
		const auto found = blocks.find(type.name);

		if (found == blocks.end())
			continue;

		ObjectReader table(found->second);

		THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", !table.IsValid());

		const std::uint32_t count = table.GetValues().ReadCount(sizeof(std::uint32_t));

		THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", !table.GetValues().IsValid());

		std::vector<SceneTableEntry>& entries = contents.m_tables[type.name];
		entries.reserve(count);

		for (std::uint32_t i = 0; i < count; i++)
		{
			SceneTableReader context(table, contents, load);

			std::shared_ptr<void> object = type.read(context);

			THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", !table.IsValid() || !table.GetValues().IsValid());

			if (!context.problem.empty())
				object = nullptr;

			entries.push_back({ std::move(object), std::move(context.problem) });
		}

		THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", !table.GetValues().IsAtEnd());
	}

	return contents;
}
