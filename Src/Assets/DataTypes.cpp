#include "DataTypes.h"

#include "Macros/ErrorMacros.h"

#include <format>
#include <map>
#include <string>

namespace
{
	// by name, and the entries don't move when more are added
	std::map<std::string, DataTypes::Type, std::less<>>& GetTable()
	{
		static std::map<std::string, DataTypes::Type, std::less<>> table;

		return table;
	}
}

void DataTypes::Add(const TypeDescription& description, std::shared_ptr<void> (*create)())
{
	const auto [entry, isNew] = GetTable().try_emplace(description.GetName(), Type{ &description, create });

	// files name their type, so a name can only mean one
	THROW_INTERNAL_ERROR_IF(std::format("Another type of definitions is named {} already", description.GetName()).c_str(),
		!isNew && entry->second.description != &description);
}

std::vector<const DataTypes::Type*> DataTypes::GetAll()
{
	std::vector<const Type*> result;

	for (const auto& [name, type] : GetTable())
		result.push_back(&type);

	return result;
}

const DataTypes::Type* DataTypes::Find(std::string_view name)
{
	const auto found = GetTable().find(name);

	return found == GetTable().end() ? nullptr : &found->second;
}
