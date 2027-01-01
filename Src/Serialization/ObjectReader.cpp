#include "ObjectReader.h"

#include <cstring>
#include <format>
#include <variant>

// the switches over ValueKind handle the other kinds by their default case
#pragma warning(push)
#pragma warning(disable:4061)

namespace
{
	// types can't contain themselves, so only damaged data is deeper
	constexpr unsigned int maxDepth = 32;

	constexpr size_t maxIssues = 100;

	bool IsInteger(ValueKind kind)
	{
		return kind >= ValueKind::Int8 && kind <= ValueKind::UInt64;
	}

	bool IsNumber(ValueKind kind)
	{
		return kind <= ValueKind::Double;
	}

	bool IsSigned(ValueKind kind)
	{
		return kind == ValueKind::Int8 || kind == ValueKind::Int16 || kind == ValueKind::Int32 || kind == ValueKind::Int64;
	}

	// smallest size of a stored value, to check counts before memory is allocated
	size_t GetMinSize(ValueKind kind)
	{
		switch (kind)
		{
			case ValueKind::Bool:
			case ValueKind::Int8:
			case ValueKind::UInt8: return 1;
			case ValueKind::Int16:
			case ValueKind::UInt16:
			case ValueKind::Enum:
			case ValueKind::Struct: return 2;
			case ValueKind::Int32:
			case ValueKind::UInt32:
			case ValueKind::Float:
			case ValueKind::String: return 4;
			case ValueKind::Int64:
			case ValueKind::UInt64:
			case ValueKind::Double:
			case ValueKind::Float2:
			case ValueKind::Entity: return 8;
			case ValueKind::Float3: return 12;
			case ValueKind::Float4: return 16;
			case ValueKind::Float4x4: return 64;
			case ValueKind::Array: return 5;
			default: return 1;
		}
	}

	bool CanHold(ValueKind kind, ValueKind storedKind)
	{
		return kind == storedKind || (IsNumber(kind) && IsNumber(storedKind));
	}

	// past a value which isn't an array
	void SkipValue(PacketReader& reader, ValueKind kind)
	{
		if (kind == ValueKind::String)
			reader.ReadBytes(reader.Read<std::uint32_t>());
		else if (kind == ValueKind::Struct)
		{
			const std::uint16_t fieldCount = reader.Read<std::uint16_t>();

			for (std::uint16_t i = 0; i < fieldCount && reader.IsValid(); i++)
			{
				reader.Read<std::uint16_t>(); // name
				reader.Read<ValueKind>();
				reader.ReadBytes(reader.Read<std::uint32_t>());
			}
		}
		else
			reader.ReadBytes(GetMinSize(kind)); // the others have one size
	}

	using Number = std::variant<std::int64_t, std::uint64_t, double>;

	Number ReadStoredNumber(PacketReader& reader, ValueKind kind)
	{
		switch (kind)
		{
			case ValueKind::Bool: return static_cast<std::uint64_t>(reader.Read<bool>());
			case ValueKind::Int8: return static_cast<std::int64_t>(reader.Read<std::int8_t>());
			case ValueKind::UInt8: return static_cast<std::uint64_t>(reader.Read<std::uint8_t>());
			case ValueKind::Int16: return static_cast<std::int64_t>(reader.Read<std::int16_t>());
			case ValueKind::UInt16: return static_cast<std::uint64_t>(reader.Read<std::uint16_t>());
			case ValueKind::Int32: return static_cast<std::int64_t>(reader.Read<std::int32_t>());
			case ValueKind::UInt32: return static_cast<std::uint64_t>(reader.Read<std::uint32_t>());
			case ValueKind::Int64: return reader.Read<std::int64_t>();
			case ValueKind::UInt64: return reader.Read<std::uint64_t>();
			case ValueKind::Float: return static_cast<double>(reader.Read<float>());
			default: return reader.Read<double>();
		}
	}

	double ToDouble(const Number& number)
	{
		return std::visit([](auto value) { return static_cast<double>(value); }, number);
	}

	// false if the integer type can't hold the number
	template<class T>
	bool StoreInteger(const Number& number, void* target)
	{
		const bool fits = std::visit([](auto value)
			{
				if constexpr (std::is_floating_point_v<decltype(value)>)
					return false;
				else
					return std::in_range<T>(value);
			}, number);

		if (!fits)
			return false;

		// copied, since the field may be another type of the same size, such as long
		const T converted = std::visit([](auto value) { return static_cast<T>(value); }, number);
		std::memcpy(target, &converted, sizeof(T));
		return true;
	}

