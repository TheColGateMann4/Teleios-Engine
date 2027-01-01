#pragma once
#include "Serialization/TypeDescription.h"

#include <memory>
#include <string_view>
#include <type_traits>
#include <vector>

// the types of definitions, so that code which doesn't know them can list them and create objects by name.
// A game registers its types at startup, before other threads use the table
namespace DataTypes
{
	struct Type
	{
		const TypeDescription* description = nullptr;
		std::shared_ptr<void> (*create)() = nullptr; // an object with the defaults of the type
	};

	// the function behind Register. Throws if another type has the name
	void Add(const TypeDescription& description, std::shared_ptr<void> (*create)());

	// the same type may be registered again
	template<class T>
	void Register()
	{
		static_assert(std::is_default_constructible_v<T>, "A type of definitions needs a default constructor");

		Add(GetType<T>(), []() -> std::shared_ptr<void> { return std::make_shared<T>(); });
	}

	// sorted by name. The entries stay valid
	std::vector<const Type*> GetAll();

	// nullptr if there is none
	const Type* Find(std::string_view name);
}
