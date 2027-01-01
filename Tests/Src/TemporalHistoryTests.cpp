// the CPU part of motion vectors and jitter
#include "Graphics/Upscaling/TemporalState.h"
#include "Scene/CameraHistory.h"
#include "Scene/SkinMatrixStorage.h"
#include "Scene/TransformHistory.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>

using namespace DirectX;

namespace
{
	float GetX(const XMMATRIX& matrix)
	{
		return XMVectorGetX(matrix.r[3]);
	}

	std::vector<unsigned int> Sorted(std::vector<unsigned int> values)
	{
		std::ranges::sort(values);

		return values;
	}

	// UV of a world space point
	XMFLOAT2 Project(XMVECTOR point, const XMMATRIX& viewProjection)
	{
		const XMVECTOR clip = XMVector4Transform(point, viewProjection);
		const float w = XMVectorGetW(clip);

		return { XMVectorGetX(clip) / w * 0.5f + 0.5f, XMVectorGetY(clip) / w * -0.5f + 0.5f };
	}

	XMFLOAT2 Reproject(XMVECTOR point, const XMMATRIX& viewProjection, const XMMATRIX& reprojection)
	{
		const XMVECTOR clip = XMVector4Transform(point, viewProjection);

		return Project(XMVectorScale(clip, 1.0f / XMVectorGetW(clip)), reprojection);
	}
}

