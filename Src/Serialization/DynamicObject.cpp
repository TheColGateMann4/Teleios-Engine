#include "DynamicObject.h"

#include <algorithm>
#include <charconv>

namespace
{
	template<class Object>
	auto* FindField(Object& object, std::string_view name)
	{
		const auto found = std::ranges::find(object.fields, name, &DynamicField::name);

		return found == object.fields.end() ? nullptr : &found->value;
	}

	template<class Object, class Value = std::remove_pointer_t<decltype(FindField(std::declval<Object&>(), {}))>>
	Value* FindByPath(Object& object, std::string_view path)
	{
		size_t end = path.find_first_of(".[");
		Value* value = FindField(object, path.substr(0, end));

		while (value != nullptr && end != std::string_view::npos)
		{
			const bool isIndex = path[end] == '[';
			path.remove_prefix(end + 1);

			if (isIndex)
			{
				size_t index = 0;
				const auto [last, error] = std::from_chars(path.data(), path.data() + path.size(), index);

				if (error != std::errc() || last == path.data() + path.size() || *last != ']' || value->kind != ValueKind::Array || index >= value->elements.size())
					return nullptr;

				path.remove_prefix(static_cast<size_t>(last - path.data()) + 1);
				value = &value->elements[index];

				// what can follow an index
				if (!path.empty() && path.front() != '.' && path.front() != '[')
					return nullptr;

				end = path.empty() ? std::string_view::npos : 0;
			}
			else
			{
				end = path.find_first_of(".[");
				value = value->kind == ValueKind::Struct ? FindField(value->object, path.substr(0, end)) : nullptr;
			}
		}

		return value;
	}
}

size_t DynamicDetail::GetFloatCount(ValueKind kind)
{
	if (kind == ValueKind::Float)
		return 1;

	if (kind == ValueKind::Float2)
		return 2;

	if (kind == ValueKind::Float3)
		return 3;

	if (kind == ValueKind::Float4)
		return 4;

	return kind == ValueKind::Float4x4 ? 16 : 0;
}

DynamicValue* DynamicObject::Find(std::string_view name)
{
	return FindField(*this, name);
}

const DynamicValue* DynamicObject::Find(std::string_view name) const
{
	return FindField(*this, name);
}

void DynamicObject::Set(std::string_view name, DynamicValue value)
{
	if (DynamicValue* found = Find(name))
		*found = std::move(value);
	else
		fields.push_back({ std::string(name), std::move(value) });
}

DynamicValue* DynamicObject::FindPath(std::string_view path)
{
	return FindByPath(*this, path);
}

const DynamicValue* DynamicObject::FindPath(std::string_view path) const
{
	return FindByPath(*this, path);
}

DynamicValue DynamicValue::MakeEnum(std::string name)
{
	DynamicValue result;
	result.kind = ValueKind::Enum;
	result.text = std::move(name);

	return result;
}
