#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Serialization/TypeDescription.h"

#include <DirectXMath.h>

// objects made of named fields at runtime, for code which doesn't have the C++ type of an object. ObjectWriter and
// ObjectReader save and load them like described types, byte for byte

struct DynamicValue;
struct DynamicField;

struct DynamicObject
{
	std::vector<DynamicField> fields; // in the order in which they are saved

	DynamicValue* Find(std::string_view name);
	const DynamicValue* Find(std::string_view name) const;

	// replaces the value of the field, or adds it
	void Set(std::string_view name, DynamicValue value);

	// a field or a part of one, such as "camera.fovAngleY" or "others[1]". nullptr if there is none
	DynamicValue* FindPath(std::string_view path);
	const DynamicValue* FindPath(std::string_view path) const;

	// the fallback if there is no field with that name or it holds something else. Numbers are converted as long as
	// they fit, enums are read as the std::string of their name
	template<class T>
	T Get(std::string_view name, T fallback) const;
};

struct DynamicValue
{
	ValueKind kind = ValueKind::Bool;
	ValueKind elementKind = ValueKind::Bool; // of an array

	std::uint64_t integer = 0; // Bool and the integers, signed ones in two's complement
	double number = 0.0; // Double
	std::vector<float> floats; // Float to Float4x4, with as many numbers as the kind has
	std::string text; // String, and the name of the value of an Enum
	Entity entity;
	std::vector<DynamicValue> elements; // Array
	DynamicObject object; // Struct

	// of bool, the integers, float, double, XMFLOAT2 to XMFLOAT4X4, std::string and Entity
	template<class T>
	static DynamicValue Make(const T& value);

	static DynamicValue MakeEnum(std::string name);

	// nothing if the value is of another kind or a number doesn't fit
	template<class T>
	std::optional<T> Get() const;
};

struct DynamicField
{
	std::string name;
	DynamicValue value;
};

namespace DynamicDetail
{
	// how many floats a value of the kind has, 0 for other kinds
	size_t GetFloatCount(ValueKind kind);
}

template<class T>
DynamicValue DynamicValue::Make(const T& value)
{
	DynamicValue result;

	if constexpr (std::is_same_v<T, Entity>)
	{
		result.kind = ValueKind::Entity;
		result.entity = value;
	}
	else if constexpr (std::is_convertible_v<const T&, std::string_view>)
	{
		result.kind = ValueKind::String;
		result.text = std::string_view(value);
	}
	else if constexpr (std::is_same_v<T, bool>)
		result.integer = value ? 1 : 0;
	else if constexpr (std::is_integral_v<T>)
	{
		result.kind = TypeDetail::DescribeValue<T>().kind;
		result.integer = static_cast<std::uint64_t>(value);
	}
	else if constexpr (std::is_same_v<T, double>)
	{
		result.kind = ValueKind::Double;
		result.number = value;
	}
	else
	{
		static_assert(std::is_same_v<T, float> || std::is_same_v<T, DirectX::XMFLOAT2> || std::is_same_v<T, DirectX::XMFLOAT3>
			|| std::is_same_v<T, DirectX::XMFLOAT4> || std::is_same_v<T, DirectX::XMFLOAT4X4>, "This type is no value");

		result.kind = TypeDetail::DescribeValue<T>().kind;
		result.floats.resize(sizeof(T) / sizeof(float));
		std::memcpy(result.floats.data(), &value, sizeof(T));
	}

	return result;
}

template<class T>
std::optional<T> DynamicValue::Get() const
{
	if constexpr (std::is_same_v<T, Entity>)
		return kind == ValueKind::Entity ? std::optional<T>(entity) : std::nullopt;
	else if constexpr (std::is_same_v<T, std::string>)
		return kind == ValueKind::String || kind == ValueKind::Enum ? std::optional<T>(text) : std::nullopt;
	else if constexpr (std::is_arithmetic_v<T>)
	{
		double asDouble = 0.0;
		const bool isSigned = kind == ValueKind::Int8 || kind == ValueKind::Int16 || kind == ValueKind::Int32 || kind == ValueKind::Int64;

		if (kind == ValueKind::Float && floats.size() == 1)
			asDouble = floats.front();
		else if (kind == ValueKind::Double)
			asDouble = number;
		else if (kind <= ValueKind::UInt64)
		{
			if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>)
			{
				const std::int64_t signedValue = static_cast<std::int64_t>(integer);

				if (isSigned)
					return std::in_range<T>(signedValue) ? std::optional<T>(static_cast<T>(signedValue)) : std::nullopt;

				return std::in_range<T>(integer) ? std::optional<T>(static_cast<T>(integer)) : std::nullopt;
			}
			else
				asDouble = isSigned ? static_cast<double>(static_cast<std::int64_t>(integer)) : static_cast<double>(integer);
		}
		else
			return std::nullopt;

		if constexpr (std::is_same_v<T, bool>)
			return asDouble != 0.0;
		else if constexpr (std::is_integral_v<T>)
		{
			// fractions are cut off, as when a file is read
			const double truncated = std::trunc(asDouble);

			if (!(truncated >= static_cast<double>((std::numeric_limits<T>::min)()) && truncated < std::ldexp(1.0, std::numeric_limits<T>::digits)))
				return std::nullopt;

			return static_cast<T>(truncated);
		}
		else
			return static_cast<T>(asDouble);
	}
	else
	{
		T result{};

		if (kind != TypeDetail::DescribeValue<T>().kind || floats.size() != sizeof(T) / sizeof(float))
			return std::nullopt;

		std::memcpy(&result, floats.data(), sizeof(T));
		return result;
	}
}

template<class T>
T DynamicObject::Get(std::string_view name, T fallback) const
{
	const DynamicValue* value = Find(name);

	if (value == nullptr)
		return fallback;

	return value->Get<T>().value_or(std::move(fallback));
}
