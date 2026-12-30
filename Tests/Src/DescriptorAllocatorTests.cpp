// descriptor slot allocator without GPU dependencies
#include "Error/ErrorHandler.h"
#include "Graphics/Core/DescriptorAllocator.h"

#include <doctest/doctest.h>

#include <utility>
#include <vector>

namespace
{
	std::vector<std::pair<unsigned int, unsigned int>> CollectLiveRanges(const DescriptorAllocator& allocator)
	{
		std::vector<std::pair<unsigned int, unsigned int>> ranges;

		allocator.ForEachLiveRange([&](unsigned int startIndex, unsigned int count)
		{
			ranges.emplace_back(startIndex, count);
		});

		return ranges;
	}
}

TEST_SUITE("DescriptorAllocator")
{
	TEST_CASE("Initial capacity and sequential allocation")
	{
		DescriptorAllocator allocator;

		CHECK_FALSE(allocator.IsInitialized());
		CHECK(allocator.GetCapacity() == 0);
		CHECK(allocator.GetNextHandleIndex() == 0);
		CHECK(allocator.GetLiveCount() == 0);
		CHECK(allocator.GetReservedCount() == 0);

		CHECK_THROWS_AS(allocator.Allocate(), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.Free(0), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.RequestMoreSpace(1), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.NeedsGrowth(), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.ComputeNewCapacity(4), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.GrowTo(4), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.IsAllocated(0), ErrorHandler::Exception);

		{
			DescriptorAllocator invalid;
			CHECK_THROWS_AS(invalid.Initialize(0), ErrorHandler::Exception);
		}

		allocator.Initialize(4);
		CHECK(allocator.IsInitialized());
		CHECK(allocator.GetCapacity() == 4);
		CHECK_THROWS_AS(allocator.Initialize(4), ErrorHandler::Exception);

		for (unsigned int i = 0; i < 4; i++)
		{
			CHECK_FALSE(allocator.IsAllocated(i));
			CHECK(allocator.Allocate() == i);
			CHECK(allocator.IsAllocated(i));
			CHECK(allocator.GetNextHandleIndex() == i + 1);
			CHECK(allocator.GetLiveCount() == i + 1);
		}

		CHECK_THROWS_AS(allocator.Allocate(), ErrorHandler::Exception);
	}

	TEST_CASE("Free list reuses slots in LIFO order")
	{
		DescriptorAllocator allocator;
		allocator.Initialize(5);

		CHECK(allocator.Allocate() == 0);
		CHECK(allocator.Allocate() == 1);
		CHECK(allocator.Allocate() == 2);
		CHECK(allocator.Allocate() == 3);

		allocator.Free(1);
		allocator.Free(3);

		CHECK_FALSE(allocator.IsAllocated(1));
		CHECK_FALSE(allocator.IsAllocated(3));
		CHECK(allocator.IsAllocated(0));
		CHECK(allocator.IsAllocated(2));
		CHECK(allocator.GetLiveCount() == 2);
		CHECK(allocator.GetNextHandleIndex() == 4);

		CHECK(allocator.Allocate() == 3);
		CHECK(allocator.Allocate() == 1);
		CHECK(allocator.Allocate() == 4);
		CHECK(allocator.GetLiveCount() == 5);
		CHECK(allocator.GetNextHandleIndex() == 5);
	}

	TEST_CASE("Double-free and out-of-bounds operations throw")
	{
		DescriptorAllocator allocator;
		allocator.Initialize(4);

		const unsigned int first = allocator.Allocate();
		CHECK(first == 0);

		CHECK_THROWS_AS(allocator.Free(1), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.Free(10), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.IsAllocated(4), ErrorHandler::Exception);

		allocator.Free(first);
		CHECK_THROWS_AS(allocator.Free(first), ErrorHandler::Exception);
	}

	TEST_CASE("Reservations persist across frames until claimed")
	{
		DescriptorAllocator allocator;
		allocator.Initialize(4);

		// frame 1: reserve 3 slots, claim only 1
		allocator.RequestMoreSpace(3);
		CHECK(allocator.GetReservedCount() == 3);
		CHECK_FALSE(allocator.NeedsGrowth());

		CHECK(allocator.Allocate() == 0);
		CHECK(allocator.GetReservedCount() == 2);
		CHECK_FALSE(allocator.NeedsGrowth());

		// frame 2: reserve 2 more slots -> 4 unclaimed reserved, 3 spare left
		allocator.RequestMoreSpace(2);
		CHECK(allocator.GetReservedCount() == 4);
		CHECK(allocator.NeedsGrowth());

		// freeing an existing slot adds to spare capacity
		allocator.Free(0);
		CHECK_FALSE(allocator.NeedsGrowth());

		// claiming from free list consumes a reservation without underflowing when zero
		CHECK(allocator.Allocate() == 0);
		CHECK(allocator.GetReservedCount() == 3);
		CHECK(allocator.Allocate() == 1);
		CHECK(allocator.Allocate() == 2);
		CHECK(allocator.Allocate() == 3);
		CHECK(allocator.GetReservedCount() == 0);

		// releasing and reallocating with zero reservations stays at 0
		allocator.Free(2);
		CHECK(allocator.Allocate() == 2);
		CHECK(allocator.GetReservedCount() == 0);
	}

	TEST_CASE("Geometric growth calculation and GrowTo")
	{
		DescriptorAllocator allocator;
		allocator.Initialize(4);

		CHECK_THROWS_AS(allocator.GrowTo(4), ErrorHandler::Exception);
		CHECK_THROWS_AS(allocator.GrowTo(2), ErrorHandler::Exception);

		allocator.Allocate();
		allocator.Allocate();
		allocator.RequestMoreSpace(3);
		CHECK(allocator.NeedsGrowth());

		// live (2) + reserved (3) + chunk (1) = 6, doubled capacity = 8 -> max is 8
		CHECK(allocator.ComputeNewCapacity(1) == 8);

		// live (2) + reserved (3) + chunk (10) = 15 -> exceeds doubled capacity (8)
		const unsigned int newCapacity = allocator.ComputeNewCapacity(10);
		CHECK(newCapacity == 15);

		allocator.GrowTo(newCapacity);
		CHECK(allocator.GetCapacity() == 15);
		CHECK_FALSE(allocator.NeedsGrowth());
		CHECK(allocator.IsAllocated(0));
		CHECK(allocator.IsAllocated(1));
		CHECK_FALSE(allocator.IsAllocated(14));
		CHECK(allocator.Allocate() == 2);
		CHECK(allocator.GetReservedCount() == 2);
	}

	TEST_CASE("Live range coalescing handles empty, full, and holed layouts")
	{
		// empty
		{
			DescriptorAllocator allocator;
			allocator.Initialize(4);
			CHECK(CollectLiveRanges(allocator).empty());
		}

		// single element live and freed
		{
			DescriptorAllocator allocator;
			allocator.Initialize(4);
			CHECK(allocator.Allocate() == 0);
			CHECK(CollectLiveRanges(allocator) == std::vector<std::pair<unsigned int, unsigned int>>{ { 0, 1 } });

			allocator.Free(0);
			CHECK(CollectLiveRanges(allocator).empty());
		}

		// full range
		{
			DescriptorAllocator allocator;
			allocator.Initialize(4);
			for (unsigned int i = 0; i < 4; i++)
				allocator.Allocate();

			CHECK(CollectLiveRanges(allocator) == std::vector<std::pair<unsigned int, unsigned int>>{ { 0, 4 } });
		}

		// leading, middle, and trailing holes
		{
			DescriptorAllocator allocator;
			allocator.Initialize(8);
			for (unsigned int i = 0; i < 8; i++)
				allocator.Allocate();

			allocator.Free(0);
			allocator.Free(2);
			allocator.Free(5);
			allocator.Free(7);

			const std::vector<std::pair<unsigned int, unsigned int>> expected = {
				{ 1, 1 },
				{ 3, 2 },
				{ 6, 1 }
			};
			CHECK(CollectLiveRanges(allocator) == expected);
		}
	}
}
