#pragma once
#include "Includes/CppIncludes.h"
#include "Serialization/ObjectReader.h"
#include "Macros/ErrorMacros.h"

// helpers of the components which are edited as a description of what they hold

// numbers for objects which an edited component refers to, such as the shape of a body. With it, undo brings back the
// same object, so that it stays shared, also one which can't be described. Each object which got a number stays alive.
// Numbers are only good while the program runs. Main thread only
template<class T>
class EditReferences
{
public:
	// 0 for none
	std::uint64_t Keep(const std::shared_ptr<const T>& object)
	{
		if (object == nullptr)
			return 0;

		std::uint64_t& number = m_numbers[object.get()];

		if (number == 0)
		{
			m_objects.push_back(object);
			number = m_objects.size();
		}

		return number;
	}

	std::shared_ptr<const T> Find(std::uint64_t number) const
	{
		return number == 0 || number > m_objects.size() ? nullptr : m_objects[number - 1];
	}

private:
	std::vector<std::shared_ptr<const T>> m_objects;
	std::unordered_map<const T*, std::uint64_t> m_numbers;
};

namespace EditDetail
{
	// like a read of a file, but a value which doesn't fit is refused instead of being changed to one which does
	template<class T>
	void Read(ObjectReader& reader, T& object)
	{
		const size_t issueCount = reader.GetIssues().size();

		THROW_INTERNAL_ERROR_IF("A component is damaged", !reader.Read(object));

		if (reader.GetIssues().size() != issueCount)
		{
			const std::string issue = reader.GetIssues()[issueCount];
			THROW_INTERNAL_ERROR(issue.c_str());
		}
	}
}