	bool StoreNumber(const Number& number, ValueKind kind, void* target)
	{
		switch (kind)
		{
			case ValueKind::Bool: *static_cast<bool*>(target) = ToDouble(number) != 0.0; return true;
			case ValueKind::Int8: return StoreInteger<std::int8_t>(number, target);
			case ValueKind::UInt8: return StoreInteger<std::uint8_t>(number, target);
			case ValueKind::Int16: return StoreInteger<std::int16_t>(number, target);
			case ValueKind::UInt16: return StoreInteger<std::uint16_t>(number, target);
			case ValueKind::Int32: return StoreInteger<std::int32_t>(number, target);
			case ValueKind::UInt32: return StoreInteger<std::uint32_t>(number, target);
			case ValueKind::Int64: return StoreInteger<std::int64_t>(number, target);
			case ValueKind::UInt64: return StoreInteger<std::uint64_t>(number, target);
			case ValueKind::Float: *static_cast<float*>(target) = static_cast<float>(ToDouble(number)); return true;
			case ValueKind::Double: *static_cast<double*>(target) = ToDouble(number); return true;
			default: return false;
		}
	}

	// limits are rounded like the value, so that a float which was set to its limit is within it
	template<class T>
	T Clamp(const FieldDescription& field, T value)
	{
		if (field.minimum && value < static_cast<T>(*field.minimum))
			return static_cast<T>(*field.minimum);

		if (field.maximum && value > static_cast<T>(*field.maximum))
			return static_cast<T>(*field.maximum);

		return value;
	}
}

ObjectReader::ObjectReader(std::span<const std::byte> data, IdToEntity idToEntity)
	:
	m_values(data),
	m_idToEntity(std::move(idToEntity))
{
	const std::uint32_t nameCount = m_values.ReadCount(sizeof(std::uint32_t));

	for (std::uint32_t i = 0; i < nameCount && m_values.IsValid(); i++)
		m_names.push_back(m_values.ReadString());
}

bool ObjectReader::Read(const TypeDescription& type, void* object)
{
	const std::uint32_t size = m_values.Read<std::uint32_t>();
	PacketReader fields(m_values.ReadBytes(size));

	if (!m_values.IsValid())
		return false;

	ReadFields(fields, type, object, { .name = type.GetName() }, 0);

	if (!fields.IsValid() || !fields.IsAtEnd())
		m_values.Invalidate();

	return m_values.IsValid();
}

void ObjectReader::Skip()
{
	const std::uint32_t size = m_values.Read<std::uint32_t>();
	m_values.ReadBytes(size);
}

void ObjectReader::Skip(std::vector<std::uint64_t>& entityIds)
{
	const std::uint32_t size = m_values.Read<std::uint32_t>();
	PacketReader fields(m_values.ReadBytes(size));

	if (!m_values.IsValid())
		return;

	// an object is stored like the value of a struct
	CollectEntities(fields, ValueKind::Struct, entityIds, 0);

	if (!fields.IsValid())
		m_values.Invalidate();
}

void ObjectReader::CollectEntities(PacketReader& reader, ValueKind kind, std::vector<std::uint64_t>& entityIds, unsigned int depth)
{
	if (depth > maxDepth)
	{
		reader.Invalidate();
		return;
	}

	if (kind == ValueKind::Entity)
	{
		const std::uint64_t id = reader.Read<std::uint64_t>();

		if (reader.IsValid() && id != ObjectWriter::nullEntityId)
			entityIds.push_back(id);
	}
	else if (kind == ValueKind::Struct)
	{
		const std::uint16_t fieldCount = reader.Read<std::uint16_t>();

		for (std::uint16_t i = 0; i < fieldCount && reader.IsValid(); i++)
		{
			reader.Read<std::uint16_t>(); // name
			const ValueKind fieldKind = reader.Read<ValueKind>();
			PacketReader value(reader.ReadBytes(reader.Read<std::uint32_t>()));

			if (reader.IsValid())
				CollectEntities(value, fieldKind, entityIds, depth + 1);

			if (!value.IsValid())
				reader.Invalidate();
		}
	}
	else if (kind == ValueKind::Array)
	{
		const ValueKind elementKind = reader.Read<ValueKind>();
		const std::uint32_t count = reader.ReadCount(GetMinSize(elementKind));

		// only these can hold entities
		if (elementKind == ValueKind::Entity || elementKind == ValueKind::Struct || elementKind == ValueKind::Array)
			for (std::uint32_t i = 0; i < count && reader.IsValid(); i++)
				CollectEntities(reader, elementKind, entityIds, depth + 1);
	}
}

