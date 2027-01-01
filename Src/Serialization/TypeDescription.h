#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Macros/ErrorMacros.h"

#include <DirectXMath.h>

#include <concepts>
#include <cstdint>
#include <limits>
#include <type_traits>

// describes the fields of plain structs, so that code which knows nothing about a type can save, load and show it.
// A type is described by a function beside it, which is found by the type of its parameter:
//
//	void Describe(TypeBuilder<DoorComponent>& type)
//	{
//		type.SetName("Door");
//		type.Field("openAngle", &DoorComponent::openAngle).SetLimits(0.0f, 3.14f);
//	}
//
// The types of fields which are structs or enums themselves need a description too, enums with an EnumBuilder.
// It has to be declared before the first use of GetType. A type may not contain itself, also not in an array

class TypeDescription;
class EnumDescription;
struct ArrayDescription;

// the numbers are written into files: never change them, add new kinds at the end
enum class ValueKind : std::uint8_t
{
	Bool = 0,
	Int8 = 1,
	UInt8 = 2,
	Int16 = 3,
	UInt16 = 4,
	Int32 = 5,
	UInt32 = 6,
	Int64 = 7,
	UInt64 = 8,
	Float = 9,
	Double = 10,
	Float2 = 11,
	Float3 = 12,
	Float4 = 13,
	Float4x4 = 14,
	String = 15,
	Enum = 16,
	Entity = 17,
	Struct = 18,
	Array = 19 // std::vector, std::array and std::optional, which is an array of up to one
};

struct ValueDescription
{
	ValueKind kind = ValueKind::Bool;
	const TypeDescription* type = nullptr; // only of a struct
	const EnumDescription* enumeration = nullptr; // only of an enum
	const ArrayDescription* array = nullptr; // only of an array
};

struct ArrayDescription
{
	ValueDescription element;
	size_t minCount = 0;
	size_t maxCount = std::numeric_limits<size_t>::max();

	size_t (*getCount)(const void* array) = nullptr;
	void (*setCount)(void* array, size_t count) = nullptr; // between minCount and maxCount
	void* (*getElement)(void* array, size_t index) = nullptr;
	const void* (*getConstElement)(const void* array, size_t index) = nullptr;
};

class EnumDescription
{
	template<class T>
	friend class EnumBuilder;

public:
	struct Value
	{
		std::string name;
		std::int64_t value = 0;
	};

public:
	const std::string& GetName() const;
	const std::vector<Value>& GetValues() const;
	const std::vector<Value>& GetOldNames() const;

	// nullptr if there is none
	const Value* Find(std::int64_t value) const;
	const Value* Find(std::string_view name) const; // also by an old name

	std::int64_t Read(const void* object) const;
	void Write(void* object, std::int64_t value) const;

private:
	void Add(std::string name, std::int64_t value);
	void AddOldName(std::string name, std::int64_t value);

private:
	std::string m_name;
	std::vector<Value> m_values;
	std::vector<Value> m_oldNames;
	size_t m_size = 0; // in bytes
};

struct FieldDescription
{
	std::string name;
	std::vector<std::string> oldNames;
	ValueDescription value;
	size_t offset = 0; // in bytes

	// of a number, or of each component of a vector. Elements of arrays are checked as well
	std::optional<double> minimum;
	std::optional<double> maximum;
};

class TypeDescription
{
	template<class T>
	friend class TypeBuilder;
	friend class FieldBuilder;

public:
	const std::string& GetName() const;
	const std::vector<FieldDescription>& GetFields() const;

	// index into the fields, also by an old name
	std::optional<size_t> FindField(std::string_view name) const;

	// a default constructed object of the type
	std::shared_ptr<void> CreateObject() const;

private:
	size_t AddField(FieldDescription field); // returns its index
	void CheckNameIsNew(const std::string& name) const;

private:
	std::string m_name;
	std::vector<FieldDescription> m_fields;
	std::shared_ptr<void> (*m_create)() = nullptr;
};

