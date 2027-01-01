#include "TypeSchema.h"

#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <unordered_set>

namespace
{
	constexpr std::uint32_t magic = 0x53455954; // "TYES"
	constexpr size_t headerSize = 2 * sizeof(std::uint32_t) + sizeof(std::uint64_t);

	// limits of what a file may ask to be created, far beyond what real types have
	constexpr size_t maxArrayLevels = 8;
	constexpr std::uint64_t maxValues = 1 << 20;
	constexpr unsigned int maxStructDepth = 30;
	constexpr std::uintmax_t maxFileSize = 64 * 1024 * 1024;

	struct SavedSchema
	{
		std::vector<SchemaStruct> structs;
		std::vector<SchemaEnum> enums;
		std::vector<std::uint32_t> types;
	};

	std::uint64_t Hash(std::span<const std::byte> data)
	{
		std::uint64_t hash = 14695981039346656037ull; // FNV-1a

		for (const std::byte value : data)
			hash = (hash ^ static_cast<std::uint64_t>(value)) * 1099511628211ull;

		return hash;
	}

	void CheckData(bool isDamaged)
	{
		THROW_INTERNAL_ERROR_IF("The types are damaged", isDamaged);
	}
}

static void Describe(EnumBuilder<ValueKind>& type)
{
	type.SetName("ValueKind");
	type.Value("bool", ValueKind::Bool);
	type.Value("int8", ValueKind::Int8);
	type.Value("uint8", ValueKind::UInt8);
	type.Value("int16", ValueKind::Int16);
	type.Value("uint16", ValueKind::UInt16);
	type.Value("int32", ValueKind::Int32);
	type.Value("uint32", ValueKind::UInt32);
	type.Value("int64", ValueKind::Int64);
	type.Value("uint64", ValueKind::UInt64);
	type.Value("float", ValueKind::Float);
	type.Value("double", ValueKind::Double);
	type.Value("float2", ValueKind::Float2);
	type.Value("float3", ValueKind::Float3);
	type.Value("float4", ValueKind::Float4);
	type.Value("float4x4", ValueKind::Float4x4);
	type.Value("string", ValueKind::String);
	type.Value("enum", ValueKind::Enum);
	type.Value("entity", ValueKind::Entity);
	type.Value("struct", ValueKind::Struct);
	type.Value("array", ValueKind::Array);
}

static void Describe(TypeBuilder<SchemaArray>& type)
{
	type.SetName("SchemaArray");
	type.Field("minCount", &SchemaArray::minCount);
	type.Field("maxCount", &SchemaArray::maxCount);
}

static void Describe(TypeBuilder<SchemaValue>& type)
{
	type.SetName("SchemaValue");
	type.Field("kind", &SchemaValue::kind);
	type.Field("index", &SchemaValue::index);
	type.Field("arrays", &SchemaValue::arrays);
}

static void Describe(TypeBuilder<SchemaField>& type)
{
	type.SetName("SchemaField");
	type.Field("name", &SchemaField::name);
	type.Field("oldNames", &SchemaField::oldNames);
	type.Field("value", &SchemaField::value);
	type.Field("minimum", &SchemaField::minimum);
	type.Field("maximum", &SchemaField::maximum);
}

// the defaults follow as objects of their own
static void Describe(TypeBuilder<SchemaStruct>& type)
{
	type.SetName("SchemaStruct");
	type.Field("name", &SchemaStruct::name);
	type.Field("fields", &SchemaStruct::fields);
}

static void Describe(TypeBuilder<SchemaOldName>& type)
{
	type.SetName("SchemaOldName");
	type.Field("name", &SchemaOldName::name);
	type.Field("value", &SchemaOldName::value);
}

static void Describe(TypeBuilder<SchemaEnum>& type)
{
	type.SetName("SchemaEnum");
	type.Field("name", &SchemaEnum::name);
	type.Field("values", &SchemaEnum::values);
	type.Field("oldNames", &SchemaEnum::oldNames);
	type.Field("zero", &SchemaEnum::zero);
}

