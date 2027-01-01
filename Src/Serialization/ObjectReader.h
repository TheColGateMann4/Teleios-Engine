#pragma once
#include "Networking/PacketReader.h"
#include "Serialization/ObjectWriter.h"

struct SchemaField;
struct SchemaStruct;
struct SchemaValue;
class TypeSchema;

// reads what ObjectWriter wrote. Never throws for bad content: the reader is invalid after damaged data.
// Fields which are missing or can't be used keep the value which the object had before, and GetIssues tells about the latter
class ObjectReader
{
public:
	// returns a null entity for unknown ids
	using IdToEntity = std::function<Entity(std::uint64_t)>;

public:
	// the data has to live as long as the reader. Without the function all entities are read as null
	explicit ObjectReader(std::span<const std::byte> data, IdToEntity idToEntity = nullptr);

public:
	// false if the data is damaged. Fields read before that are changed already
	template<class T>
	bool Read(T& object)
	{
		return Read(GetType<T>(), &object);
	}

	bool Read(const TypeDescription& type, void* object);

	// all of an object whose type isn't known, from the names and kinds in the data
	bool Read(DynamicObject& object);

	// like a described type: the object has the defaults of the type or former values, fields of the data are
	// converted into them by the same rules
	bool Read(const TypeSchema& schema, const SchemaStruct& type, DynamicObject& object);

	// for copies which read the same data for other entities
	void SetIdToEntity(IdToEntity idToEntity);

	// past an object whose type isn't known
	void Skip();

	// the same, and adds the ids of the entities which the object refers to
	void Skip(std::vector<std::uint64_t>& entityIds);

	// for values between the objects
	PacketReader& GetValues();

	bool IsValid() const;

	// fields whose content could not be used, one text for each. Fields the type doesn't have anymore are none
	const std::vector<std::string>& GetIssues() const;

private:
	// where a value is, only turned into text for an issue
	struct Path
	{
		const Path* parent = nullptr;
		std::string_view name; // empty for an element of an array
		size_t index = 0;
	};

private:
	void ReadFields(PacketReader& reader, const TypeDescription& type, void* object, const Path& path, unsigned int depth);

	void ReadFields(PacketReader& reader, DynamicObject& object, const Path& path, unsigned int depth);
	void ReadValue(PacketReader& reader, DynamicValue& value, const Path& path, unsigned int depth);
	Entity ReadEntity(PacketReader& reader, const Path& path);

	void ReadFields(PacketReader& reader, const TypeSchema& schema, const SchemaStruct& type, DynamicObject& object, const Path& path, unsigned int depth);

	// 'level' is how many arrays of the field the value is inside of
	bool ReadValue(PacketReader& reader, ValueKind storedKind, const TypeSchema& schema, const SchemaField& field, size_t level,
		DynamicValue& value, const Path& path, unsigned int depth);

	void CollectEntities(PacketReader& reader, ValueKind kind, std::vector<std::uint64_t>& entityIds, unsigned int depth);

	// true if the value was used, an unusable one is not always read to its end
	bool ReadValue(PacketReader& reader, ValueKind storedKind, const ValueDescription& description, const FieldDescription& field,
		void* value, const Path& path, unsigned int depth);

	bool ReadNumber(PacketReader& reader, ValueKind storedKind, ValueKind kind, const FieldDescription& field, void* value, const Path& path);
	bool ReadFloats(PacketReader& reader, const FieldDescription& field, void* value, size_t count, const Path& path);
	bool ReadArray(PacketReader& reader, const ArrayDescription& array, const FieldDescription& field, void* value, const Path& path, unsigned int depth);

	// false if the array or one inside of it doesn't fit, else moves the reader past it. Arrays of arrays are checked
	// as a whole before they are changed, so that they are not left half read
	bool CheckArray(PacketReader& reader, const ArrayDescription& array, unsigned int depth);

	// nullptr and invalid if the index is unknown
	const std::string* ReadName(PacketReader& reader);

	void AddIssue(const Path& path, const std::string& text);
	static std::string GetText(const Path& path);

private:
	PacketReader m_values;
	IdToEntity m_idToEntity;
	std::vector<std::string> m_names;
	std::vector<std::string> m_issues;
};
