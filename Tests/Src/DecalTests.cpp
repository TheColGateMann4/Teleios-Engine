// selection, fading and images of decals
#include "Scene/Decals.h"

#include <doctest/doctest.h>

namespace
{
	// sees everything between the given X
	Frustum CreateFrustum(float left, float right)
	{
		Frustum frustum;
		frustum.Update(DirectX::XMMatrixOrthographicOffCenterLH(left, right, -10.0f, 10.0f, -100.0f, 100.0f));

		return frustum;
	}

	Decals::Candidate Box(float x, int sortOrder, std::uint64_t id, float size = 1.0f)
	{
		Decals::Candidate candidate;
		REQUIRE(Decals::MakeCandidate(DirectX::XMMatrixScaling(size, size, size) * DirectX::XMMatrixTranslation(x, 0.0f, 0.0f), sortOrder, id, static_cast<size_t>(id), candidate));

		return candidate;
	}

	std::vector<std::uint64_t> Ids(const std::vector<Decals::Candidate>& candidates)
	{
		std::vector<std::uint64_t> ids;

		for (const Decals::Candidate& candidate : candidates)
			ids.push_back(candidate.id);

		return ids;
	}

	std::uint32_t Pixel(std::uint32_t red, std::uint32_t green, std::uint32_t blue, std::uint32_t alpha)
	{
		return red | green << 8 | blue << 16 | alpha << 24;
	}
}

TEST_SUITE("Decals")
{
	TEST_CASE("Boxes without volume are refused")
	{
		Decals::Candidate candidate;

		CHECK_FALSE(Decals::MakeCandidate(DirectX::XMMatrixScaling(1.0f, 0.0f, 1.0f), 0, 0, 0, candidate));
		// a mirrored box has one
		CHECK(Decals::MakeCandidate(DirectX::XMMatrixScaling(-1.0f, 1.0f, 1.0f), 0, 0, 0, candidate));
	}

	TEST_CASE("Bounds hold the turned box")
	{
		Decals::Candidate candidate;
		REQUIRE(Decals::MakeCandidate(DirectX::XMMatrixScaling(2.0f, 4.0f, 6.0f) * DirectX::XMMatrixRotationX(DirectX::XM_PIDIV2), 0, 0, 0, candidate));

		CHECK(candidate.bounds.max.x == doctest::Approx(1.0f));
		CHECK(candidate.bounds.max.y == doctest::Approx(3.0f));
		CHECK(candidate.bounds.max.z == doctest::Approx(2.0f));
	}

	TEST_CASE("Selection culls and sorts by order, then by age")
	{
		std::vector<Decals::Candidate> candidates = { Box(0.0f, 1, 1), Box(20.0f, 0, 2), Box(1.0f, 0, 4), Box(2.0f, 0, 3), Box(3.0f, -5, 9) };

		Decals::Select(candidates, CreateFrustum(-5.0f, 5.0f), 16);

		CHECK(Ids(candidates) == std::vector<std::uint64_t>{ 9, 3, 4, 1 });
	}

	TEST_CASE("Beyond the capacity the lowest decals are dropped")
	{
		std::vector<Decals::Candidate> candidates = { Box(0.0f, 0, 1), Box(0.0f, 0, 2), Box(0.0f, 2, 3), Box(0.0f, 0, 4) };

		Decals::Select(candidates, CreateFrustum(-5.0f, 5.0f), 2);

		CHECK(Ids(candidates) == std::vector<std::uint64_t>{ 4, 3 });
	}

	TEST_CASE("Surfaces which are turned away fade out")
	{
		const float start = DirectX::XMConvertToRadians(60.0f);
		const float end = DirectX::XMConvertToRadians(80.0f);

		CHECK(Decals::GetAngleFade(1.0f, start, end) == doctest::Approx(1.0f));
		CHECK(Decals::GetAngleFade(std::cos(DirectX::XMConvertToRadians(45.0f)), start, end) == doctest::Approx(1.0f));
		CHECK(Decals::GetAngleFade(std::cos(DirectX::XMConvertToRadians(85.0f)), start, end) == 0.0f);
		CHECK(Decals::GetAngleFade(-1.0f, start, end) == 0.0f);

		const float between = Decals::GetAngleFade(std::cos(DirectX::XMConvertToRadians(70.0f)), start, end);
		CHECK(between > 0.0f);
		CHECK(between < 1.0f);

		// the same angle twice is a hard step
		CHECK(Decals::GetAngleFade(std::cos(start) + 0.01f, start, start) == doctest::Approx(1.0f));
		CHECK(Decals::GetAngleFade(std::cos(start) - 0.01f, start, start) == 0.0f);
	}

	TEST_CASE("Mip chain goes down to one pixel")
	{
		DecalImage image;
		image.width = 8;
		image.height = 2;
		image.pixels.assign(16, Pixel(10, 20, 30, 255));

		const std::vector<DecalImage> levels = Decals::CreateMipChain(image);

		REQUIRE(levels.size() == 4);
		CHECK(levels[1].width == 4);
		CHECK(levels[1].height == 1);
		CHECK(levels[3].width == 1);
		CHECK(levels[3].height == 1);
		CHECK(levels[3].pixels == std::vector<std::uint32_t>{ Pixel(10, 20, 30, 255) });
	}

	TEST_CASE("Invisible pixels don't change the color of a smaller level")
	{
		DecalImage image;
		image.width = 2;
		image.height = 2;
		image.pixels = { Pixel(200, 100, 50, 255), Pixel(0, 0, 0, 0), Pixel(0, 0, 0, 0), Pixel(200, 100, 50, 255) };

		const std::vector<DecalImage> levels = Decals::CreateMipChain(image);

		REQUIRE(levels.size() == 2);
		CHECK(levels[1].pixels.front() == Pixel(200, 100, 50, 128));
	}

	TEST_CASE("An image of another size than its pixels throws")
	{
		DecalImage image;
		image.width = 2;
		image.height = 2;
		image.pixels.assign(3, 0);

		CHECK_THROWS(Decals::CreateMipChain(image));
		CHECK_THROWS(Decals::CreateMipChain(DecalImage{}));
	}
}