// for settings of a field after it was added
class FieldBuilder
{
public:
	FieldBuilder(TypeDescription& type, size_t field);

public:
	// only for numbers, vectors and arrays of them
	FieldBuilder& SetLimits(double minimum, double maximum);
	FieldBuilder& SetMinimum(double minimum);

	// of a renamed field, so that files which were saved before can still be loaded
	FieldBuilder& AddOldName(std::string name);

private:
	void CheckIsNumeric() const;

private:
	TypeDescription* m_pType = nullptr;
	size_t m_field = 0;
};

template<class T>
class TypeBuilder;

template<class T>
class EnumBuilder;

// description of a struct, created on first use
template<class T>
const TypeDescription& GetType();

template<class T>
const EnumDescription& GetEnum();

namespace TypeDetail
{
	template<class T>
	struct ArrayAccess
	{
		static constexpr bool isArray = false;
	};

	template<class T>
	struct ArrayAccess<std::vector<T>>
	{
		static_assert(!std::is_same_v<T, bool>, "Elements of std::vector<bool> have no address, use std::uint8_t");

		static constexpr bool isArray = true;
		static constexpr size_t minCount = 0;
		static constexpr size_t maxCount = std::numeric_limits<std::uint32_t>::max();
		using Element = T;

		static size_t GetCount(const std::vector<T>& array) { return array.size(); }
		static void SetCount(std::vector<T>& array, size_t count) { array.resize(count); }
		static T& GetElement(std::vector<T>& array, size_t index) { return array[index]; }
	};

	template<class T, size_t count>
	struct ArrayAccess<std::array<T, count>>
	{
		static constexpr bool isArray = true;
		static constexpr size_t minCount = count;
		static constexpr size_t maxCount = count;
		using Element = T;

		static size_t GetCount(const std::array<T, count>&) { return count; }
		static void SetCount(std::array<T, count>&, size_t) {}
		static T& GetElement(std::array<T, count>& array, size_t index) { return array[index]; }
	};

	template<class T>
	struct ArrayAccess<std::optional<T>>
	{
		static constexpr bool isArray = true;
		static constexpr size_t minCount = 0;
		static constexpr size_t maxCount = 1;
		using Element = T;

		static size_t GetCount(const std::optional<T>& array) { return array.has_value() ? 1 : 0; }
		static T& GetElement(std::optional<T>& array, size_t) { return *array; }

		static void SetCount(std::optional<T>& array, size_t count)
		{
			if (count == 0)
				array.reset();
			else if (!array)
				array.emplace();
		}
	};

	template<class T>
	const ArrayDescription& GetArray();

	template<class T>
	ValueDescription DescribeValue()
	{
		ValueDescription value;

		if constexpr (std::is_same_v<T, bool>)
			value.kind = ValueKind::Bool;
		else if constexpr (std::is_integral_v<T>)
		{
			if constexpr (sizeof(T) == 1)
				value.kind = std::is_signed_v<T> ? ValueKind::Int8 : ValueKind::UInt8;
			else if constexpr (sizeof(T) == 2)
				value.kind = std::is_signed_v<T> ? ValueKind::Int16 : ValueKind::UInt16;
			else if constexpr (sizeof(T) == 4)
				value.kind = std::is_signed_v<T> ? ValueKind::Int32 : ValueKind::UInt32;
			else
				value.kind = std::is_signed_v<T> ? ValueKind::Int64 : ValueKind::UInt64;
		}
		else if constexpr (std::is_same_v<T, float>)
			value.kind = ValueKind::Float;
		else if constexpr (std::is_same_v<T, double>)
			value.kind = ValueKind::Double;
		else if constexpr (std::is_same_v<T, DirectX::XMFLOAT2>)
			value.kind = ValueKind::Float2;
		else if constexpr (std::is_same_v<T, DirectX::XMFLOAT3>)
			value.kind = ValueKind::Float3;
		else if constexpr (std::is_same_v<T, DirectX::XMFLOAT4>)
			value.kind = ValueKind::Float4;
		else if constexpr (std::is_same_v<T, DirectX::XMFLOAT4X4>)
			value.kind = ValueKind::Float4x4;
		else if constexpr (std::is_same_v<T, std::string>)
			value.kind = ValueKind::String;
		else if constexpr (std::is_same_v<T, Entity>)
			value.kind = ValueKind::Entity;
		else if constexpr (std::is_enum_v<T>)
		{
			value.kind = ValueKind::Enum;
			value.enumeration = &GetEnum<T>();
		}
		else if constexpr (ArrayAccess<T>::isArray)
		{
			value.kind = ValueKind::Array;
			value.array = &GetArray<T>();
		}
		else
		{
			static_assert(std::is_class_v<T>, "Fields of this type can't be described");

			value.kind = ValueKind::Struct;
			value.type = &GetType<T>();
		}

		return value;
	}

