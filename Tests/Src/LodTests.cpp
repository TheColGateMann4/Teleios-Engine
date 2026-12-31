// which level of detail objects show
#include "Scene/Systems/LodSelection.h"

#include <doctest/doctest.h>

namespace
{
	const std::vector<float> sizes = { 0.5f, 0.2f, 0.05f };

	std::vector<LodLevel> Levels()
	{
		return { { 0.5f, { 0 } }, { 0.2f, { 1 } }, { 0.05f, { 2 } } };
	}

	unsigned int Select(float size, std::optional<unsigned int> current = std::nullopt)
	{
		return LevelOfDetail::SelectLevel(sizes, size, current);
	}

	// a cube of side 2 at the given distance from the origin
	void Place(LodSelection& selection, unsigned int sceneIndex, float distance, float scale = 1.0f)
	{
		selection.SetBounds(sceneIndex, { { -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f } },
			DirectX::XMMatrixScaling(scale, scale, scale) * DirectX::XMMatrixTranslation(0.0f, 0.0f, distance));
	}

	std::vector<unsigned int> Update(LodSelection& selection, float projectionScale = 1.0f)
	{
		std::vector<unsigned int> casters;
		selection.Update({ {}, projectionScale }, casters);

		return casters;
	}
}

TEST_SUITE("LevelOfDetail")
{
	TEST_CASE("Borders belong to the finer level, below the last one is culled")
	{
		CHECK(Select(2.0f) == 0);
		CHECK(Select(0.5f) == 0);
		CHECK(Select(0.49f) == 1);
		CHECK(Select(0.2f) == 1);
		CHECK(Select(0.05f) == 2);
		CHECK(Select(0.049f) == 3);
		CHECK(LevelOfDetail::SelectLevel(std::vector<float>{ 0.1f }, 0.05f, std::nullopt) == 1);
	}

	TEST_CASE("Sizes near a border keep their level")
	{
		// 5 % to each side of 0.5
		CHECK(Select(0.48f, 0) == 0);
		CHECK(Select(0.47f, 0) == 1);
		CHECK(Select(0.52f, 1) == 1);
		CHECK(Select(0.53f, 1) == 0);

		// culled objects come back a bit later
		CHECK(Select(0.051f, 3) == 3);
		CHECK(Select(0.053f, 3) == 2);
		CHECK(Select(0.048f, 2) == 2);
		CHECK(Select(0.047f, 2) == 3);

		// jumps over several levels
		CHECK(Select(1.0f, 3) == 0);
		CHECK(Select(0.0f, 0) == 3);
		CHECK(Select(0.49f, 3) == 1);
	}

	TEST_CASE("Field of view counts")
	{
		const float narrow = 4.0f;

		CHECK(LevelOfDetail::GetScreenSize(1.0f, 10.0f, 1.0f) == doctest::Approx(0.1f));
		CHECK(LevelOfDetail::GetScreenSize(1.0f, 10.0f, narrow) == doctest::Approx(0.4f));
		CHECK(Select(LevelOfDetail::GetScreenSize(1.0f, 10.0f, narrow)) == 1);
		CHECK(Select(LevelOfDetail::GetScreenSize(1.0f, 10.0f, 1.0f)) == 2);
	}

	TEST_CASE("Meshes get the bits of their levels")
	{
		const std::vector<LodLevel> levels = { { 0.5f, { 0, 1 } }, { 0.1f, { 1, 2 } } };

		CHECK(LevelOfDetail::GetMeshLevelMasks(levels, 3) == std::vector<std::uint8_t>{ 1, 3, 2 });
		CHECK_THROWS(LevelOfDetail::GetMeshLevelMasks(levels, 2));
		CHECK_THROWS(LevelOfDetail::GetMeshLevelMasks(levels, 4));
		CHECK_THROWS(LevelOfDetail::GetMeshLevelMasks(std::vector<LodLevel>{}, 0));
		CHECK_THROWS(LevelOfDetail::GetMeshLevelMasks(std::vector<LodLevel>{ { 0.1f, { 0 } }, { 0.1f, { 0 } } }, 1));
		CHECK_THROWS(LevelOfDetail::GetMeshLevelMasks(std::vector<LodLevel>(9, { 0.1f, { 0 } }), 1));
	}

	TEST_CASE("Selection follows objects and camera")
	{
		LodSelection selection;
		selection.Add(3, Levels(), true);
		selection.Add(1, Levels(), false);

		// radius sqrt(3), so sizes of about 0.87 and 0.087
		Place(selection, 3, 2.0f);
		Place(selection, 1, 20.0f);

		CHECK(Update(selection) == std::vector<unsigned int>{ 3 });
		CHECK(selection.GetLevel(3) == 0);
		CHECK(selection.GetLevel(1) == 2);
		CHECK(selection.GetLevelBits()[3] == 1);
		CHECK(selection.GetLevelBits()[1] == 4);

		// nothing changed
		CHECK(Update(selection).empty());

		// only the moved one, only casters are reported
		Place(selection, 3, 5.0f);
		Place(selection, 1, 1000.0f);

		CHECK(Update(selection) == std::vector<unsigned int>{ 3 });
		CHECK(selection.GetLevel(3) == 1);
		CHECK(selection.GetLevel(1) == 3);
		CHECK(selection.GetLevelBits()[1] == 0);

		// a narrower field of view makes them larger
		CHECK(Update(selection, 4.0f) == std::vector<unsigned int>{ 3 });
		CHECK(selection.GetLevel(3) == 0);
		CHECK(selection.GetLevel(1) == 3);

		// scale counts
		Place(selection, 1, 1000.0f, 50.0f);
		Update(selection, 4.0f);

		CHECK(selection.GetLevel(1) == 1);
	}

	TEST_CASE("Removed objects, also the newest one, and reused indices")
	{
		LodSelection selection;

		for (unsigned int i = 0; i < 3; i++)
		{
			selection.Add(i, Levels(), true);
			Place(selection, i, 2.0f);
		}

		Update(selection);

		selection.Remove(2);
		selection.Remove(0);
		selection.Remove(7); // unknown

		CHECK(selection.GetCount() == 1);
		CHECK_FALSE(selection.GetLevel(2).has_value());
		CHECK(selection.GetLevel(1) == 0);
		CHECK(Update(selection, 0.3f) == std::vector<unsigned int>{ 1 });

		// bounds of one which was removed before the update
		selection.Add(2, Levels(), true);
		Place(selection, 2, 2.0f);
		selection.Remove(2);

		CHECK(Update(selection, 0.3f).empty());

		selection.Add(0, Levels(), true);
		Place(selection, 0, 2.0f);

		CHECK(Update(selection, 0.3f) == std::vector<unsigned int>{ 0 });
		CHECK(selection.GetLevel(0) == 1);
	}
}
