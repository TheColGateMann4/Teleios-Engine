#include "PreparedResources.h"

#include <algorithm>
#include <iterator>

bool PreparedHandle::IsDone() const
{
	return std::ranges::all_of(m_entries, [](const auto& entry) { return entry->job.IsDone(); });
}

bool PreparedHandle::HasFailed() const
{
	return std::ranges::any_of(m_entries, [](const auto& entry) { return entry->hasFailed.load(); });
}

void PreparedHandle::Wait() const
{
	for (const auto& entry : m_entries)
		entry->job.Wait();
}

void PreparedHandle::Add(PreparedHandle&& other)
{
	std::ranges::move(other.m_entries, std::back_inserter(m_entries));
	other.m_entries.clear();
}