void ObjectReader::SetIdToEntity(IdToEntity idToEntity)
{
	m_idToEntity = std::move(idToEntity);
}

PacketReader& ObjectReader::GetValues()
{
	return m_values;
}

bool ObjectReader::IsValid() const
{
	return m_values.IsValid();
}

const std::vector<std::string>& ObjectReader::GetIssues() const
{
	return m_issues;
}

void ObjectReader::ReadFields(PacketReader& reader, const TypeDescription& type, void* object, const Path& path, unsigned int depth)
{
	if (depth > maxDepth)
	{
		reader.Invalidate();
		return;
	}

	const std::uint16_t fieldCount = reader.Read<std::uint16_t>();

	for (std::uint16_t i = 0; i < fieldCount && reader.IsValid(); i++)
	{
		const std::string* name = ReadName(reader);
		const ValueKind storedKind = reader.Read<ValueKind>();
		const std::uint32_t size = reader.Read<std::uint32_t>();
		PacketReader valueReader(reader.ReadBytes(size));

		if (!reader.IsValid())
			return;

		const std::optional<size_t> index = type.FindField(*name);

		// removed from the type since
		if (!index)
			continue;

		const FieldDescription& field = type.GetFields()[*index];

		if (ReadValue(valueReader, storedKind, field.value, field, static_cast<std::byte*>(object) + field.offset, { &path, field.name }, depth) && !valueReader.IsAtEnd())
			valueReader.Invalidate();

		if (!valueReader.IsValid())
			reader.Invalidate();
	}
}

bool ObjectReader::ReadValue(PacketReader& reader, ValueKind storedKind, const ValueDescription& description, const FieldDescription& field,
	void* value, const Path& path, unsigned int depth)
{
	if (IsNumber(storedKind) && IsNumber(description.kind))
		return ReadNumber(reader, storedKind, description.kind, field, value, path);

	if (storedKind != description.kind)
	{
		AddIssue(path, "was saved as another type");
		return false;
	}

	switch (description.kind)
	{
		case ValueKind::Float2: return ReadFloats(reader, field, value, 2, path);
		case ValueKind::Float3: return ReadFloats(reader, field, value, 3, path);
		case ValueKind::Float4: return ReadFloats(reader, field, value, 4, path);
		case ValueKind::Float4x4: return ReadFloats(reader, field, value, 16, path);

		case ValueKind::String:
		{
			std::string text = reader.ReadString();

			if (reader.IsValid())
				*static_cast<std::string*>(value) = std::move(text);

			return reader.IsValid();
		}

		case ValueKind::Enum:
		{
			const std::string* name = ReadName(reader);

			if (name == nullptr)
				return false;

			const EnumDescription::Value* enumValue = description.enumeration->Find(*name);

			if (enumValue == nullptr)
			{
				AddIssue(path, std::format("has the unknown value {}", *name));
				return true;
			}

			description.enumeration->Write(value, enumValue->value);
			return true;
		}

		case ValueKind::Entity:
		{
			const std::uint64_t id = reader.Read<std::uint64_t>();

			if (!reader.IsValid())
				return false;

			const Entity entity = id == ObjectWriter::nullEntityId || !m_idToEntity ? Entity() : m_idToEntity(id);

			if (id != ObjectWriter::nullEntityId && entity.IsNull())
				AddIssue(path, "refers to an entity which is missing");

			*static_cast<Entity*>(value) = entity;
			return true;
		}

		case ValueKind::Struct:
			ReadFields(reader, *description.type, value, path, depth + 1);
			return reader.IsValid();

		case ValueKind::Array:
			return ReadArray(reader, *description.array, field, value, path, depth);

		default:
			// a kind which this version doesn't know, but then the kinds differ
			reader.Invalidate();
			return false;
	}
}

bool ObjectReader::ReadNumber(PacketReader& reader, ValueKind storedKind, ValueKind kind, const FieldDescription& field, void* value, const Path& path)
{
	Number number = ReadStoredNumber(reader, storedKind);

	if (!reader.IsValid())
		return false;

	if (std::isnan(ToDouble(number)))
	{
		AddIssue(path, "is not a number");
		return true;
	}

	if (kind != ValueKind::Bool)
	{
		const double stored = ToDouble(number);
		const double clamped = kind == ValueKind::Float ? Clamp(field, static_cast<float>(stored)) : Clamp(field, stored);
		const bool isWithinLimits = kind == ValueKind::Float ? clamped == static_cast<float>(stored) : clamped == stored;

		if (!isWithinLimits)
		{
			AddIssue(path, std::format("was {}, which is outside of its limits", stored));
			number = clamped;
		}
	}

	// fractions are cut off
	if (IsInteger(kind) && std::holds_alternative<double>(number))
	{
		const double truncated = std::trunc(std::get<double>(number));

		// 2^63 and 2^64, the largest doubles below them fit
		if (truncated >= 0.0 && truncated < 18446744073709551616.0)
			number = static_cast<std::uint64_t>(truncated);
		else if (truncated < 0.0 && truncated >= -9223372036854775808.0)
			number = static_cast<std::int64_t>(truncated);
	}

	if (!StoreNumber(number, kind, value))
		AddIssue(path, std::format("was {}, which doesn't fit into its {} type", ToDouble(number), IsSigned(kind) ? "signed" : "unsigned"));

	return true;
}