static void Describe(TypeBuilder<SavedSchema>& type)
{
	type.SetName("TypeSchema");
	type.Field("structs", &SavedSchema::structs);
	type.Field("enums", &SavedSchema::enums);
	type.Field("types", &SavedSchema::types);
}

const SchemaField* SchemaStruct::FindField(std::string_view fieldName) const
{
	for (const SchemaField& field : fields)
		if (field.name == fieldName || std::ranges::contains(field.oldNames, fieldName))
			return &field;

	return nullptr;
}

const std::string* SchemaEnum::Find(std::string_view valueName) const
{
	if (const auto found = std::ranges::find(values, valueName); found != values.end())
		return &*found;

	const auto old = std::ranges::find(oldNames, valueName, &SchemaOldName::name);

	return old == oldNames.end() ? nullptr : &values[old->value];
}

void TypeSchema::AddType(const TypeDescription& type)
{
	const std::uint32_t index = AddStruct(type);

	if (std::ranges::contains(types, index))
		return;

	THROW_INTERNAL_ERROR_IF(("Two types have the same name: " + type.GetName()).c_str(), FindType(type.GetName()) != nullptr);

	types.push_back(index);
}

const SchemaStruct* TypeSchema::FindType(std::string_view name) const
{
	for (const std::uint32_t index : types)
		if (structs[index].name == name)
			return &structs[index];

	return nullptr;
}

std::uint32_t TypeSchema::AddStruct(const TypeDescription& type)
{
	if (const auto found = m_added.find(&type); found != m_added.end())
		return found->second;

	SchemaStruct result;
	result.name = type.GetName();

	for (const FieldDescription& field : type.GetFields())
	{
		SchemaField& saved = result.fields.emplace_back();
		saved.name = field.name;
		saved.oldNames = field.oldNames;
		saved.minimum = field.minimum;
		saved.maximum = field.maximum;

		ValueDescription value = field.value;

		while (value.kind == ValueKind::Array)
		{
			saved.value.arrays.push_back({ value.array->minCount, value.array->maxCount });
			value = value.array->element;
		}

		saved.value.kind = value.kind;

		if (value.kind == ValueKind::Struct)
			saved.value.index = AddStruct(*value.type);
		else if (value.kind == ValueKind::Enum)
			saved.value.index = AddEnum(*value.enumeration);
	}

	// through the writer, so that the values are those which saving a new object would give
	const std::shared_ptr<void> object = type.CreateObject();

	ObjectWriter writer([](Entity) { return ObjectWriter::nullEntityId; });
	writer.Write(type, object.get());
	const std::vector<std::byte> data = writer.Finish();

	ObjectReader reader(data);
	THROW_INTERNAL_ERROR_IF("The defaults of a type can't be read back", !reader.Read(result.defaults));

	const std::uint32_t index = static_cast<std::uint32_t>(structs.size());
	structs.push_back(std::move(result));
	m_added.emplace(&type, index);

	return index;
}

std::uint32_t TypeSchema::AddEnum(const EnumDescription& enumeration)
{
	if (const auto found = m_added.find(&enumeration); found != m_added.end())
		return found->second;

	SchemaEnum result;
	result.name = enumeration.GetName();

	for (const EnumDescription::Value& value : enumeration.GetValues())
	{
		if (value.value == 0)
			result.zero = static_cast<std::uint32_t>(result.values.size());

		result.values.push_back(value.name);
	}

	for (const EnumDescription::Value& old : enumeration.GetOldNames())
		if (const EnumDescription::Value* current = enumeration.Find(old.value))
			result.oldNames.push_back({ old.name, static_cast<std::uint32_t>(current - enumeration.GetValues().data()) });

	const std::uint32_t index = static_cast<std::uint32_t>(enums.size());
	enums.push_back(std::move(result));
	m_added.emplace(&enumeration, index);

	return index;
}

