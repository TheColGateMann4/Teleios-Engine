#include "TypeDescription.h"

#include <algorithm>
#include <cstring>

const std::string& EnumDescription::GetName() const
{
	return m_name;
}

const std::vector<EnumDescription::Value>& EnumDescription::GetValues() const
{
	return m_values;
}

const std::vector<EnumDescription::Value>& EnumDescription::GetOldNames() const
{
	return m_oldNames;
}

const EnumDescription::Value* EnumDescription::Find(std::int64_t value) const
{
	const auto found = std::ranges::find(m_values, value, &Value::value);

	return found == m_values.end() ? nullptr : &*found;
}

const EnumDescription::Value* EnumDescription::Find(std::string_view name) const
{
	for (const std::vector<Value>* values : { &m_values, &m_oldNames })
	{
		const auto found = std::ranges::find(*values, name, &Value::name);

		if (found != values->end())
			return &*found;
	}

	return nullptr;
}

std::int64_t EnumDescription::Read(const void* object) const
{
	std::int64_t value = 0;
	std::memcpy(&value, object, m_size);

	// only the bytes of the enum are compared, since the copy above loses the sign of smaller types
	for (const Value& known : m_values)
		if (std::memcmp(&known.value, &value, m_size) == 0)
			return known.value;

	return value;
}

void EnumDescription::Write(void* object, std::int64_t value) const
{
	std::memcpy(object, &value, m_size);
}

void EnumDescription::Add(std::string name, std::int64_t value)
{
	THROW_INTERNAL_ERROR_IF(("Enum value is described twice: " + name).c_str(), Find(name) != nullptr || Find(value) != nullptr);

	m_values.push_back({ std::move(name), value });
}

void EnumDescription::AddOldName(std::string name, std::int64_t value)
{
	THROW_INTERNAL_ERROR_IF(("Old name of an enum value is used already: " + name).c_str(), Find(name) != nullptr);

	m_oldNames.push_back({ std::move(name), value });
}

const std::string& TypeDescription::GetName() const
{
	return m_name;
}

const std::vector<FieldDescription>& TypeDescription::GetFields() const
{
	return m_fields;
}

std::shared_ptr<void> TypeDescription::CreateObject() const
{
	return m_create();
}

std::optional<size_t> TypeDescription::FindField(std::string_view name) const
{
	for (size_t i = 0; i < m_fields.size(); i++)
		if (m_fields[i].name == name || std::ranges::contains(m_fields[i].oldNames, name))
			return i;

	return {};
}

size_t TypeDescription::AddField(FieldDescription field)
{
	CheckNameIsNew(field.name);

	m_fields.push_back(std::move(field));

	return m_fields.size() - 1;
}

void TypeDescription::CheckNameIsNew(const std::string& name) const
{
	THROW_INTERNAL_ERROR_IF("Described field has no name", name.empty());
	THROW_INTERNAL_ERROR_IF(("Name of a field is used twice: " + name).c_str(), FindField(name).has_value());
}

FieldBuilder::FieldBuilder(TypeDescription& type, size_t field)
	:
	m_pType(&type),
	m_field(field)
{

}

FieldBuilder& FieldBuilder::SetLimits(double minimum, double maximum)
{
	THROW_INTERNAL_ERROR_IF("Limits of a field are the wrong way round", !(minimum <= maximum));

	SetMinimum(minimum);
	m_pType->m_fields[m_field].maximum = maximum;

	return *this;
}

FieldBuilder& FieldBuilder::SetMinimum(double minimum)
{
	CheckIsNumeric();
	m_pType->m_fields[m_field].minimum = minimum;

	return *this;
}

FieldBuilder& FieldBuilder::AddOldName(std::string name)
{
	m_pType->CheckNameIsNew(name);
	m_pType->m_fields[m_field].oldNames.push_back(std::move(name));

	return *this;
}

void FieldBuilder::CheckIsNumeric() const
{
	ValueDescription value = m_pType->m_fields[m_field].value;

	while (value.kind == ValueKind::Array)
		value = value.array->element;

	THROW_INTERNAL_ERROR_IF("Only numbers and vectors can have limits", value.kind == ValueKind::Bool || value.kind > ValueKind::Float4);
}
