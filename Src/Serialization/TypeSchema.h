#pragma once
#include "Serialization/DynamicObject.h"

#include <filesystem>
#include <span>

// descriptions of types as data, for programs which don't have the C++ types, such as an editor. A game saves those of
// its components into a file, extension .types, and the editor makes DynamicObjects of them

struct SchemaArray
{
	std::uint64_t minCount = 0;
	std::uint64_t maxCount = 0;
};

struct SchemaValue
{
	ValueKind kind = ValueKind::Bool; // of the innermost elements, never Array
	std::uint32_t index = 0; // of a struct into TypeSchema::structs, of an enum into TypeSchema::enums
	std::vector<SchemaArray> arrays; // the arrays around it, outermost first
};

struct SchemaField
{
	std::string name;
	std::vector<std::string> oldNames;
	SchemaValue value;
	std::optional<double> minimum;
	std::optional<double> maximum;
};

struct SchemaStruct
{
	std::string name;
	std::vector<SchemaField> fields;
	DynamicObject defaults; // one field for each of the fields above, in their order

	// also by an old name, nullptr if there is none
	const SchemaField* FindField(std::string_view name) const;
};

struct SchemaOldName
{
	std::string name;
	std::uint32_t value = 0; // index into the values
};

struct SchemaEnum
{
	std::string name;
	std::vector<std::string> values;
	std::vector<SchemaOldName> oldNames;
	std::uint32_t zero = 0; // the value of new elements of arrays

	// the name which the value has now, also found by an old one. nullptr if there is none
	const std::string* Find(std::string_view name) const;
};

class TypeSchema
{
public:
	static constexpr std::uint32_t version = 1;

public:
	// structs only refer to those before them, so no type contains itself
	std::vector<SchemaStruct> structs;
	std::vector<SchemaEnum> enums;
	std::vector<std::uint32_t> types; // the structs which the file was made for, the others are parts of them

public:
	// adds the type and all it consists of, with the values of default constructed objects
	void AddType(const TypeDescription& type);

	// one of 'types', nullptr if there is none with the name
	const SchemaStruct* FindType(std::string_view name) const;

	// a new element of an array, 'level' is how many arrays of the value it is inside of
	DynamicValue MakeDefault(const SchemaValue& value, size_t level = 0) const;

	// reads the fields of 'source' into 'target', which has the defaults of the type or former values, as if it was
	// saved and loaded. Returns what couldn't be used
	std::vector<std::string> Apply(const SchemaStruct& type, const DynamicObject& source, DynamicObject& target) const;

	// throws if the types don't fit together. Loading and ComponentTypes call it
	void Check() const;

public:
	std::vector<std::byte> Save() const;

	// throws for damaged data and other versions
	static TypeSchema Load(std::span<const std::byte> data);

	void SaveToFile(const std::filesystem::path& path) const;
	static TypeSchema LoadFromFile(const std::filesystem::path& path);

private:
	std::uint32_t AddStruct(const TypeDescription& type);
	std::uint32_t AddEnum(const EnumDescription& enumeration);

private:
	// what was added already
	std::unordered_map<const void*, std::uint32_t> m_added;
};