	template<class T>
	const ArrayDescription& GetArray()
	{
		using Access = ArrayAccess<T>;

		static const ArrayDescription description = []()
			{
				ArrayDescription array;
				array.element = DescribeValue<typename Access::Element>();
				array.minCount = Access::minCount;
				array.maxCount = Access::maxCount;
				array.getCount = [](const void* object) { return Access::GetCount(*static_cast<const T*>(object)); };
				array.setCount = [](void* object, size_t count) { Access::SetCount(*static_cast<T*>(object), count); };
				array.getElement = [](void* object, size_t index) -> void* { return &Access::GetElement(*static_cast<T*>(object), index); };
				array.getConstElement = [](const void* object, size_t index) -> const void*
					{
						// only the address is used
						return &Access::GetElement(*const_cast<T*>(static_cast<const T*>(object)), index);
					};

				return array;
			}();

		return description;
	}
}

template<class T>
class TypeBuilder
{
public:
	explicit TypeBuilder(TypeDescription& type)
		:
		m_pType(&type)
	{
		m_pType->m_create = []() -> std::shared_ptr<void> { return std::make_shared<T>(); };
	}

public:
	// written into files for components and definitions, so it has to stay
	void SetName(std::string name)
	{
		m_pType->m_name = std::move(name);
	}

	// also takes fields of base classes
	template<class F, class Owner>
		requires std::derived_from<T, Owner>
	FieldBuilder Field(std::string name, F Owner::* member)
	{
		FieldDescription field;
		field.name = std::move(name);
		field.value = TypeDetail::DescribeValue<F>();
		field.offset = static_cast<size_t>(reinterpret_cast<const std::byte*>(&(m_example.*member)) - reinterpret_cast<const std::byte*>(&m_example));

		return FieldBuilder(*m_pType, m_pType->AddField(std::move(field)));
	}

private:
	TypeDescription* m_pType = nullptr;
	T m_example = {}; // offsets are measured on it
};

template<class T>
class EnumBuilder
{
public:
	explicit EnumBuilder(EnumDescription& enumeration)
		:
		m_pEnumeration(&enumeration)
	{
		m_pEnumeration->m_size = sizeof(T);
	}

public:
	void SetName(std::string name)
	{
		m_pEnumeration->m_name = std::move(name);
	}

	// the name is written into files, the number is not
	void Value(std::string name, T value)
	{
		m_pEnumeration->Add(std::move(name), static_cast<std::int64_t>(value));
	}

	void OldName(std::string name, T value)
	{
		m_pEnumeration->AddOldName(std::move(name), static_cast<std::int64_t>(value));
	}

private:
	EnumDescription* m_pEnumeration = nullptr;
};

template<class T>
const TypeDescription& GetType()
{
	static const TypeDescription description = []()
		{
			TypeDescription type;
			TypeBuilder<T> builder(type);
			Describe(builder);

			THROW_INTERNAL_ERROR_IF("Described type has no name", type.GetName().empty());

			return type;
		}();

	return description;
}

template<class T>
const EnumDescription& GetEnum()
{
	static const EnumDescription description = []()
		{
			EnumDescription enumeration;
			EnumBuilder<T> builder(enumeration);
			Describe(builder);

			THROW_INTERNAL_ERROR_IF("Described enum has no name", enumeration.GetName().empty());

			return enumeration;
		}();

	return description;
}
