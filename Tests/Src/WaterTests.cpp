// which water surfaces are drawn, and their order
#include "Scene/Water.h"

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

	Water::Surface Surface(float x, size_t index, float size = 2.0f)
	{
		Water::Surface surface;
		REQUIRE(Water::MakeSurface(DirectX::XMMatrixTranslation(x, 0.0f, 0.0f), { size, size }, index, surface));

		return surface;
	}
}

TEST_SUITE("Water")
{
	TEST_CASE("A surface without an area is refused")
	{
		Water::Surface surface;

		CHECK_FALSE(Water::MakeSurface(DirectX::XMMatrixIdentity(), { 0.0f, 1.0f }, 0, surface));
		CHECK_FALSE(Water::MakeSurface(DirectX::XMMatrixIdentity(), { 1.0f, -1.0f }, 0, surface));
	}

	TEST_CASE("The bounds follow the turn around Y, not the scale")
	{
		Water::Surface surface;
		REQUIRE(Water::MakeSurface(DirectX::XMMatrixScaling(5.0f, 5.0f, 5.0f) * DirectX::XMMatrixRotationY(DirectX::XM_PIDIV2) * DirectX::XMMatrixTranslation(1.0f, 2.0f, 3.0f), { 8.0f, 2.0f }, 0, surface));

		const BoundingBox bounds = Water::GetBounds(surface);

		CHECK(bounds.min.x == doctest::Approx(0.0f));
		CHECK(bounds.max.x == doctest::Approx(2.0f));
		CHECK(bounds.min.z == doctest::Approx(-1.0f));
		CHECK(bounds.max.z == doctest::Approx(7.0f));
		CHECK(bounds.min.y < 2.0f);
		CHECK(bounds.max.y > 2.0f);
	}

	TEST_CASE("Surfaces outside of the frustum are dropped, the others sorted from far to near")
	{
		std::vector<Water::Surface> surfaces = { Surface(0.0f, 0), Surface(30.0f, 1), Surface(-4.0f, 2), Surface(3.0f, 3) };

		Water::Select(surfaces, CreateFrustum(-8.0f, 8.0f), { 0.0f, 1.0f, 0.0f });

		REQUIRE(surfaces.size() == 3);
		CHECK(surfaces[0].index == 2);
		CHECK(surfaces[1].index == 3);
		CHECK(surfaces[2].index == 0);
	}

	TEST_CASE("The distance is that to the closest point, not to the center")
	{
		std::vector<Water::Surface> surfaces = { Surface(3.0f, 0), Surface(8.0f, 1, 15.0f) };

		Water::Select(surfaces, CreateFrustum(-20.0f, 20.0f), { 0.0f, 0.0f, 0.0f });

		// the large one reaches to 0.5
		REQUIRE(surfaces.size() == 2);
		CHECK(surfaces[0].index == 0);
		CHECK(surfaces[1].index == 1);
	}
}
