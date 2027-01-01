// lines and shapes for debugging: what is kept and for how long. Drawing them needs a GPU
#include "TestApplication.h"

#include "Scene/DebugDraw.h"

#include <doctest/doctest.h>

#include <chrono>
#include <vector>

namespace
{
	using DirectX::XMFLOAT3;

	size_t CountLines(const DebugDraw& debugDraw, DebugDepth depth = DebugDepth::Tested)
	{
		return debugDraw.GetVertices(depth).size() / 2;
	}

	DebugDraw::TimePoint At(double seconds)
	{
		return DebugDraw::TimePoint(std::chrono::duration_cast<DebugDraw::TimePoint::duration>(std::chrono::duration<double>(seconds)));
	}

	bool IsAt(const DebugVertex& vertex, XMFLOAT3 position)
	{
		return vertex.position.x == doctest::Approx(position.x) && vertex.position.y == doctest::Approx(position.y)
			&& vertex.position.z == doctest::Approx(position.z);
	}

	bool HasLine(const DebugDraw& debugDraw, XMFLOAT3 from, XMFLOAT3 to)
	{
		const std::span<const DebugVertex> vertices = debugDraw.GetVertices(DebugDepth::Tested);

		for (size_t i = 0; i + 1 < vertices.size(); i += 2)
			if ((IsAt(vertices[i], from) && IsAt(vertices[i + 1], to)) || (IsAt(vertices[i], to) && IsAt(vertices[i + 1], from)))
				return true;

		return false;
	}
}

