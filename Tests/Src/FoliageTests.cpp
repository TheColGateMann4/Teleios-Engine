// scattering, culling and thinning of foliage
#include "Scene/Foliage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>

namespace
{
	std::vector<FoliageKind> Kinds(size_t count = 1)
	{
		FoliageKind kind;
		kind.vertices = Foliage::CreateGrassTuft(3, 0.4f, 0.04f, 0.1f);

		return std::vector<FoliageKind>(count, kind);
	}

	FoliageScatterSettings Settings()
	{
		FoliageScatterSettings settings;
		settings.areaMin = { -20.0f, 0.0f };
		settings.areaMax = { 20.0f, 30.0f };
		settings.density = 4.0f;
		settings.cellSize = 8.0f;

		return settings;
	}

	bool IsSame(const FoliageField& first, const FoliageField& second)
	{
		return first.instances.size() == second.instances.size()
			&& std::memcmp(first.instances.data(), second.instances.data(), first.instances.size() * sizeof(FoliageInstance)) == 0;
	}

	// sees everything between the given X
	Frustum CreateFrustum(float left, float right)
	{
		Frustum frustum;
		frustum.Update(DirectX::XMMatrixOrthographicOffCenterLH(left, right, -10.0f, 10.0f, -100.0f, 100.0f));

		return frustum;
	}
}

TEST_SUITE("Foliage")
{
	TEST_CASE("The same seed gives the same field inside the area")
	{
		const FoliageScatterSettings settings = Settings();
		const FoliageField field = Foliage::Scatter(settings, Kinds());

		CHECK(IsSame(field, Foliage::Scatter(settings, Kinds())));

		FoliageScatterSettings other = settings;
		other.seed = 2;

		CHECK_FALSE(IsSame(field, Foliage::Scatter(other, Kinds())));

		// 40 x 30 m at 4 per square meter
		CHECK(field.instances.size() == 4800);

		for (const FoliageInstance& instance : field.instances)
		{
			CHECK((instance.position.x >= -20.0f && instance.position.x < 20.0f));
			CHECK((instance.position.z >= 0.0f && instance.position.z < 30.0f));
			CHECK((instance.scale >= 0.7f && instance.scale <= 1.3f));
			CHECK((instance.rank > 0.0f && instance.rank < 1.0f));
		}
	}

	TEST_CASE("The surface gives the height and refuses places")
	{
		const auto surface = [](float x, float z)
			{
				FoliageSurface ground;
				ground.height = x * 0.5f;
				ground.allowed = z < 15.0f;
				ground.normal.y = x < 0.0f ? 1.0f : 0.5f;

				return ground;
			};

		FoliageScatterSettings settings = Settings();
		settings.minNormalY = 0.8f;

		const FoliageField field = Foliage::Scatter(settings, Kinds(), surface);

		CHECK(field.instances.size() == doctest::Approx(1200).epsilon(0.05));

		for (const FoliageInstance& instance : field.instances)
		{
			CHECK(instance.position.y == instance.position.x * 0.5f);
			CHECK((instance.position.x < 0.0f && instance.position.z < 15.0f));
		}
	}

	TEST_CASE("Cells hold all copies, each in one cell of its kind")
	{
		std::vector<FoliageKind> kinds = Kinds(2);
		kinds[1].weight = 3.0f;

		const FoliageField field = Foliage::Scatter(Settings(), kinds);

		std::uint32_t next = 0;
		std::uint32_t second = 0;

		for (const FoliageCell& cell : field.cells)
		{
			CHECK(cell.firstInstance == next);
			next += cell.instanceCount;
			second += cell.kind == 1 ? cell.instanceCount : 0;

			for (std::uint32_t i = 0; i < cell.instanceCount; i++)
			{
				const FoliageInstance& instance = field.instances[cell.firstInstance + i];

				CHECK(instance.rank == doctest::Approx((float(i) + 0.5f) / float(cell.instanceCount)));
				CHECK((instance.position.x >= cell.bounds.min.x && instance.position.x <= cell.bounds.max.x));
				CHECK((instance.position.z >= cell.bounds.min.z && instance.position.z <= cell.bounds.max.z));
			}
		}

		CHECK(next == field.instances.size());
		CHECK(second == doctest::Approx(field.instances.size() * 0.75).epsilon(0.05));
	}

	TEST_CASE("Thinning with distance")
	{
		FoliageSettings settings;
		settings.fullDensityDistance = 10.0f;
		settings.endDistance = 50.0f;
		settings.endDensity = 0.2f;

		CHECK(Foliage::GetDensity(settings, 0.0f) == 1.0f);
		CHECK(Foliage::GetDensity(settings, 10.0f) == 1.0f);
		CHECK(Foliage::GetDensity(settings, 30.0f) == doctest::Approx(0.6f));
		CHECK(Foliage::GetDensity(settings, 49.999f) == doctest::Approx(0.2f).epsilon(0.001));
		CHECK(Foliage::GetDensity(settings, 50.0f) == 0.0f);

		CHECK(Foliage::GetDrawnCount(100, 1.0f) == 100);
		CHECK(Foliage::GetDrawnCount(100, 0.95f) == 100);
		CHECK(Foliage::GetDrawnCount(100, 0.5f) == 55); // with the ones which are shrinking
		CHECK(Foliage::GetDrawnCount(100, 0.0f) == 0);
		CHECK(Foliage::GetDrawnCount(0, 1.0f) == 0);
	}

	TEST_CASE("Draws of the visible cells")
	{
		const FoliageField field = Foliage::Scatter(Settings(), Kinds());

		FoliageSettings settings;
		settings.fullDensityDistance = 1000.0f;
		settings.endDistance = 2000.0f;

		std::vector<Foliage::Draw> draws;
		Foliage::GetDraws(field, settings, CreateFrustum(-100.0f, 100.0f), { 0.0f, 0.0f, 0.0f }, draws);

		// whole cells next to each other make one draw
		REQUIRE(draws.size() == 1);
		CHECK(draws[0].instanceCount == field.instances.size());

		draws.clear();
		Foliage::GetDraws(field, settings, CreateFrustum(10.0f, 100.0f), { 0.0f, 0.0f, 0.0f }, draws);

		std::uint32_t count = 0;

		for (const Foliage::Draw& draw : draws)
			count += draw.instanceCount;

		CHECK(count > 0);
		CHECK(count < field.instances.size() / 2);

		// thinned by distance, then nothing
		settings.fullDensityDistance = 5.0f;
		settings.endDistance = 20.0f;
		settings.endDensity = 0.1f;

		draws.clear();
		Foliage::GetDraws(field, settings, CreateFrustum(-100.0f, 100.0f), { 0.0f, 0.0f, 0.0f }, draws);

		count = 0;

		for (const Foliage::Draw& draw : draws)
			count += draw.instanceCount;

		CHECK(count > 0);
		CHECK(count < field.instances.size() * 2 / 3);

		draws.clear();
		Foliage::GetDraws(field, settings, CreateFrustum(-100.0f, 100.0f), { 0.0f, 0.0f, -100.0f }, draws);

		CHECK(draws.empty());
	}
}
