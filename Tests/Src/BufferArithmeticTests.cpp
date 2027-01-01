#include "Graphics/Resources/BufferArithmetic.h"

#include <doctest/doctest.h>

#include <limits>

TEST_SUITE("BufferArithmetic")
{
	constexpr size_t kilobyte = 1024;
	constexpr size_t megabyte = 1024 * kilobyte;

	TEST_CASE("A buffer which is large enough keeps its size")
	{
		CHECK(BufferArithmetic::GetGrownSize(megabyte, megabyte, 1) == megabyte);
		CHECK(BufferArithmetic::GetGrownSize(megabyte, 10, 4) == megabyte);
	}

	TEST_CASE("The first buffer fits what is needed")
	{
		CHECK(BufferArithmetic::GetGrownSize(0, 1, 1) == 64 * kilobyte);
		CHECK(BufferArithmetic::GetGrownSize(0, 100 * megabyte, 1) == 100 * megabyte);
	}

	TEST_CASE("A buffer which grows gets half of its size more, up to a cap")
	{
		CHECK(BufferArithmetic::GetGrownSize(megabyte, megabyte + 1, 1) == megabyte + megabyte / 2);
		CHECK(BufferArithmetic::GetGrownSize(400 * megabyte, 401 * megabyte, 1) == 464 * megabyte);

		// a push larger than the reserve gets what it needs
		CHECK(BufferArithmetic::GetGrownSize(megabyte, 100 * megabyte, 1) == 100 * megabyte);
	}

	TEST_CASE("Sizes are whole elements which hold everything")
	{
		// vertices of 44 bytes, which the granularity isn't a multiple of
		const size_t size = BufferArithmetic::GetGrownSize(0, 44 * 5000, 44);

		CHECK(size % 44 == 0);
		CHECK(size >= 44 * 5000);
		CHECK(size < 44 * 5000 + 64 * kilobyte + 44);

		// 16 bit indices in a buffer which was made for 32 bit ones
		CHECK(BufferArithmetic::GetGrownSize(0, 6, 4) % 4 == 0);
	}

	TEST_CASE("A buffer doesn't grow over 4 GB")
	{
		const size_t limit = (std::numeric_limits<unsigned int>::max)();

		CHECK(BufferArithmetic::GetGrownSize(limit - megabyte, limit - 100, 1) == limit);
		CHECK_THROWS(BufferArithmetic::GetGrownSize(0, limit + 1, 1));
		CHECK_THROWS(BufferArithmetic::GetGrownSize(0, limit, 44));
		CHECK_THROWS(BufferArithmetic::GetGrownSize(0, 1, 0));
	}

	TEST_CASE("Data shares upload pages")
	{
		UploadPageLayout layout;

		const UploadPageLayout::Place first = layout.Add(100);
		CHECK(first.needsNewPage);
		CHECK(first.offset == 0);
		CHECK(first.capacity == UploadPageLayout::pageSize);

		const UploadPageLayout::Place second = layout.Add(100);
		CHECK_FALSE(second.needsNewPage);
		CHECK(second.offset == 112);

		CHECK(layout.Add(UploadPageLayout::pageSize).needsNewPage);
	}

	TEST_CASE("A large push gets a page of its size")
	{
		UploadPageLayout layout;

		const UploadPageLayout::Place large = layout.Add(3 * megabyte);
		CHECK(large.needsNewPage);
		CHECK(large.capacity == 3 * megabyte);

		CHECK(layout.Add(1).needsNewPage);
	}

	TEST_CASE("A reset layout starts a new page")
	{
		UploadPageLayout layout;

		layout.Add(1);
		layout.Reset();

		CHECK(layout.Add(1).needsNewPage);
	}
}