DynamicValue TypeSchema::MakeDefault(const SchemaValue& value, size_t level) const
{
	DynamicValue result;

	if (level < value.arrays.size())
	{
		result.kind = ValueKind::Array;
		result.elementKind = level + 1 < value.arrays.size() ? ValueKind::Array : value.kind;

		if (value.arrays[level].minCount != 0)
			result.elements.resize(static_cast<size_t>(value.arrays[level].minCount), MakeDefault(value, level + 1));

		return result;
	}

	result.kind = value.kind;
	result.floats.resize(DynamicDetail::GetFloatCount(value.kind), 0.0f);

	if (value.kind == ValueKind::Struct)
		result.object = structs[value.index].defaults;
	else if (value.kind == ValueKind::Enum)
		result.text = enums[value.index].values[enums[value.index].zero];

	return result;
}

std::vector<std::string> TypeSchema::Apply(const SchemaStruct& type, const DynamicObject& source, DynamicObject& target) const
{
	// entities go through as their handles
	ObjectWriter writer([](Entity entity) { return static_cast<std::uint64_t>(entity.GetHandle()); });
	writer.Write(source);
	const std::vector<std::byte> data = writer.Finish();

	ObjectReader reader(data, [](std::uint64_t id) { return Entity(static_cast<std::uint32_t>(id)); });
	THROW_INTERNAL_ERROR_IF("An object can't be read back", !reader.Read(*this, type, target));

	return reader.GetIssues();
}

void TypeSchema::Check() const
{
	for (const SchemaEnum& enumeration : enums)
	{
		CheckData(enumeration.name.empty() || enumeration.values.empty() || enumeration.zero >= enumeration.values.size());

		std::unordered_set<std::string_view> names;

		for (const std::string& value : enumeration.values)
			CheckData(value.empty() || !names.insert(value).second);

		for (const SchemaOldName& old : enumeration.oldNames)
			CheckData(old.value >= enumeration.values.size() || !names.insert(old.name).second);
	}

	// of the defaults of each struct: how many values they are made of, and how deep
	std::vector<std::uint64_t> sizes(structs.size(), 0);
	std::vector<unsigned int> depths(structs.size(), 0);

	// true if a value fits the part of the schema
	const auto matches = [this](const auto& self, const DynamicValue& value, const SchemaValue& schema, size_t level) -> bool
		{
			if (level < schema.arrays.size())
			{
				const ValueKind elementKind = level + 1 < schema.arrays.size() ? ValueKind::Array : schema.kind;

				return value.kind == ValueKind::Array && value.elementKind == elementKind
					&& value.elements.size() >= schema.arrays[level].minCount && value.elements.size() <= schema.arrays[level].maxCount
					&& std::ranges::all_of(value.elements, [&](const DynamicValue& element) { return self(self, element, schema, level + 1); });
			}

			if (value.kind != schema.kind)
				return false;

			if (value.kind == ValueKind::Enum)
				return std::ranges::contains(enums[schema.index].values, value.text);

			if (value.kind != ValueKind::Struct)
				return true;

			const SchemaStruct& type = structs[schema.index];

			if (value.object.fields.size() != type.fields.size())
				return false;

			for (size_t i = 0; i < type.fields.size(); i++)
				if (value.object.fields[i].name != type.fields[i].name || !self(self, value.object.fields[i].value, type.fields[i].value, 0))
					return false;

			return true;
		};

	for (size_t i = 0; i < structs.size(); i++)
	{
		const SchemaStruct& type = structs[i];

		CheckData(type.name.empty() || type.fields.size() > std::numeric_limits<std::uint16_t>::max() || type.defaults.fields.size() != type.fields.size());

		std::unordered_set<std::string_view> names;
		std::uint64_t size = 1;

		for (size_t j = 0; j < type.fields.size(); j++)
		{
			const SchemaField& field = type.fields[j];
			const SchemaValue& value = field.value;

			CheckData(field.name.empty() || !names.insert(field.name).second);

			for (const std::string& old : field.oldNames)
				CheckData(!names.insert(old).second);

			CheckData(value.kind > ValueKind::Struct || value.arrays.size() > maxArrayLevels);
			CheckData(value.kind == ValueKind::Struct && value.index >= i);
			CheckData(value.kind == ValueKind::Enum && value.index >= enums.size());

			const bool hasLimits = field.minimum || field.maximum;

			CheckData(hasLimits && (value.kind == ValueKind::Bool || value.kind > ValueKind::Float4));
			CheckData((field.minimum && std::isnan(*field.minimum)) || (field.maximum && std::isnan(*field.maximum)));

			std::uint64_t elementSize = value.kind == ValueKind::Struct ? sizes[value.index] : 1;

			if (value.kind == ValueKind::Struct)
				depths[i] = (std::max)(depths[i], depths[value.index] + 1 + static_cast<unsigned int>(value.arrays.size()));

			// from the inside, since an outer array without elements still makes elements of the inner ones later
			for (size_t level = value.arrays.size(); level-- > 0;)
			{
				const SchemaArray& array = value.arrays[level];

				CheckData(array.minCount > array.maxCount || array.maxCount > std::numeric_limits<std::uint32_t>::max() || array.minCount > maxValues);

				elementSize = elementSize * (std::max<std::uint64_t>)(array.minCount, 1) + 1;

				CheckData(elementSize > maxValues);
			}

			size += elementSize;

			CheckData(size > maxValues || depths[i] > maxStructDepth);
			CheckData(type.defaults.fields[j].name != field.name || !matches(matches, type.defaults.fields[j].value, value, 0));
		}

		sizes[i] = size;
	}

	std::unordered_set<std::string_view> typeNames;

	for (const std::uint32_t index : types)
		CheckData(index >= structs.size() || !typeNames.insert(structs[index].name).second);
}

