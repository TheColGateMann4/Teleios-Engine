#pragma once
#include "Networking/PacketWriter.h"
#include "Serialization/DynamicObject.h"
#include "Serialization/TypeDescription.h"

// saves objects of described types. Fields are stored with their names, so that a file can still be loaded after fields
// were added, removed, moved or changed to a similar type
class ObjectWriter
{
public:
	// what stands for an entity in the data
	using EntityToId = std::function<std::uint64_t(Entity)>;

	static constexpr std::uint64_t nullEntityId = std::numeric_limits<std::uint64_t>::max();

public:
	// without the function, writing an entity which isn't null throws
	explicit ObjectWriter(EntityToId entityToId = nullptr);

public:
	template<class T>
	void Write(const T& object)
	{
		Write(GetType<T>(), &object);
	}

	void Write(const TypeDescription& type, const void* object);

	// the same bytes as for a described type with these fields
	void Write(const DynamicObject& object);

	// for values between the objects, which have to be read in the same order
	PacketWriter& GetValues();

	// the table of names followed by everything written. The writer is empty afterwards
	std::vector<std::byte> Finish();

private:
	void WriteFields(PacketWriter& writer, const TypeDescription& type, const void* object);
	void WriteValue(PacketWriter& writer, const ValueDescription& description, const void* value);
	void WriteFields(PacketWriter& writer, const DynamicObject& object);
	void WriteValue(PacketWriter& writer, const DynamicValue& value);
	void WriteName(PacketWriter& writer, const std::string& name);

private:
	EntityToId m_entityToId;
	PacketWriter m_values;
	std::vector<std::string> m_names;
	std::unordered_map<std::string, std::uint16_t> m_nameIndices;
};
