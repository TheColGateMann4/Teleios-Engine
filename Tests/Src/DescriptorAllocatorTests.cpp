#include "Graphics/Core/DescriptorAllocator.h"

#include <doctest/doctest.h>

TEST_SUITE("DescriptorAllocator")
{
	TEST_CASE("Allocations reduce outstanding requests")
	{
		DescriptorAllocator allocator(16, 0);

		allocator.Request(3);
		CHECK(allocator.GetRequestedCount() == 3);

		CHECK(allocator.Allocate() == 0);
		CHECK(allocator.Allocate() == 1);
		CHECK(allocator.GetRequestedCount() == 1);
		CHECK(allocator.GetEndIndex() == 2);
	}

	TEST_CASE("Allocation without a request leaves no requests")
	{
		DescriptorAllocator allocator(4, 0);

		CHECK(allocator.Allocate() == 0);
		CHECK(allocator.GetRequestedCount() == 0);
		CHECK_FALSE(allocator.NeedsGrowth());
	}

	TEST_CASE("Freed slots are used again")
	{
		DescriptorAllocator allocator(2, 0);

		const unsigned int first = allocator.Allocate();
		allocator.Allocate();
		CHECK_THROWS(allocator.Allocate());

		allocator.Free(first);
		CHECK(allocator.Allocate() == first);
		CHECK(allocator.GetEndIndex() == 2);
		CHECK_THROWS(allocator.Free(2));
	}

	TEST_CASE("Margin is kept free")
	{
		DescriptorAllocator allocator(16, 4);

		for (int i = 0; i < 12; i++)
			allocator.Allocate();

		CHECK_FALSE(allocator.NeedsGrowth());
		CHECK(allocator.GetNeededCapacity() == 16);

		allocator.Allocate();
		CHECK(allocator.NeedsGrowth());
		CHECK(allocator.GetNeededCapacity() == 32);
	}

	TEST_CASE("Growth at least doubles and fits all requests")
	{
		DescriptorAllocator allocator(16, 4);

		allocator.Request(13);
		CHECK(allocator.GetNeededCapacity() == 32);

		allocator.Request(100);
		CHECK(allocator.GetNeededCapacity() == 117);

		allocator.SetCapacity(allocator.GetNeededCapacity());
		CHECK_FALSE(allocator.NeedsGrowth());
	}

	TEST_CASE("Freed slots count as room for requests")
	{
		DescriptorAllocator allocator(8, 0);

		for (int i = 0; i < 8; i++)
			allocator.Allocate();

		allocator.Free(3);
		allocator.Request(1);
		CHECK_FALSE(allocator.NeedsGrowth());

		allocator.Request(1);
		CHECK(allocator.NeedsGrowth());
		CHECK(allocator.GetNeededCapacity() == 16);
	}
}
