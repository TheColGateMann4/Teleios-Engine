#include "ObjectWriter.h"

#include <cstring>

namespace
{
	template<class T>
	void WriteAs(PacketWriter& writer, const void* value)
	{
		// copied, since the field may be another type of the same size, such as long
		T copy;
		std::memcpy(&copy, value, sizeof(T));
		writer.Write(copy);
	}

	void WriteFloats(PacketWriter& writer, const void* value, size_t count)
	{
		writer.WriteBytes(std::span(static_cast<const std::byte*>(value), count * sizeof(float)));
	}
}

ObjectWriter::ObjectWriter(EntityToId entityToId)
	:
	m_entityToId(std::move(entityToId))
{

}

void ObjectWriter::Write(const TypeDescription& type, const void* object)
{
	// with the size, so that readers which don't know the type can skip it
	PacketWriter fields;
	WriteFields(fields, type, object);

	m_values.Write(static_cast<std::uint32_t>(fields.GetData().size()));
	m_values.WriteBytes(fields.GetData());
}

PacketWriter& ObjectWriter::GetValues()
{
	return m_values;
}

std::vector<std::byte> ObjectWriter::Finish()
{
	PacketWriter result;
	result.Write(static_cast<std::uint32_t>(m_names.size()));

	for (const std::string& name : m_names)
		result.WriteString(name);

	result.WriteBytes(m_values.GetData());

	m_values = {};
	m_names.clear();
	m_nameIndices.clear();

	return result.TakeData();
}

void ObjectWriter::WriteFields(PacketWriter& writer, const TypeDescription& type, const void* object)
{
	writer.Write(static_cast<std::uint16_t>(type.GetFields().size()));

	for (const FieldDescription& field : type.GetFields())
	{
		PacketWriter value;
		WriteValue(value, field.value, static_cast<const std::byte*>(object) + field.offset);

		THROW_INTERNAL_ERROR_IF(("Field is too large to be saved: " + field.name).c_str(), value.GetData().size() > std::numeric_limits<std::uint32_t>::max());

		WriteName(writer, field.name);
		writer.Write(field.value.kind);
		writer.Write(static_cast<std::uint32_t>(value.GetData().size()));
		writer.WriteBytes(value.GetData());
	}
}

void ObjectWriter::WriteValue(PacketWriter& writer, const ValueDescription& description, const void* value)
{
	switch (description.kind)
	{
		case ValueKind::Bool: WriteAs<bool>(writer, value); break;
		case ValueKind::Int8: WriteAs<std::int8_t>(writer, value); break;
		case ValueKind::UInt8: WriteAs<std::uint8_t>(writer, value); break;
		case ValueKind::Int16: WriteAs<std::int16_t>(writer, value); break;
		case ValueKind::UInt16: WriteAs<std::uint16_t>(writer, value); break;
		case ValueKind::Int32: WriteAs<std::int32_t>(writer, value); break;
		case ValueKind::UInt32: WriteAs<std::uint32_t>(writer, value); break;
		case ValueKind::Int64: WriteAs<std::int64_t>(writer, value); break;
		case ValueKind::UInt64: WriteAs<std::uint64_t>(writer, value); break;
		case ValueKind::Float: WriteFloats(writer, value, 1); break;
		case ValueKind::Double: WriteAs<double>(writer, value); break;
		case ValueKind::Float2: WriteFloats(writer, value, 2); break;
		case ValueKind::Float3: WriteFloats(writer, value, 3); break;
		case ValueKind::Float4: WriteFloats(writer, value, 4); break;
		case ValueKind::Float4x4: WriteFloats(writer, value, 16); break;
		case ValueKind::String: writer.WriteString(*static_cast<const std::string*>(value)); break;

		case ValueKind::Enum:
		{
			const EnumDescription::Value* enumValue = description.enumeration->Find(description.enumeration->Read(value));

			THROW_INTERNAL_ERROR_IF(("Value of an enum is not described: " + description.enumeration->GetName()).c_str(), enumValue == nullptr);

			WriteName(writer, enumValue->name);
			break;
		}

		case ValueKind::Entity:
		{
			const Entity entity = *static_cast<const Entity*>(value);

			THROW_OBJECT_STATE_ERROR_IF("Entities can't be saved without a function which gives their ids", !entity.IsNull() && !m_entityToId);

			writer.Write(entity.IsNull() ? nullEntityId : m_entityToId(entity));
			break;
		}

		case ValueKind::Struct:
			WriteFields(writer, *description.type, value);
			break;

		case ValueKind::Array:
		{
			const ArrayDescription& array = *description.array;
			const size_t count = array.getCount(value);

			THROW_INTERNAL_ERROR_IF("Array is too large to be saved", count > std::numeric_limits<std::uint32_t>::max());

			writer.Write(array.element.kind);
			writer.Write(static_cast<std::uint32_t>(count));

			for (size_t i = 0; i < count; i++)
				WriteValue(writer, array.element, array.getConstElement(value, i));

			break;
		}

		default:
			THROW_INTERNAL_ERROR("Unknown kind of value");
	}
}