TEST_SUITE("TemporalHistory")
{
	TEST_CASE("Transforms of the last frame follow what moves and stops")
	{
		std::vector<XMMATRIX> transforms = { XMMatrixTranslation(1.0f, 0.0f, 0.0f), XMMatrixTranslation(2.0f, 0.0f, 0.0f) };

		TransformHistory history;
		CHECK_FALSE(history.IsActive());
		CHECK(history.GetPrevious().empty());

		// activation in the middle of a run
		history.Reset(transforms);
		CHECK(history.IsActive());
		CHECK(Sorted(history.GetUploads()) == std::vector<unsigned int>{ 0, 1 });
		CHECK(GetX(history.GetPrevious()[1]) == 2.0f);
		CHECK(history.GetMoved() == std::vector<std::uint8_t>{ 0, 0 });

		const auto frame = [&](float x, bool moves)
			{
				history.BeginFrame(transforms);

				std::vector<unsigned int> changed;

				if (moves)
				{
					transforms[0] = XMMatrixTranslation(x, 0.0f, 0.0f);
					changed.push_back(0);
				}

				history.EndFrame(transforms, changed);
			};

		frame(5.0f, true);
		CHECK(history.GetMoved()[0] == 1);
		CHECK(history.GetMoved()[1] == 0);
		CHECK(GetX(history.GetPrevious()[0]) == 1.0f);
		CHECK(history.GetUploads().empty());

		// still moving, the upload is what it was last frame
		frame(7.0f, true);
		CHECK(history.GetMoved()[0] == 1);
		CHECK(GetX(history.GetPrevious()[0]) == 5.0f);
		CHECK(history.GetUploads() == std::vector<unsigned int>{ 0 });

		// stopped, the last position arrives
		frame(0.0f, false);
		CHECK(history.GetMoved()[0] == 0);
		CHECK(GetX(history.GetPrevious()[0]) == 7.0f);
		CHECK(history.GetUploads() == std::vector<unsigned int>{ 0 });

		frame(0.0f, false);
		CHECK(history.GetUploads().empty());

		frame(9.0f, true);
		CHECK(history.GetMoved()[0] == 1);
		CHECK(GetX(history.GetPrevious()[0]) == 7.0f);

		// a change which changes nothing, such as a new bounding box
		frame(9.0f, true);
		CHECK(history.GetMoved()[0] == 0);

		history.Reset(transforms);
		CHECK(GetX(history.GetPrevious()[0]) == 9.0f);
		CHECK(history.GetMoved()[0] == 0);

		history.Clear();
		CHECK_FALSE(history.IsActive());
		CHECK(history.GetPrevious().empty());
		CHECK(history.GetUploads().empty());
	}

	TEST_CASE("New meshes have no motion, also on reused indices")
	{
		std::vector<XMMATRIX> transforms = { XMMatrixTranslation(1.0f, 0.0f, 0.0f) };

		TransformHistory history;
		history.Reset(transforms);

		history.BeginFrame(transforms);
		transforms.push_back(XMMatrixTranslation(3.0f, 0.0f, 0.0f));
		history.EndFrame(transforms, std::vector<unsigned int>{ 1 });

		CHECK(history.GetMoved()[1] == 0);
		CHECK(GetX(history.GetPrevious()[1]) == 3.0f);
		CHECK(history.GetUploads() == std::vector<unsigned int>{ 1 });

		history.Release(1);
		history.BeginFrame(transforms);
		transforms[1] = XMMatrixTranslation(20.0f, 0.0f, 0.0f);
		history.EndFrame(transforms, std::vector<unsigned int>{ 1 });

		CHECK(history.GetMoved()[1] == 0);
		CHECK(GetX(history.GetPrevious()[1]) == 20.0f);
		CHECK(history.GetUploads() == std::vector<unsigned int>{ 1 });

		// what moves without its transform
		history.BeginFrame(transforms);
		history.MarkMoved(0);
		history.MarkMoved(5);
		history.EndFrame(transforms, {});

		CHECK(history.GetMoved() == std::vector<std::uint8_t>{ 1, 0 });

		history.BeginFrame(transforms);
		CHECK(history.GetMoved() == std::vector<std::uint8_t>{ 0, 0 });
	}

	TEST_CASE("Objects which moved can be removed from the end")
	{
		std::vector<XMMATRIX> transforms(3, XMMatrixTranslation(1.0f, 0.0f, 0.0f));

		TransformHistory history;
		history.Reset(transforms);

		history.BeginFrame(transforms);
		transforms.assign(3, XMMatrixTranslation(2.0f, 0.0f, 0.0f));
		history.EndFrame(transforms, std::vector<unsigned int>{ 0, 1, 2 });
		CHECK(history.GetMoved() == std::vector<std::uint8_t>{ 1, 1, 1 });

		history.Release(1);
		history.Release(2);

		// as in Scene::Update, where the transforms get shorter between the two
		history.BeginFrame(transforms);
		transforms.resize(1);
		history.EndFrame(transforms, {});

		// nothing beyond the end is uploaded
		CHECK(history.GetUploads() == std::vector<unsigned int>{ 0 });
		CHECK(history.GetPrevious().size() == 1);

		// a new object on such an index has no motion
		history.BeginFrame(transforms);
		transforms.push_back(XMMatrixTranslation(9.0f, 0.0f, 0.0f));
		history.EndFrame(transforms, std::vector<unsigned int>{ 1 });
		CHECK(history.GetMoved()[1] == 0);
		CHECK(GetX(history.GetPrevious()[1]) == 9.0f);
		CHECK(history.GetUploads() == std::vector<unsigned int>{ 1 });
	}

	TEST_CASE("Skin matrices of the last frame keep the offsets of the current ones")
	{
		const std::vector<XMMATRIX> first(2, XMMatrixTranslation(1.0f, 0.0f, 0.0f));
		const std::vector<XMMATRIX> second(2, XMMatrixTranslation(2.0f, 0.0f, 0.0f));
		const std::vector<XMMATRIX> longer(5, XMMatrixTranslation(3.0f, 0.0f, 0.0f));

		SkinMatrixStorage skins;
		skins.Set(0, first, 2, 1);
		CHECK(skins.GetPreviousMatrices().empty());

		skins.ResetHistory();
		REQUIRE(skins.GetPreviousMatrices().size() == 2);
		CHECK(GetX(skins.GetPreviousMatrices()[0]) == 1.0f);
		CHECK(skins.GetChangedPreviousMatrices().size() == 1);
		skins.ClearChanges();

		const auto offset = [&](unsigned int sceneIndex) { return skins.GetOffsets()[sceneIndex]; };

		// a new pose
		skins.BeginHistoryFrame();
		skins.Set(0, second, 2, 2);
		CHECK(GetX(skins.GetPreviousMatrices()[offset(0)]) == 1.0f);
		CHECK(GetX(skins.GetMatrices()[offset(0)]) == 2.0f);
		CHECK(skins.GetChangedPreviousMatrices().empty());
		skins.ClearChanges();

		// stopped
		skins.BeginHistoryFrame();
		CHECK(GetX(skins.GetPreviousMatrices()[offset(0)]) == 2.0f);
		CHECK(skins.GetChangedPreviousMatrices().size() == 1);
		skins.ClearChanges();

		// another count moves the range, which then has no motion
		skins.BeginHistoryFrame();
		skins.Set(0, longer, 5, 3);
		for (unsigned int i = 0; i < 5; i++)
			CHECK(GetX(skins.GetPreviousMatrices()[offset(0) + i]) == 3.0f);
		CHECK(skins.GetChangedPreviousMatrices().size() == 1);
		skins.ClearChanges();

		// the range of a released skin goes to another one, without motion
		skins.Set(0, second, 2, 4);
		skins.Release(0);
		skins.BeginHistoryFrame();
		skins.Set(1, first, 2, 1);
		CHECK(GetX(skins.GetPreviousMatrices()[offset(1)]) == 1.0f);

		// a range at the end which is freed while it is unsettled
		skins.Set(1, second, 2, 2);
		skins.Release(1);
		skins.Set(2, {}, 1, 1); // identities
		skins.BeginHistoryFrame();

		skins.ClearHistory();
		CHECK(skins.GetPreviousMatrices().empty());
		CHECK(skins.GetChangedPreviousMatrices().empty());
	}

	TEST_CASE("Jitter moves the picture by exactly its pixels")
	{
		constexpr unsigned int width = 1280;
		constexpr unsigned int height = 720;

		const XMMATRIX view = XMMatrixLookAtLH(XMVectorSet(1.0f, 2.0f, -5.0f, 1.0f), XMVectorZero(), g_XMIdentityR1);
		const XMMATRIX projection = XMMatrixPerspectiveFovLH(1.2f, 16.0f / 9.0f, 0.1f, 400.0f);
		const XMFLOAT2 jitter = { 0.375f, -0.25f };
		const XMMATRIX jittered = OffsetProjection(projection, GetJitterOffset(jitter, width, height));

		for (const float z : { 0.0f, 3.0f, 100.0f })
		{
			const XMVECTOR point = XMVectorSet(0.5f, -0.5f, z, 1.0f);
			const XMFLOAT2 before = Project(point, view * projection);
			const XMFLOAT2 after = Project(point, view * jittered);

			CHECK((after.x - before.x) * width == doctest::Approx(jitter.x).epsilon(0.001));
			CHECK((after.y - before.y) * height == doctest::Approx(jitter.y).epsilon(0.001));
		}

		// no jitter is the projection itself
		const XMMATRIX same = OffsetProjection(projection, GetJitterOffset({}, width, height));
		CHECK(std::memcmp(&same, &projection, sizeof(XMMATRIX)) == 0);
	}

	TEST_CASE("Reprojection gives the position of the last frame, also far from the origin")
	{
		const XMMATRIX projection = XMMatrixPerspectiveFovLH(1.2f, 16.0f / 9.0f, 0.1f, 400.0f);
		const XMVECTOR base = XMVectorSet(5000.0f, 0.0f, 5000.0f, 0.0f);

		const auto getView = [&](float x, float turn)
			{
				const XMVECTOR position = XMVectorAdd(base, XMVectorSet(x, 2.0f, -5.0f, 1.0f));

				return XMMatrixLookToLH(position, XMVectorSet(turn, 0.0f, 1.0f, 0.0f), g_XMIdentityR1);
			};

		const XMMATRIX lastView = getView(0.0f, 0.0f);
		const XMMATRIX view = getView(0.3f, 0.05f);

		CameraHistory history;

		// the first frame has no motion
		CameraMotion motion = history.Update(lastView, projection, projection, false);
		CHECK(XMVector4Equal(motion.reprojection.r[0], g_XMIdentityR0));
		CHECK(XMVector4Equal(motion.reprojection.r[3], g_XMIdentityR3));

		motion = history.Update(view, projection, projection, false);

		for (const float z : { 2.0f, 30.0f, 300.0f })
		{
			const XMVECTOR point = XMVectorAdd(base, XMVectorSet(1.0f, 1.0f, z, 1.0f));
			const XMFLOAT2 expected = Project(point, lastView * projection);
			const XMFLOAT2 result = Reproject(point, motion.viewProjection, motion.reprojection);

			CHECK(result.x == doctest::Approx(expected.x).epsilon(0.002));
			CHECK(result.y == doctest::Approx(expected.y).epsilon(0.002));
		}

		// the sky only turns with the camera
		{
			const XMVECTOR direction = XMVectorSet(0.1f, 0.2f, 1.0f, 0.0f);
			const XMFLOAT2 expected = Project(direction, lastView * projection);
			const XMVECTOR clip = XMVector4Transform(direction, view * projection);
			const XMFLOAT2 result = Project(XMVectorScale(clip, 1.0f / XMVectorGetW(clip)), motion.skyReprojection);

			CHECK(result.x == doctest::Approx(expected.x).epsilon(0.001));
			CHECK(result.y == doctest::Approx(expected.y).epsilon(0.001));
		}

		// a camera which stands still, and a cut
		motion = history.Update(view, projection, projection, false);
		CHECK(XMVector4Equal(motion.reprojection.r[0], g_XMIdentityR0));

		motion = history.Update(lastView, projection, projection, true);
		CHECK(XMVector4Equal(motion.skyReprojection.r[2], g_XMIdentityR2));
		CHECK(std::memcmp(&motion.viewProjection, &motion.previousViewProjection, sizeof(XMMATRIX)) == 0);
	}
}
