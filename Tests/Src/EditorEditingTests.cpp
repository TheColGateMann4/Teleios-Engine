// what the editor adds, copies and moves: its handles, new objects, the clipboard and what a save would lose
#include "EditorTestTools.h"

#include "EditorGizmoTool.h"
#include "EditorObjects.h"

#include "Scene/ComponentAccess.h"
#include "Scene/Material.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "System/EventHub.h"

#include <doctest/doctest.h>

using EditorTest::World;
using namespace DirectX;

namespace
{
	// a camera at 'eye' which looks along +Z, with a square window of 1000 pixels and a field of view of 90 degrees
	ScreenView MakeView(XMFLOAT3 eye, XMFLOAT3 direction = { 0.0f, 0.0f, 1.0f })
	{
		ScreenView view;
		XMStoreFloat4x4(&view.view, XMMatrixLookToLH(XMLoadFloat3(&eye), XMLoadFloat3(&direction), g_XMIdentityR1));
		XMStoreFloat4x4(&view.projection, XMMatrixPerspectiveFovLH(XM_PIDIV2, 1.0f, 0.1f, 1000.0f));
		view.size = { 1000.0f, 1000.0f };

		return view;
	}

	XMFLOAT2 ToPoint(const ScreenView& view, XMFLOAT3 position)
	{
		const std::optional<XMFLOAT3> point = ScenePicking::ToScreen(view, position);
		REQUIRE(point);

		return { point->x, point->y };
	}

	void CheckNear(XMFLOAT3 value, XMFLOAT3 expected, float tolerance = 0.002f)
	{
		CHECK(value.x == doctest::Approx(expected.x).epsilon(tolerance / (std::fabs(expected.x) + 1.0f)));
		CHECK(value.y == doctest::Approx(expected.y).epsilon(tolerance / (std::fabs(expected.y) + 1.0f)));
		CHECK(value.z == doctest::Approx(expected.z).epsilon(tolerance / (std::fabs(expected.z) + 1.0f)));
	}

	XMFLOAT3 Apply(const XMMATRIX& matrix, XMFLOAT3 point)
	{
		XMFLOAT3 result;
		XMStoreFloat3(&result, XMVector3TransformCoord(XMLoadFloat3(&point), matrix));

		return result;
	}

	XMMATRIX ToMatrix(const GizmoStart& start)
	{
		return XMMatrixScaling(start.scale.x, start.scale.y, start.scale.z) * XMMatrixRotationQuaternion(XMLoadFloat4(&start.rotation))
			* XMMatrixTranslation(start.position.x, start.position.y, start.position.z) * XMLoadFloat4x4(&start.parent);
	}

	GizmoStart Moved(GizmoStart start, const GizmoResult& result)
	{
		if (result.position)
			start.position = *result.position;

		if (result.rotation)
			start.rotation = *result.rotation;

		if (result.scale)
			start.scale = *result.scale;

		return start;
	}

	XMFLOAT3 GetPosition(World& world, std::uint64_t id)
	{
		return world.GetRegistry().Get<TransformComponent>(world.Find(id)).GetPosition();
	}

