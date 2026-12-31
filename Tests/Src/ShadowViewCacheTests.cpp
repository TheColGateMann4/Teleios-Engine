// which shadow maps are drawn again
#include "Scene/Systems/ShadowViewCache.h"

#include <doctest/doctest.h>

namespace
{
	// looks along +Z at the strip of the given X, from 0 to 10 far
	ShadowView CreateView(unsigned int slot, float left, float right)
	{
		ShadowView view;
		view.cameraIndex = SceneLimits::maxCameras + slot;
		view.view = DirectX::XMMatrixIdentity();
		view.projection = DirectX::XMMatrixOrthographicOffCenterLH(left, right, -5.0f, 5.0f, 0.0f, 10.0f);
		view.frustum.Update(view.view * view.projection);

		return view;
	}

	BoundingBox BoxAt(float x)
	{
		return { { x - 0.5f, -0.5f, 4.5f }, { x + 0.5f, 0.5f, 5.5f } };
	}

	// two views next to each other, and one caster in each of them
	struct Fixture
	{
		ShadowViewCache cache;
		std::vector<ShadowView> views = { CreateView(0, -10.0f, 0.0f), CreateView(1, 0.0f, 10.0f) };
		std::vector<BoundingBox> bounds = { BoxAt(-5.0f), BoxAt(5.0f) };
		std::vector<std::uint64_t> revisions;

		Fixture()
		{
			Update({ 0, 1 }, { 0, 1 });
		}

		// which views have to be drawn again
		std::vector<bool> Update(const std::vector<unsigned int>& changed, const std::vector<unsigned int>& casters)
		{
			cache.Update(views, bounds, changed, casters);

			std::vector<bool> outdated;
			revisions.resize(SceneLimits::shadowCameraSlots, 0);

			for (const ShadowView& view : views)
			{
				std::uint64_t& last = revisions[view.cameraIndex - SceneLimits::maxCameras];

				outdated.push_back(view.revision != last);
				last = view.revision;
			}

			return outdated;
		}
	};
}

TEST_SUITE("ShadowViewCache")
{
	TEST_CASE("Without changes nothing is drawn again")
	{
		Fixture fixture;

		CHECK(fixture.Update({}, {}) == std::vector<bool>{ false, false });
	}

	TEST_CASE("A caster which moves or changes its pose redraws only the views which see it")
	{
		Fixture fixture;

		fixture.bounds[0] = BoxAt(-4.0f);
		CHECK(fixture.Update({ 0 }, { 0 }) == std::vector<bool>{ true, false });

		// a new pose of a skin keeps its box
		CHECK(fixture.Update({}, { 1 }) == std::vector<bool>{ false, true });
	}

	TEST_CASE("A caster which leaves a view redraws it, as the one it enters")
	{
		Fixture fixture;

		fixture.bounds[0] = BoxAt(5.0f);
		CHECK(fixture.Update({ 0 }, { 0 }) == std::vector<bool>{ true, true });

		fixture.bounds[0] = BoxAt(100.0f);
		CHECK(fixture.Update({ 0 }, { 0 }) == std::vector<bool>{ false, true });

		// it is out of both now
		fixture.bounds[0] = BoxAt(200.0f);
		CHECK(fixture.Update({ 0 }, { 0 }) == std::vector<bool>{ false, false });
	}

	TEST_CASE("Meshes which cast no shadow redraw nothing, but their visibility follows them")
	{
		Fixture fixture;

		fixture.bounds[0] = BoxAt(5.0f);
		CHECK(fixture.Update({ 0 }, {}) == std::vector<bool>{ false, false });

		const std::vector<std::uint8_t>& visibility = *fixture.cache.GetVisibility(SceneLimits::maxCameras + 1);
		CHECK(visibility[0] != 0);
	}

	TEST_CASE("A removed caster redraws the views which saw it, also when a new mesh takes its index")
	{
		Fixture fixture;

		// its box stays until the index is used again
		CHECK(fixture.Update({}, { 1 }) == std::vector<bool>{ false, true });

		// the next mesh casts no shadow and is somewhere else, only the removal counts
		fixture.bounds[0] = BoxAt(100.0f);
		CHECK(fixture.Update({ 0 }, { 0 }) == std::vector<bool>{ true, false });
	}

	// the allocator of scene indices drops unused ones at the end, so there are fewer boxes then
	TEST_CASE("A removed caster with the highest index redraws the views which saw it")
	{
		Fixture fixture;

		fixture.bounds.pop_back();
		CHECK(fixture.Update({}, { 1 }) == std::vector<bool>{ false, true });
		CHECK(fixture.cache.GetVisibility(SceneLimits::maxCameras + 1)->size() == 1);

		CHECK(fixture.Update({}, {}) == std::vector<bool>{ false, false });
	}

	TEST_CASE("Several casters at the end are removed at once")
	{
		Fixture fixture;

		// one in the second view, one outside of both
		fixture.bounds.push_back(BoxAt(3.0f));
		fixture.bounds.push_back(BoxAt(100.0f));
		fixture.Update({ 2, 3 }, { 2, 3 });

		fixture.bounds.resize(2);
		CHECK(fixture.Update({}, { 3, 2 }) == std::vector<bool>{ false, true });

		fixture.bounds.clear();
		CHECK(fixture.Update({}, { 0, 1 }) == std::vector<bool>{ true, true });
	}

	TEST_CASE("A new mesh takes the index of one which was removed at the end")
	{
		Fixture fixture;

		fixture.bounds.pop_back();
		fixture.Update({}, { 1 });

		// nothing of the removed one is left, only the new box counts
		fixture.bounds.push_back(BoxAt(-3.0f));
		CHECK(fixture.Update({ 1 }, { 1 }) == std::vector<bool>{ true, false });
		CHECK((*fixture.cache.GetVisibility(SceneLimits::maxCameras + 1))[1] == 0);

		// without a caster the entry which came back starts as not visible
		fixture.bounds.pop_back();
		fixture.Update({}, { 1 });
		fixture.bounds.push_back(BoxAt(100.0f));
		CHECK(fixture.Update({ 1 }, {}) == std::vector<bool>{ false, false });
		CHECK(fixture.Update({}, { 1 }) == std::vector<bool>{ false, false });
	}

	TEST_CASE("A new caster redraws the views which see it")
	{
		Fixture fixture;

		fixture.bounds.push_back(BoxAt(3.0f));
		CHECK(fixture.Update({ 2 }, { 2 }) == std::vector<bool>{ false, true });
	}

	TEST_CASE("A view which moves is drawn again")
	{
		Fixture fixture;

		fixture.views[0] = CreateView(0, -11.0f, -1.0f);
		CHECK(fixture.Update({}, {}) == std::vector<bool>{ true, false });
	}

	TEST_CASE("A view of another slot keeps its visibility when views before it come and go")
	{
		Fixture fixture;

		const ShadowView first = fixture.views[0];
		fixture.views.erase(fixture.views.begin());
		CHECK(fixture.Update({}, {}) == std::vector<bool>{ false });
		CHECK(fixture.cache.GetVisibility(first.cameraIndex) == nullptr);

		// casters were not watched for the slot which was away
		fixture.views.insert(fixture.views.begin(), first);
		CHECK(fixture.Update({}, {}) == std::vector<bool>{ true, false });
	}

	TEST_CASE("Camera slots of cameras have no shadow view")
	{
		const Fixture fixture;

		CHECK(fixture.cache.GetVisibility(0) == nullptr);
		CHECK(fixture.cache.GetVisibility(SceneLimits::viewModelCameraSlot) == nullptr);
	}
}
