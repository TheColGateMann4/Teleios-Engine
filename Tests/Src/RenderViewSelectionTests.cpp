// which cameras with a render texture are drawn in a frame
#include "Scene/Systems/RenderViewSelection.h"

#include <doctest/doctest.h>

#include <algorithm>

namespace
{
	using RenderViewSelection::Candidate;

	// selects for a number of frames and notes when each candidate was drawn
	std::vector<std::vector<std::uint64_t>> Run(std::vector<Candidate> candidates, std::uint64_t frames, size_t maxViews)
	{
		std::vector<std::vector<std::uint64_t>> drawn(candidates.size());

		for (std::uint64_t frame = 1; frame <= frames; frame++)
		{
			const std::vector<size_t> selected = RenderViewSelection::Select(candidates, frame, maxViews);

			CHECK(selected.size() <= maxViews);

			for (size_t place = 0; place < selected.size(); place++)
			{
				candidates.at(selected[place]).lastUpdate = frame;
				candidates.at(selected[place]).lastPlace = place;
				drawn.at(selected[place]).push_back(frame);
			}
		}

		return drawn;
	}
}

TEST_SUITE("RenderViews")
{
	TEST_CASE("Nothing to choose from")
	{
		CHECK(RenderViewSelection::Select({}, 1, 4).empty());
		CHECK(RenderViewSelection::Select({ { 1, 1, std::nullopt } }, 1, 0).empty());
	}

	TEST_CASE("A camera is drawn in the intervals it asked for")
	{
		const auto drawn = Run({ { 1, 1, std::nullopt }, { 2, 3, std::nullopt }, { 3, 0, std::nullopt } }, 7, 4);

		CHECK(drawn[0] == std::vector<std::uint64_t>{ 1, 2, 3, 4, 5, 6, 7 });
		CHECK(drawn[1] == std::vector<std::uint64_t>{ 1, 4, 7 });
		CHECK(drawn[2] == drawn[0]); // 0 counts as 1
	}

	TEST_CASE("More cameras than views take turns")
	{
		std::vector<Candidate> candidates;

		for (std::uint64_t id = 0; id < 6; id++)
			candidates.push_back({ id, 1, std::nullopt });

		const auto drawn = Run(candidates, 30, 4);

		// four views in 30 frames, shared equally by six cameras
		for (const auto& frames : drawn)
		{
			CHECK(frames.size() == 20);

			for (size_t i = 1; i < frames.size(); i++)
				CHECK(frames[i] - frames[i - 1] <= 2);
		}
	}

	TEST_CASE("Cameras which were never drawn come first")
	{
		const std::vector<Candidate> candidates = { { 1, 1, 8 }, { 2, 1, std::nullopt }, { 3, 1, 5 } };

		CHECK(RenderViewSelection::Select(candidates, 10, 2) == std::vector<size_t>{ 1, 2 });
	}

	TEST_CASE("A rare camera is not starved by frequent ones")
	{
		std::vector<Candidate> candidates = { { 1, 1, std::nullopt }, { 2, 1, std::nullopt }, { 3, 10, std::nullopt } };

		const auto drawn = Run(candidates, 40, 2);

		CHECK(drawn[2].size() >= 3);
	}
}