	// drags from one point of the window to another, as the editor does over three frames
	void Drag(World& world, EditorGizmoTool& tool, const ScreenView& view, XMFLOAT2 from, XMFLOAT2 to, bool isCancelled = false)
	{
		GizmoInput input;
		input.point = from;
		input.isPressed = true;
		input.isDown = true;
		world.Frame([&]() { CHECK(tool.Update(*world.document, view, input)); });
		REQUIRE(tool.IsDragging());

		input.isPressed = false;
		input.point = { (from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f };
		world.Frame([&]() { tool.Update(*world.document, view, input); });

		input.point = to;
		world.Frame([&]() { tool.Update(*world.document, view, input); });

		input.isDown = isCancelled;
		input.isCancelled = isCancelled;
		world.Frame([&]() { tool.Update(*world.document, view, input); });
		CHECK_FALSE(tool.IsDragging());
	}
}

TEST_SUITE("EditorGizmo")
{
	TEST_CASE("handles have the same size on the screen, and there are none behind the camera")
	{
		const ScreenView view = MakeView({ 0.0f, 0.0f, -10.0f });

		CHECK(EditorGizmo::GetSize(view, {}) == doctest::Approx(1.8f));
		CHECK(EditorGizmo::GetSize(view, { 0.0f, 0.0f, 10.0f }) == doctest::Approx(3.6f));
		CHECK(EditorGizmo::GetSize(view, { 0.0f, 0.0f, -20.0f }) == 0.0f);

		GizmoFrame behind;
		behind.pivot = { 0.0f, 0.0f, -20.0f };
		CHECK(EditorGizmo::GetShapes(view, GizmoMode::Move, behind).empty());
	}

	TEST_CASE("the mouse finds the axes, planes and the middle, and an axis towards the camera is left out")
	{
		const ScreenView view = MakeView({ 0.0f, 0.0f, -10.0f });
		const std::vector<GizmoShape> shapes = EditorGizmo::GetShapes(view, GizmoMode::Move, {});

		CHECK(EditorGizmo::Hit(shapes, ToPoint(view, { 1.4f, 0.0f, 0.0f })) == GizmoHandle::X);
		CHECK(EditorGizmo::Hit(shapes, ToPoint(view, { 0.0f, 1.4f, 0.0f })) == GizmoHandle::Y);
		CHECK(EditorGizmo::Hit(shapes, ToPoint(view, { 0.7f, 0.7f, 0.0f })) == GizmoHandle::XY);
		CHECK(EditorGizmo::Hit(shapes, { 500.0f, 500.0f }) == GizmoHandle::Middle);
		CHECK(EditorGizmo::Hit(shapes, { 300.0f, 300.0f }) == GizmoHandle::None);
		CHECK(std::ranges::find(shapes, GizmoHandle::Z, &GizmoShape::handle) == shapes.end());
	}

	TEST_CASE("an axis moves along itself and snaps to steps, also far from the origin")
	{
		for (const float origin : { 0.0f, 100000.0f })
		{
			CAPTURE(origin);

			const ScreenView view = MakeView({ origin, 0.0f, origin - 10.0f });

			GizmoFrame frame;
			frame.pivot = { origin, 0.0f, origin };

			const GizmoDrag drag(view, GizmoMode::Move, GizmoHandle::X, frame, { 545.0f, 500.0f });

			const std::optional<GizmoDelta> delta = drag.Update(view, { 600.0f, 530.0f });
			REQUIRE(delta);
			CheckNear(delta->translation, { 1.1f, 0.0f, 0.0f }, 0.02f);

			const std::optional<GizmoDelta> snapped = drag.Update(view, { 600.0f, 530.0f }, 0.5f);
			REQUIRE(snapped);
			CheckNear(snapped->translation, { 1.0f, 0.0f, 0.0f }, 0.02f);
		}
	}

	TEST_CASE("a ray which runs along an axis or away from it says nothing")
	{
		const ScreenView view = MakeView({ 0.0f, 0.0f, -10.0f });

		const GizmoDrag along(view, GizmoMode::Move, GizmoHandle::Z, {}, { 500.0f, 500.0f });
		CHECK_FALSE(along.Update(view, { 500.0f, 500.0f }));

		// a plane seen edge on
		const GizmoDrag edge(view, GizmoMode::Move, GizmoHandle::ZX, {}, { 500.0f, 500.0f });
		CHECK_FALSE(edge.Update(view, { 520.0f, 500.0f }));
	}

	TEST_CASE("a ring turns by the angle around it, and one seen edge on by the way along it")
	{
		const ScreenView view = MakeView({ 0.0f, 0.0f, -10.0f });

		// from the right of the ring to its top
		const GizmoDrag front(view, GizmoMode::Rotate, GizmoHandle::Z, {}, { 590.0f, 500.0f });
		std::optional<GizmoDelta> delta = front.Update(view, { 500.0f, 410.0f });
		REQUIRE(delta);
		CHECK(delta->angle == doctest::Approx(XM_PIDIV2));

		delta = front.Update(view, { 520.0f, 415.0f }, 15.0f);
		REQUIRE(delta);
		CHECK(delta->angle == doctest::Approx(XMConvertToRadians(75.0f)));

		const GizmoDrag edge(view, GizmoMode::Rotate, GizmoHandle::Y, {}, { 500.0f, 500.0f });
		delta = edge.Update(view, { 545.0f, 500.0f });
		REQUIRE(delta);
		CHECK(std::fabs(delta->angle) == doctest::Approx(0.5f).epsilon(0.05));

		// the near side goes with the mouse: around +Y it goes to the left
		CHECK(delta->angle < 0.0f);
	}

	TEST_CASE("below a mirrored and scaled parent an entity moves and turns as the handles say")
	{
		GizmoStart start;
		start.position = { 1.0f, 2.0f, 3.0f };
		XMStoreFloat4(&start.rotation, XMQuaternionRotationRollPitchYaw(0.3f, 0.5f, 0.1f));
		XMStoreFloat4x4(&start.parent, XMMatrixScaling(-2.0f, 1.0f, 3.0f) * XMMatrixRotationY(0.7f) * XMMatrixTranslation(5.0f, 0.0f, 1.0f));

		const XMFLOAT3 before = Apply(ToMatrix(start), {});

		GizmoDelta delta;
		delta.translation = { 1.0f, 2.0f, 3.0f };

		const GizmoStart moved = Moved(start, EditorGizmo::Apply(GizmoMode::Move, delta, {}, start, before));
		CheckNear(Apply(ToMatrix(moved), {}), { before.x + 1.0f, before.y + 2.0f, before.z + 3.0f });

		// a uniform parent, where a turn in the world is exact
		XMStoreFloat4x4(&start.parent, XMMatrixScaling(-2.0f, 2.0f, 2.0f) * XMMatrixRotationY(0.7f) * XMMatrixTranslation(5.0f, 0.0f, 1.0f));
		delta = {};
		delta.axis = { 0.0f, 1.0f, 0.0f };
		delta.angle = 0.8f;

		const XMFLOAT3 pivot = { 0.0f, 0.0f, 0.0f };
		const GizmoStart turned = Moved(start, EditorGizmo::Apply(GizmoMode::Rotate, delta, {}, start, pivot));

		const XMMATRIX expected = ToMatrix(start) * XMMatrixRotationY(0.8f);

		for (const XMFLOAT3 point : { XMFLOAT3{}, XMFLOAT3{ 1.0f, 0.0f, 0.0f }, XMFLOAT3{ 0.0f, 1.0f, 2.0f } })
			CheckNear(Apply(ToMatrix(turned), point), Apply(expected, point));
	}

	TEST_CASE("scale multiplies that of the entity and moves it away from the pivot")
	{
		GizmoStart start;
		start.position = { 2.0f, 1.0f, 0.0f };
		start.scale = { 1.0f, 2.0f, -1.0f };

		GizmoDelta delta;
		delta.factors = { 2.0f, 1.0f, 3.0f };

		const GizmoResult result = EditorGizmo::Apply(GizmoMode::Scale, delta, {}, start, {});
		CheckNear(*result.scale, { 2.0f, 2.0f, -3.0f });
		CheckNear(*result.position, { 4.0f, 1.0f, 0.0f });

		// never to nothing
		const ScreenView view = MakeView({ 0.0f, 0.0f, -10.0f });
		const GizmoDrag drag(view, GizmoMode::Scale, GizmoHandle::Middle, {}, { 500.0f, 500.0f });
		CHECK(drag.Update(view, { 100.0f, 900.0f })->factors.x > 0.0f);
		CHECK(drag.Update(view, { 100.0f, 900.0f }, 0.1f)->factors.x == doctest::Approx(0.1f));
	}

	TEST_CASE("one drag is one step, and a cancelled one leaves nothing")
	{
		World world;
		const std::uint64_t first = world.Create("First", { -1.0f, 0.0f, 0.0f });
		const std::uint64_t second = world.Create("Second", { 1.0f, 0.0f, 0.0f });
		world.document->SetSelection({ first, second });

		const ScreenView view = MakeView({ 0.0f, 0.0f, -10.0f });
		EditorGizmoTool tool;

		const size_t steps = world.document->GetHistory().GetUndoCount();

		// the handles are in the middle of the two
		Drag(world, tool, view, { 545.0f, 500.0f }, { 595.0f, 500.0f });

		CHECK(world.document->GetHistory().GetUndoCount() == steps + 1);
		CheckNear(GetPosition(world, first), { 0.0f, 0.0f, 0.0f });
		CheckNear(GetPosition(world, second), { 2.0f, 0.0f, 0.0f });

		world.Frame([&]() { world.document->Undo(); });
		CheckNear(GetPosition(world, first), { -1.0f, 0.0f, 0.0f });
		world.Frame([&]() { world.document->Redo(); });

		Drag(world, tool, view, { 645.0f, 500.0f }, { 700.0f, 500.0f }, true);
		CHECK(world.document->GetHistory().GetUndoCount() == steps + 1);
		CHECK_FALSE(world.document->GetHistory().CanRedo());
		CheckNear(GetPosition(world, second), { 2.0f, 0.0f, 0.0f });

		// a click alone changes nothing
		GizmoInput click;
		click.point = { 600.0f, 500.0f };
		click.isPressed = true;
		world.Frame([&]() { tool.Update(*world.document, view, click); });
		click.isPressed = false;
		world.Frame([&]() { tool.Update(*world.document, view, click); });
		CHECK(world.document->GetHistory().GetUndoCount() == steps + 1);

		// around their middle they turn around each other, each around itself they stay
		tool.mode = GizmoMode::Rotate;
		Drag(world, tool, view, { 613.64f, 436.36f }, { 486.36f, 436.36f });
		CheckNear(GetPosition(world, first), { 1.0f, -1.0f, 0.0f }, 0.01f);
		CheckNear(GetPosition(world, second), { 1.0f, 1.0f, 0.0f }, 0.01f);
	}
}

TEST_SUITE("EditorEditing")
{
	TEST_CASE("objects are made at the height of their kind, duplicated and grouped in one step each")
	{
		World world;

		world.Frame([&]() { CHECK(EditorObjects::Create(*world.document, "Point light", { 1.0f, 2.0f, 3.0f })); });
		const std::uint64_t light = world.document->GetSelection().front();
		CheckNear(GetPosition(world, light), { 1.0f, 4.5f, 3.0f });

		world.Frame([&]() { CHECK(EditorObjects::Duplicate(*world.document)); });
		const std::uint64_t copy = world.document->GetSelection().front();
		CHECK(copy != light);
		CheckNear(GetPosition(world, copy), { 1.0f, 4.5f, 3.0f });

		world.document->SetSelection({ light, copy });
		world.Frame([&]() { CHECK(EditorObjects::Group(*world.document)); });
		const std::uint64_t group = world.document->GetSelection().front();

		const auto parent = [&](std::uint64_t id) { return world.GetRegistry().Get<HierarchyComponent>(world.Find(id)).parent; };
		CHECK(parent(light) == world.Find(group));
		CHECK(parent(copy) == world.Find(group));
		CheckNear(GetPosition(world, light), {});

		world.Frame([&]() { world.document->Undo(); });
		CHECK(world.Find(group).IsNull());
		CHECK(parent(light).IsNull());
		CheckNear(GetPosition(world, light), { 1.0f, 4.5f, 3.0f });

		world.Frame([&]() { world.document->Redo(); });
		CHECK(parent(copy) == world.Find(group));
	}

	TEST_CASE("what was copied is pasted beside the original, and into another scene as a root at the same place")
	{
		World world;
		const std::uint64_t parent = world.Create("Parent", { 10.0f, 0.0f, 0.0f });
		const std::uint64_t child = world.Create("Child", { 1.0f, 2.0f, 0.0f });
		world.Frame([&]() { world.document->Reparent({ child }, parent); });

		EditorClipboard clipboard;
		world.document->Select(child);
		CHECK(clipboard.Copy(*world.document));

		world.Frame([&]() { CHECK(clipboard.Paste(*world.document)); });
		std::uint64_t pasted = world.document->GetSelection().front();
		CHECK(world.GetRegistry().Get<HierarchyComponent>(world.Find(pasted)).parent == world.Find(parent));

		world.Frame([&]() { world.document->New(); });
		world.Frame([&]() { CHECK(clipboard.Paste(*world.document)); });
		REQUIRE(world.document->GetSelection().size() == 1);
		pasted = world.document->GetSelection().front();
		CHECK(world.GetRegistry().Get<HierarchyComponent>(world.Find(pasted)).parent.IsNull());
		CheckNear(GetPosition(world, pasted), { 1.0f, 2.0f, 0.0f });
	}

	TEST_CASE("a file which would be saved without a part of it is not saved over before that is accepted")
	{
		World world;
		world.Frame([&]() { CHECK(EditorObjects::Create(*world.document, "Reverb volume", {})); });

		// a surface shader which isn't registered is kept
		MaterialData material;
		material.properties.surface.shader = "EditorTestUnknownShader";
		material.properties.surface.parameters.push_back({ "amount", { 1.0f, 2.0f, 3.0f, 4.0f } });
		world.app.scene.AddMaterialData("painted", material);

		const std::string bytes = world.Save();
		const std::filesystem::path path = world.folder.path / "save.scene";

		world.Frame([&]() { CHECK(world.document->Open(path)); });
		CHECK(world.document->GetSaveLosses().empty());
		CHECK(world.Save() == bytes);
		CHECK(world.app.scene.GetMaterialData().at("painted").properties.surface.shader == "EditorTestUnknownShader");

		// an editor without sound leaves the volume out
		TestApplication other;
		other.Initialize();

		SceneLoadContext context;
		context.physics = other.physics.get();
		EditorDocument silent(other.scene, context);

		CHECK(silent.Open(path));
		CHECK_FALSE(silent.GetSaveLosses().empty());
		CHECK_FALSE(silent.Save());
		CHECK(EditorTest::Read(path) == bytes);

		// another file is no loss, and afterwards there is nothing to lose
		CHECK_FALSE(silent.LosesOnSaveTo(world.folder.path / "other.scene"));
		silent.AcceptSaveLosses();
		CHECK(silent.Save());
		CHECK(EditorTest::Read(path) != bytes);
	}

	TEST_CASE("a level built by commands is loaded by a game, which hears what falls through its trigger")
	{
		World world;
		EditorDocument& document = *world.document;

		const auto create = [&](const char* name, XMFLOAT3 point)
			{
				world.Frame([&]() { CHECK(EditorObjects::Create(document, name, point)); });

				return document.GetSelection().front();
			};

		const auto scale = [&](std::uint64_t id, XMFLOAT3 value)
			{
				EditorTransform transform;
				transform.id = id;
				transform.scale = value;
				world.Frame([&]() { document.SetTransforms({ transform }); });
			};

		// a floor and a wall which things stand on
		for (const auto& [position, size] : { std::pair{ XMFLOAT3{ 0.0f, -0.5f, 0.0f }, XMFLOAT3{ 20.0f, 1.0f, 20.0f } },
			std::pair{ XMFLOAT3{ 5.0f, 1.0f, 0.0f }, XMFLOAT3{ 1.0f, 2.0f, 8.0f } } })
		{
			const std::uint64_t id = create("Box", position);
			scale(id, size);
			world.Frame([&]() { CHECK(document.AddComponent("PhysicsBody")); });
		}

		create("Point light", { 0.0f, 0.0f, 3.0f });

		const std::uint64_t trigger = create("Trigger box", { 0.0f, 1.0f, 0.0f });
		world.Frame([&]()
			{
				CHECK(document.AddComponent("Endpoints"));
				CHECK(document.SetCount("Endpoints", "endpoints", 1));
				CHECK(document.SetField("Endpoints", "endpoints[0].name", DynamicValue::Make(std::string("goal"))));
			});

		const std::uint64_t spawn = create("Empty", { -3.0f, 0.0f, 0.0f });
		world.Frame([&]() { CHECK(document.Rename(spawn, "Spawn point")); });

		create("Box", { 0.0f, 3.0f, 0.0f });
		world.Frame([&]()
			{
				CHECK(document.Rename(document.GetSelection().front(), "Falling"));
				CHECK(document.AddComponent("PhysicsBody"));
				CHECK(document.SetField("PhysicsBody", "motionType", DynamicValue::MakeEnum("Dynamic")));
			});

		CHECK(document.GetIssues().empty());

		const std::string bytes = world.Save();
		const std::filesystem::path path = world.folder.path / "save.scene";

		world.Frame([&]() { CHECK(document.Open(path)); });
		CHECK(document.GetSaveLosses().empty());
		CHECK(world.Save() == bytes);
		CHECK_FALSE(document.Find(trigger).IsNull());

		// the game
		class Game : public TestApplication
		{
		public:
			using TestApplication::events;
		};

		Game game;
		game.Initialize();

		std::vector<std::string> heard;
		const EventSubscription subscription = game.events.Listen("goal", [&](const EndpointEvent& event)
			{
				heard.push_back(game.scene.GetDisplayName(event.other));
			});

		SceneLoadContext context;
		context.physics = game.physics.get();
		context.audio = game.audio.get();
		CHECK(SceneFile::LoadFromFile(game.scene, path, context).issues.empty());
		CHECK_FALSE(game.scene.FindEntity("Spawn point").IsNull());

		for (int i = 0; i < 120; i++)
			game.Step(1.0f / 60.0f);

		REQUIRE_FALSE(heard.empty());
		CHECK(heard.front() == "Falling");

		// it ends on the floor
		const Entity falling = game.scene.FindEntity("Falling");
		CHECK(game.GetTransform(falling).GetPosition().y == doctest::Approx(0.5f).epsilon(0.1));
	}
}
