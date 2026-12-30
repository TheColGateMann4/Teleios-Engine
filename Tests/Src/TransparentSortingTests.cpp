// order in which transparent instances are drawn
#include "Graphics/RenderGraph/TransparentSorting.h"

#include <doctest/doctest.h>

#include <initializer_list>

namespace
{
	using TransparentSorting::Instance;
	using TransparentSorting::Run;

	std::vector<Run> Sort(std::vector<Instance>& instances)
	{
		std::vector<Run> runs;
		TransparentSorting::Sort(instances, runs);

		return runs;
	}

	void CheckSceneIndices(const std::vector<Instance>& instances, std::initializer_list<unsigned int> expected)
	{
		REQUIRE(instances.size() == expected.size());

		size_t i = 0;

		for (const unsigned int sceneIndex : expected)
			CHECK(instances[i++].sceneIndex == sceneIndex);
	}

	void CheckRun(const Run& run, unsigned int jobIndex, unsigned int first, unsigned int count)
	{
		CHECK(run.jobIndex == jobIndex);
		CHECK(run.first == first);
		CHECK(run.count == count);
	}
}

TEST_SUITE("TransparentSorting")
{
	TEST_CASE("Instances are ordered far to near")
	{
		std::vector<Instance> instances = { { 1.0f, 0, 0 }, { 9.0f, 1, 0 }, { 4.0f, 2, 0 } };

		Sort(instances);

		CheckSceneIndices(instances, { 1, 2, 0 });
	}

	TEST_CASE("Equal distances are ordered by scene index, then by job")
	{
		std::vector<Instance> instances = { { 2.0f, 7, 1 }, { 2.0f, 3, 1 }, { 2.0f, 7, 0 }, { 2.0f, 5, 0 } };

		Sort(instances);

		CheckSceneIndices(instances, { 3, 5, 7, 7 });
		CHECK(instances[2].jobIndex == 0);
		CHECK(instances[3].jobIndex == 1);
	}

	TEST_CASE("Neighbours of one job are one run")
	{
		std::vector<Instance> instances = { { 3.0f, 0, 2 }, { 5.0f, 1, 2 }, { 4.0f, 2, 2 }, { 1.0f, 3, 0 }, { 2.0f, 4, 0 } };

		const std::vector<Run> runs = Sort(instances);

		REQUIRE(runs.size() == 2);
		CheckRun(runs[0], 2, 0, 3);
		CheckRun(runs[1], 0, 3, 2);
	}

	TEST_CASE("Instances are not merged across another job")
	{
		std::vector<Instance> instances = { { 3.0f, 0, 0 }, { 2.0f, 1, 1 }, { 1.0f, 2, 0 } };

		const std::vector<Run> runs = Sort(instances);

		REQUIRE(runs.size() == 3);
		CheckRun(runs[0], 0, 0, 1);
		CheckRun(runs[1], 1, 1, 1);
		CheckRun(runs[2], 0, 2, 1);
	}

	TEST_CASE("No instances give no runs")
	{
		std::vector<Instance> instances;
		std::vector<Run> runs = { { 0, 0, 1 } };

		TransparentSorting::Sort(instances, runs);

		CHECK(runs.empty());
	}
}
