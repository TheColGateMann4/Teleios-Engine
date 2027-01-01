// the check of the content of scene and prefab files by itself, so that the importer doesn't link the scene and its systems
#include "SceneFile.h"

#include "Macros/ErrorMacros.h"

namespace
{
	void Check(const ObjectReader& reader, PacketReader& values)
	{
		THROW_INTERNAL_ERROR_IF("Scene content: it is damaged or cut off", !reader.IsValid() || !values.IsValid());
	}

	std::uint32_t ReadCount(ObjectReader& reader)
	{
		const std::uint32_t count = reader.GetValues().ReadCount(sizeof(std::uint32_t));
		Check(reader, reader.GetValues());

		return count;
	}

	void SkipObjects(ObjectReader& reader, std::uint32_t count)
	{
		for (std::uint32_t i = 0; i < count; i++)
		{
			reader.Skip();
			Check(reader, reader.GetValues());
		}
	}
}

bool SceneFile::CheckContent(std::span<const std::byte> data)
{
	ObjectReader reader(data);
	PacketReader& values = reader.GetValues();
	Check(reader, values);

	const std::uint8_t hasSettings = values.Read<std::uint8_t>();
	THROW_INTERNAL_ERROR_IF("Scene content: it is damaged or cut off", !values.IsValid() || hasSettings > 1);

	if (hasSettings != 0)
	{
		SkipObjects(reader, 1); // settings
		values.Read<std::uint64_t>(); // active camera
	}

	SkipObjects(reader, ReadCount(reader)); // materials
	SkipObjects(reader, ReadCount(reader)); // shapes

	const std::uint32_t entityCount = ReadCount(reader);

	size_t childCount = 0;

	for (std::uint32_t i = 0; i < entityCount; i++)
	{
		values.Read<std::uint64_t>(); // id
		values.ReadString();
		values.Read<std::uint32_t>(); // name index
		childCount += values.ReadArray<std::uint64_t>().size();
		Check(reader, values);
	}

	THROW_INTERNAL_ERROR_IF("Scene content: a prefab needs exactly one entity without a parent", hasSettings == 0 && childCount + 1 != entityCount);

	const std::uint32_t typeCount = ReadCount(reader);

	for (std::uint32_t i = 0; i < typeCount; i++)
		values.ReadString();

	for (std::uint32_t i = 0; i < entityCount; i++)
	{
		const std::uint32_t count = ReadCount(reader);

		for (std::uint32_t j = 0; j < count; j++)
		{
			THROW_INTERNAL_ERROR_IF("Scene content: a component has a type which doesn't exist", values.Read<std::uint32_t>() >= typeCount);
			SkipObjects(reader, 1);
		}
	}

	// tables, only there if something is in them
	if (!values.IsAtEnd())
	{
		const std::uint32_t tableCount = ReadCount(reader);

		THROW_INTERNAL_ERROR_IF("Scene content: there is data after its end", tableCount == 0);

		for (std::uint32_t i = 0; i < tableCount; i++)
		{
			values.ReadString();
			const std::uint64_t size = values.Read<std::uint64_t>();

			THROW_INTERNAL_ERROR_IF("Scene content: a table is cut off", !values.IsValid() || size > values.GetRemaining());

			values.ReadBytes(static_cast<size_t>(size));
		}
	}

	THROW_INTERNAL_ERROR_IF("Scene content: there is data after its end", !values.IsValid() || !values.IsAtEnd());

	return hasSettings != 0;
}