std::vector<std::byte> TypeSchema::Save() const
{
	ObjectWriter writer([](Entity) { return ObjectWriter::nullEntityId; });
	writer.Write(SavedSchema{ structs, enums, types });

	for (const SchemaStruct& type : structs)
		writer.Write(type.defaults);

	const std::vector<std::byte> content = writer.Finish();

	PacketWriter result;
	result.Write(magic);
	result.Write(version);
	result.Write(Hash(content));
	result.WriteBytes(content);

	return result.TakeData();
}

TypeSchema TypeSchema::Load(std::span<const std::byte> data)
{
	PacketReader header(data);

	THROW_INTERNAL_ERROR_IF("This is no file of types", header.Read<std::uint32_t>() != magic || !header.IsValid());
	THROW_INTERNAL_ERROR_IF("The types were saved by another version", header.Read<std::uint32_t>() != version);

	const std::uint64_t hash = header.Read<std::uint64_t>();

	CheckData(!header.IsValid());

	const std::span<const std::byte> content = data.subspan(headerSize);

	CheckData(Hash(content) != hash);

	ObjectReader reader(content);
	SavedSchema saved;

	CheckData(!reader.Read(saved) || !reader.GetIssues().empty());

	for (SchemaStruct& type : saved.structs)
		CheckData(!reader.Read(type.defaults) || !reader.GetIssues().empty());

	CheckData(!reader.GetValues().IsAtEnd());

	TypeSchema schema;
	schema.structs = std::move(saved.structs);
	schema.enums = std::move(saved.enums);
	schema.types = std::move(saved.types);
	schema.Check();

	return schema;
}

void TypeSchema::SaveToFile(const std::filesystem::path& path) const
{
	const std::vector<std::byte> data = Save();

	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
	file.close();

	THROW_INTERNAL_ERROR_IF(("The types can't be written: " + path.string()).c_str(), !file);
}

TypeSchema TypeSchema::LoadFromFile(const std::filesystem::path& path)
{
	std::error_code error;
	const std::uintmax_t size = std::filesystem::file_size(path, error);

	THROW_INTERNAL_ERROR_IF(("The types can't be read: " + path.string()).c_str(), error || size > maxFileSize);

	std::vector<std::byte> data(static_cast<size_t>(size));

	std::ifstream file(path, std::ios::binary);
	file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));

	THROW_INTERNAL_ERROR_IF(("The types can't be read: " + path.string()).c_str(), !file);

	return Load(data);
}
