#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// a rectangle of a grid, such as of samples or texels
struct GridRect
{
	std::uint32_t x = 0;
	std::uint32_t z = 0;
	std::uint32_t width = 0;
	std::uint32_t depth = 0;

	bool IsEmpty() const
	{
		return width == 0 || depth == 0;
	}

	// the smallest rectangle around both
	void Include(const GridRect& other)
	{
		if (other.IsEmpty())
			return;

		if (IsEmpty())
		{
			*this = other;
			return;
		}

		const std::uint32_t endX = (std::max)(x + width, other.x + other.width);
		const std::uint32_t endZ = (std::max)(z + depth, other.z + other.depth);

		x = (std::min)(x, other.x);
		z = (std::min)(z, other.z);
		width = endX - x;
		depth = endZ - z;
	}
};

// which parts of up to Count grids changed, so that several users can each follow the changes at their own pace.
// Old entries are merged, so what is returned may cover more than what changed, never less
template<size_t Count>
class GridChangeLog
{
public:
	using Rects = std::array<GridRect, Count>;

public:
	// 0 as long as nothing was changed
	std::uint64_t GetRevision() const
	{
		return m_revision;
	}

	void Add(const Rects& rects)
	{
		constexpr size_t capacity = 8;

		m_entries.push_back({ ++m_revision, rects });

		if (m_entries.size() > capacity)
		{
			Include(m_entries[1].rects, m_entries[0].rects);
			m_entries.erase(m_entries.begin());
		}
	}

	// everything which changed after that revision
	Rects GetSince(std::uint64_t revision) const
	{
		Rects result = {};

		for (const Entry& entry : m_entries)
			if (entry.revision > revision)
				Include(result, entry.rects);

		return result;
	}

private:
	struct Entry
	{
		std::uint64_t revision;
		Rects rects;
	};

	static void Include(Rects& target, const Rects& source)
	{
		for (size_t i = 0; i < Count; i++)
			target[i].Include(source[i]);
	}

private:
	std::uint64_t m_revision = 0;
	std::vector<Entry> m_entries; // oldest first
};