TEST_SUITE("DebugDraw")
{
	TEST_CASE("each shape has its number of lines")
	{
		DebugDraw debugDraw;

		const auto count = [&debugDraw](const auto& draw)
			{
				draw();
				debugDraw.EndFrame();

				return CountLines(debugDraw);
			};

		const DirectX::XMMATRIX identity = DirectX::XMMatrixIdentity();
		const DebugSegment segments[] = { { {}, { 1.0f, 0.0f, 0.0f } }, { {}, { 0.0f, 1.0f, 0.0f } } };

		CHECK(count([&] { debugDraw.Line({}, { 1.0f, 0.0f, 0.0f }); }) == 1);
		CHECK(count([&] { debugDraw.Lines(segments); }) == 2);
		CHECK(count([&] { debugDraw.Arrow({}, { 0.0f, 1.0f, 0.0f }); }) == 5);
		CHECK(count([&] { debugDraw.Arrow({}, {}); }) == 1);
		CHECK(count([&] { debugDraw.Ray({}, { 0.0f, 0.0f, 3.0f }, 2.0f); }) == 5);
		CHECK(count([&] { debugDraw.Box({}, { 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }); }) == 12);
		CHECK(count([&] { debugDraw.BoundingBox(::BoundingBox({ -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f })); }) == 12);
		CHECK(count([&] { debugDraw.BoundingBox(::BoundingBox()); }) == 0);
		CHECK(count([&] { debugDraw.Circle({}, { 0.0f, 1.0f, 0.0f }, 1.0f); }) == 24);
		CHECK(count([&] { debugDraw.Sphere({}, 1.0f); }) == 72);
		CHECK(count([&] { debugDraw.Capsule({}, { 0.0f, 2.0f, 0.0f }, 0.5f); }) == 100);
		CHECK(count([&] { debugDraw.Cone({}, { 0.0f, -2.0f, 0.0f }, 0.5f); }) == 28);
		CHECK(count([&] { debugDraw.Frustum(DirectX::XMMatrixPerspectiveFovLH(1.0f, 1.0f, 0.1f, 10.0f)); }) == 12);
		CHECK(count([&] { debugDraw.Axes(identity); }) == 3);
		CHECK(count([&] { debugDraw.Cross({}); }) == 3);
		CHECK(count([&] { debugDraw.Grid({}, 1.0f, 4); }) == 10);
	}

	TEST_CASE("end points of boxes, frustums and axes")
	{
		DebugDraw debugDraw;

		// a quarter turn around Y puts X along -Z
		DirectX::XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(0.0f, DirectX::XM_PIDIV2, 0.0f));

		debugDraw.Box({ 10.0f, 0.0f, 0.0f }, { 2.0f, 1.0f, 0.5f }, rotation);
		debugDraw.EndFrame();

		CHECK(HasLine(debugDraw, { 10.5f, 1.0f, -2.0f }, { 10.5f, 1.0f, 2.0f }));
		CHECK(HasLine(debugDraw, { 9.5f, -1.0f, -2.0f }, { 9.5f, 1.0f, -2.0f }));
		CHECK(HasLine(debugDraw, { 9.5f, -1.0f, 2.0f }, { 10.5f, -1.0f, 2.0f }));

		// from x -1 to 1, y -2 to 2 and z 1 to 3
		debugDraw.Frustum(DirectX::XMMatrixOrthographicLH(2.0f, 4.0f, 1.0f, 3.0f));
		debugDraw.EndFrame();

		CHECK(HasLine(debugDraw, { -1.0f, -2.0f, 1.0f }, { 1.0f, -2.0f, 1.0f }));
		CHECK(HasLine(debugDraw, { 1.0f, -2.0f, 3.0f }, { 1.0f, 2.0f, 3.0f }));
		CHECK(HasLine(debugDraw, { -1.0f, 2.0f, 1.0f }, { -1.0f, 2.0f, 3.0f }));

		// scale doesn't change the length
		debugDraw.Axes(DirectX::XMMatrixScaling(5.0f, 5.0f, 5.0f) * DirectX::XMMatrixTranslation(1.0f, 2.0f, 3.0f), 2.0f);
		debugDraw.EndFrame();

		CHECK(HasLine(debugDraw, { 1.0f, 2.0f, 3.0f }, { 3.0f, 2.0f, 3.0f }));
		CHECK(HasLine(debugDraw, { 1.0f, 2.0f, 3.0f }, { 1.0f, 4.0f, 3.0f }));
		CHECK(HasLine(debugDraw, { 1.0f, 2.0f, 3.0f }, { 1.0f, 2.0f, 5.0f }));
	}

	TEST_CASE("colors and depth modes are kept apart")
	{
		DebugDraw debugDraw;

		debugDraw.Line({}, { 1.0f, 0.0f, 0.0f }, { .color = { 1.0f, 0.5f, 0.0f, 2.0f } });
		debugDraw.Line({}, { 1.0f, 0.0f, 0.0f }, { .depth = DebugDepth::AlwaysVisible });
		debugDraw.Cross({}, 1.0f, { .depth = DebugDepth::AlwaysVisible });
		debugDraw.EndFrame();

		CHECK(CountLines(debugDraw, DebugDepth::Tested) == 1);
		CHECK(CountLines(debugDraw, DebugDepth::AlwaysVisible) == 4);
		CHECK(debugDraw.GetVertices(DebugDepth::Tested)[0].color == 0xff0080ffu);
	}

	TEST_CASE("lines last one frame or their duration")
	{
		DebugDraw debugDraw;

		debugDraw.Line({}, { 1.0f, 0.0f, 0.0f });
		debugDraw.Line({}, { 2.0f, 0.0f, 0.0f }, { .duration = 1.0f });

		// the duration starts with the first frame which draws the line
		debugDraw.EndFrame(At(100.0));
		CHECK(CountLines(debugDraw) == 2);

		debugDraw.EndFrame(At(100.9));
		CHECK(CountLines(debugDraw) == 1);

		debugDraw.EndFrame(At(101.1));
		CHECK(CountLines(debugDraw) == 0);

		// shorter than a frame, still drawn once
		debugDraw.Line({}, { 1.0f, 0.0f, 0.0f }, { .duration = 0.001f });
		debugDraw.EndFrame(At(200.0));
		CHECK(CountLines(debugDraw) == 1);
		debugDraw.EndFrame(At(201.0));
		CHECK(CountLines(debugDraw) == 0);
	}

	TEST_CASE("lines of the fixed stage stay until the next fixed step")
	{
		DebugDraw debugDraw;

		debugDraw.BeginFixedStep();
		debugDraw.Line({}, { 1.0f, 0.0f, 0.0f });
		debugDraw.EndFixedSteps();

		debugDraw.Line({}, { 2.0f, 0.0f, 0.0f });
		debugDraw.EndFrame();
		CHECK(CountLines(debugDraw) == 2);

		// two frames without a fixed step
		debugDraw.EndFrame();
		debugDraw.EndFrame();
		CHECK(CountLines(debugDraw) == 1);
		CHECK(HasLine(debugDraw, {}, { 1.0f, 0.0f, 0.0f }));

		// of two steps in a frame only the last one is shown
		debugDraw.BeginFixedStep();
		debugDraw.Line({}, { 3.0f, 0.0f, 0.0f });
		debugDraw.BeginFixedStep();
		debugDraw.Line({}, { 4.0f, 0.0f, 0.0f });
		debugDraw.EndFixedSteps();
		debugDraw.EndFrame();

		CHECK(CountLines(debugDraw) == 1);
		CHECK(HasLine(debugDraw, {}, { 4.0f, 0.0f, 0.0f }));
	}

	TEST_CASE("the fixed stage of an application doesn't flicker")
	{
		TestApplication application;
		int fixedSteps = 0;

		application.fixedUpdate = [&](float)
			{
				fixedSteps++;
				application.scene.GetDebugDraw().Line({}, { 1.0f, 0.0f, 0.0f });
			};
		application.update = [&](float) { application.scene.GetDebugDraw().Cross({}); };

		int framesWithoutStep = 0;

		// several frames for each fixed step
		for (int frame = 0; frame < 60; frame++)
		{
			const int stepsBefore = fixedSteps;
			application.Step(0.004f);

			framesWithoutStep += fixedSteps == stepsBefore;
			CHECK(CountLines(application.scene.GetDebugDraw()) == (fixedSteps > 0 ? 4 : 3));
		}

		CHECK(fixedSteps > 5);
		CHECK(framesWithoutStep > 30);
	}

	TEST_CASE("the number of lines is limited")
	{
		DebugDraw debugDraw;

		for (size_t i = 0; i < DebugDraw::maxLines; i++)
			debugDraw.Line({}, { 1.0f, 0.0f, 0.0f }, { .duration = i % 2 == 0 ? 10.0f : 0.0f });

		CHECK(debugDraw.GetDroppedLineCount() == 0);

		debugDraw.Sphere({}, 1.0f, { .depth = DebugDepth::AlwaysVisible });
		CHECK(debugDraw.GetDroppedLineCount() == 72);

		debugDraw.EndFrame(At(1.0));
		CHECK(CountLines(debugDraw) == DebugDraw::maxLines);
		CHECK(CountLines(debugDraw, DebugDepth::AlwaysVisible) == 0);

		// those of one frame made room, those with time left didn't
		debugDraw.Grid({}, 1.0f, 1000000);
		debugDraw.EndFrame(At(2.0));
		CHECK(CountLines(debugDraw) == DebugDraw::maxLines);
	}

	TEST_CASE("a disabled DebugDraw keeps nothing")
	{
		DebugDraw debugDraw;

		debugDraw.Line({}, { 1.0f, 0.0f, 0.0f }, { .duration = 100.0f });
		debugDraw.SetEnabled(false);
		debugDraw.Line({}, { 1.0f, 0.0f, 0.0f });
		debugDraw.Sphere({}, 1.0f);
		debugDraw.EndFrame();

		CHECK(CountLines(debugDraw) == 0);
		CHECK(debugDraw.GetDroppedLineCount() == 0);

		debugDraw.SetEnabled(true);
		debugDraw.Line({}, { 1.0f, 0.0f, 0.0f });
		debugDraw.EndFrame();

		CHECK(CountLines(debugDraw) == 1);
	}
}