void ObjectWriter::Write(const DynamicObject& object)
{
	PacketWriter fields;
	WriteFields(fields, object);

	m_values.Write(static_cast<std::uint32_t>(fields.GetData().size()));
	m_values.WriteBytes(fields.GetData());
}

void ObjectWriter::WriteFields(PacketWriter& writer, const DynamicObject& object)
{
	THROW_INTERNAL_ERROR_IF("An object has too many fields to be saved", object.fields.size() > std::numeric_limits<std::uint16_t>::max());

	writer.Write(static_cast<std::uint16_t>(object.fields.size()));

	for (const DynamicField& field : object.fields)
	{
		// the value first, since that is the order in which described types put their names into the table
		PacketWriter value;
		WriteValue(value, field.value);

		THROW_INTERNAL_ERROR_IF(("Field is too large to be saved: " + field.name).c_str(), value.GetData().size() > std::numeric_limits<std::uint32_t>::max());

		WriteName(writer, field.name);
		writer.Write(field.value.kind);
		writer.Write(static_cast<std::uint32_t>(value.GetData().size()));
		writer.WriteBytes(value.GetData());
	}
}

void ObjectWriter::WriteValue(PacketWriter& writer, const DynamicValue& value)
{
	switch (value.kind)
	{
		case ValueKind::Bool: writer.Write(value.integer != 0); break;
		case ValueKind::Int8: writer.Write(static_cast<std::int8_t>(value.integer)); break;
		case ValueKind::UInt8: writer.Write(static_cast<std::uint8_t>(value.integer)); break;
		case ValueKind::Int16: writer.Write(static_cast<std::int16_t>(value.integer)); break;
		case ValueKind::UInt16: writer.Write(static_cast<std::uint16_t>(value.integer)); break;
		case ValueKind::Int32: writer.Write(static_cast<std::int32_t>(value.integer)); break;
		case ValueKind::UInt32: writer.Write(static_cast<std::uint32_t>(value.integer)); break;
		case ValueKind::Int64: writer.Write(static_cast<std::int64_t>(value.integer)); break;
		case ValueKind::UInt64: writer.Write(value.integer); break;
		case ValueKind::Double: writer.Write(value.number); break;

		case ValueKind::Float:
		case ValueKind::Float2:
		case ValueKind::Float3:
		case ValueKind::Float4:
		case ValueKind::Float4x4:
			THROW_INTERNAL_ERROR_IF("A value has the wrong count of numbers", value.floats.size() != DynamicDetail::GetFloatCount(value.kind));

			WriteFloats(writer, value.floats.data(), value.floats.size());
			break;

		case ValueKind::String: writer.WriteString(value.text); break;
		case ValueKind::Enum: WriteName(writer, value.text); break;

		case ValueKind::Entity:
			THROW_OBJECT_STATE_ERROR_IF("Entities can't be saved without a function which gives their ids", !value.entity.IsNull() && !m_entityToId);

			writer.Write(value.entity.IsNull() ? nullEntityId : m_entityToId(value.entity));
			break;

		case ValueKind::Struct:
			WriteFields(writer, value.object);
			break;

		case ValueKind::Array:
			THROW_INTERNAL_ERROR_IF("Array is too large to be saved", value.elements.size() > std::numeric_limits<std::uint32_t>::max());

			writer.Write(value.elementKind);
			writer.Write(static_cast<std::uint32_t>(value.elements.size()));

			for (const DynamicValue& element : value.elements)
			{
				THROW_INTERNAL_ERROR_IF("An element of an array has another kind than the array", element.kind != value.elementKind);

				WriteValue(writer, element);
			}

			break;

		default:
			THROW_INTERNAL_ERROR("Unknown kind of value");
	}
}

void ObjectWriter::WriteName(PacketWriter& writer, const std::string& name)
{
	const auto [found, isNew] = m_nameIndices.try_emplace(name, static_cast<std::uint16_t>(m_names.size()));

	if (isNew)
	{
		THROW_INTERNAL_ERROR_IF("Too many different names of fields and enum values", m_names.size() > std::numeric_limits<std::uint16_t>::max());

		m_names.push_back(name);
	}

	writer.Write(found->second);
}