bool ObjectReader::ReadFloats(PacketReader& reader, const FieldDescription& field, void* value, size_t count, const Path& path)
{
	std::array<float, 16> numbers = {};

	for (size_t i = 0; i < count; i++)
	{
		numbers[i] = reader.Read<float>();

		if (!reader.IsValid())
			return false;

		if (std::isnan(numbers[i]))
		{
			AddIssue(path, "is not a number");

			reader.ReadBytes((count - i - 1) * sizeof(float));
			return reader.IsValid();
		}
	}

	for (size_t i = 0; i < count; i++)
	{
		const float clamped = Clamp(field, numbers[i]);

		if (clamped != numbers[i])
			AddIssue(path, std::format("was {}, which is outside of its limits", numbers[i]));

		numbers[i] = clamped;
	}

	std::memcpy(value, numbers.data(), count * sizeof(float));
	return true;
}

bool ObjectReader::ReadArray(PacketReader& reader, const ArrayDescription& array, const FieldDescription& field, void* value, const Path& path, unsigned int depth)
{
	if (depth > maxDepth)
	{
		reader.Invalidate();
		return false;
	}

	const ValueKind storedKind = reader.Read<ValueKind>();
	const std::uint32_t count = reader.ReadCount(GetMinSize(storedKind));

	if (!reader.IsValid())
		return false;

	if (!CanHold(array.element.kind, storedKind))
	{
		AddIssue(path, "has elements which were saved as another type");
		return false;
	}

	if (count < array.minCount || count > array.maxCount)
	{
		AddIssue(path, std::format("was saved with {} elements", count));
		return false;
	}

	if (storedKind == ValueKind::Array)
	{
		PacketReader elements = reader;

		for (std::uint32_t i = 0; i < count; i++)
			if (!CheckArray(elements, *array.element.array, depth + 1))
			{
				if (!elements.IsValid())
					reader.Invalidate();
				else
					AddIssue(path, "has inner arrays which don't fit");

				return false;
			}
	}

	// elements which are there already are not kept, fields missing in the file have their defaults
	array.setCount(value, array.minCount);
	array.setCount(value, count);

	for (std::uint32_t i = 0; i < count; i++)
		if (!ReadValue(reader, storedKind, array.element, field, array.getElement(value, i), { .parent = &path, .index = i }, depth + 1))
			return false;

	return true;
}

bool ObjectReader::CheckArray(PacketReader& reader, const ArrayDescription& array, unsigned int depth)
{
	if (depth > maxDepth)
	{
		reader.Invalidate();
		return false;
	}

	const ValueKind storedKind = reader.Read<ValueKind>();
	const std::uint32_t count = reader.ReadCount(GetMinSize(storedKind));

	if (!reader.IsValid() || !CanHold(array.element.kind, storedKind) || count < array.minCount || count > array.maxCount)
		return false;

	for (std::uint32_t i = 0; i < count && reader.IsValid(); i++)
		if (storedKind != ValueKind::Array)
			SkipValue(reader, storedKind);
		else if (!CheckArray(reader, *array.element.array, depth + 1))
			return false;

	return reader.IsValid();
}

const std::string* ObjectReader::ReadName(PacketReader& reader)
{
	const std::uint16_t index = reader.Read<std::uint16_t>();

	if (!reader.IsValid() || index >= m_names.size())
	{
		reader.Invalidate();
		return nullptr;
	}

	return &m_names[index];
}

void ObjectReader::AddIssue(const Path& path, const std::string& text)
{
	if (m_issues.size() < maxIssues)
		m_issues.push_back(GetText(path) + ' ' + text);
}

std::string ObjectReader::GetText(const Path& path)
{
	if (path.parent == nullptr)
		return std::string(path.name);

	const std::string parent = GetText(*path.parent);

	return path.name.empty() ? std::format("{}[{}]", parent, path.index) : std::format("{}.{}", parent, path.name);
}

#pragma warning(pop)
