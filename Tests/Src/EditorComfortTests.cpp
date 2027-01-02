// endpoints, scene settings, the grid, the camera and the autosave of the editor
#include "EditorTestTools.h"

#include "EditorAutosave.h"
#include "EditorCamera.h"
#include "EditorEndpoints.h"
#include "EditorGrid.h"
#include "EditorObjects.h"
#include "EditorSceneSettings.h"

#include "Scene/DebugDraw.h"
#include "Scene/ScenePicking.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using EditorTest::World;

namespace
{
	std::uint64_t Make(World& world, const char* name, DirectX::XMFLOAT3 point = {})
	{
		bool isMade = false;
		world.Frame([&]() { isMade = EditorObjects::Create(*world.document, name, point); });
		REQUIRE(isMade);

		return world.document->GetSelection().front();
	}

	bool HasDefaultMaterial(World& world)
	{
		return world.app.scene.GetMaterialData().contains("Default");
	}

	void Open(World& world, const std::filesystem::path& path)
	{
		bool isOpened = false;
		world.Frame([&]() { isOpened = world.document->Open(path); });
		REQUIRE(isOpened);
	}

	void SaveAs(World& world, const std::filesystem::path& path)
	{
		bool isSaved = false;
		world.Frame([&]() { isSaved = world.document->SaveAs(path); });
		REQUIRE(isSaved);
	}

	void AddEndpoint(World& world, std::uint64_t id, const char* kind, const char* name)
	{
		world.Frame([&]()
			{
				world.document->Select(id);
				world.document->AddComponent("Endpoints");
				world.document->SetCount("Endpoints", "endpoints", 1);
				world.document->SetField("Endpoints", "endpoints[0].kind", DynamicValue::MakeEnum(kind));
				world.document->SetField("Endpoints", "endpoints[0].name", DynamicValue::Make(std::string(name)));
			});
	}

	bool IsNear(DirectX::XMFLOAT3 first, DirectX::XMFLOAT3 second)
	{
		return std::fabs(first.x - second.x) < 0.001f && std::fabs(first.y - second.y) < 0.001f && std::fabs(first.z - second.z) < 0.001f;
	}
}

TEST_SUITE("EditorComfort")
{
	TEST_CASE("a new scene has a sky, light from all sides and true colours, which its file keeps")
	{
		World world;

		CHECK(world.app.scene.GetEnvironment().sky.mode == SkyMode::Gradient);
		CHECK(world.app.scene.GetEnvironment().ambientSky.y > 0.2f);

		const std::filesystem::path path = world.folder.path / "new.scene";
		SaveAs(world, path);
		world.app.scene.GetEnvironment() = {};
		world.app.scene.GetPostProcess() = {};
		Open(world, path);

		CHECK(world.app.scene.GetPostProcess().srgbOutput);
		CHECK(world.app.scene.GetEnvironment().sky.mode == SkyMode::Gradient);
		CHECK(world.app.scene.GetEnvironment().ambientSky.y > 0.2f);
		CHECK(world.document->GetSaveLosses().empty());
	}

	TEST_CASE("names are counted anew in each scene")
	{
		World world;

		const std::uint64_t first = Make(world, "Empty");
		const std::string name = world.app.scene.GetDisplayName(world.Find(first));
		const std::string second = world.app.scene.GetDisplayName(world.Find(Make(world, "Empty")));
		CHECK(second != name);

		world.Frame([&]() { world.document->New(); });

		CHECK(world.app.scene.GetDisplayName(world.Find(Make(world, "Empty"))) == name);
	}

	TEST_CASE("a material which the editor added is not saved once nothing uses it")
	{
		World world;
		const std::filesystem::path path = world.folder.path / "materials.scene";

		const std::uint64_t box = Make(world, "Box");
		SaveAs(world, path);

		World other;
		Open(other, path);
		CHECK(HasDefaultMaterial(other));

		// the box is gone, so is the material in the file, and both come back with the undo
		world.Frame([&]() { world.document->Select(box); world.document->Delete(); });
		SaveAs(world, path);
		Open(other, path);
		CHECK_FALSE(HasDefaultMaterial(other));

		world.Frame([&]() { world.document->Undo(); });
		SaveAs(world, path);
		Open(other, path);
		CHECK(HasDefaultMaterial(other));

		// also after the object was undone
		world.Frame([&]() { world.document->New(); });
		Make(world, "Box");
		world.Frame([&]() { world.document->Undo(); });
		SaveAs(world, path);
		Open(other, path);
		CHECK_FALSE(HasDefaultMaterial(other));
	}

	TEST_CASE("a material of the opened file stays also without anything which uses it")
	{
		World world;
		const std::filesystem::path path = world.folder.path / "kept.scene";

		Make(world, "Box");
		SaveAs(world, path);
		Open(world, path);

		const Entity box = [&]()
			{
				for (const Entity entity : world.app.scene.GetRootEntities())
					if (world.app.scene.GetDisplayName(entity).starts_with("Box"))
						return entity;

				return Entity();
			}();
		REQUIRE_FALSE(box.IsNull());

		world.Frame([&]() { world.document->Select(world.GetId(box)); world.document->Delete(); });
		SaveAs(world, path);
		Open(world, path);

		CHECK(HasDefaultMaterial(world));
	}

	TEST_CASE("settings of the scene are changed as steps of undo, a drag as one")
	{
		World world;
		const SceneEnvironment before = world.app.scene.GetEnvironment();
		const size_t steps = world.document->GetHistory().GetUndoCount();

		world.Frame([&]()
			{
				CHECK(EditorSettingsAccess::Change(*world.document, "environment.fog.density", DynamicValue::Make(0.02f), 7));
				CHECK(EditorSettingsAccess::Change(*world.document, "environment.fog.density", DynamicValue::Make(0.05f), 7));
			});

		CHECK(world.app.scene.GetEnvironment().fog.density == 0.05f);
		CHECK(world.document->GetHistory().GetUndoCount() == steps + 1);
		CHECK(world.document->IsModified());

		world.Frame([&]() { world.document->Undo(); });
		CHECK(world.app.scene.GetEnvironment().fog.density == before.fog.density);

		world.Frame([&]() { world.document->Redo(); });
		CHECK(world.app.scene.GetEnvironment().fog.density == 0.05f);
	}

	TEST_CASE("settings of every kind are changed, kept inside of their limits and saved")
	{
		World world;

		world.Frame([&]()
			{
				EditorDocument& document = *world.document;

				CHECK(EditorSettingsAccess::Change(document, "environment.fog.enabled", DynamicValue::Make(true)));
				CHECK(EditorSettingsAccess::Change(document, "environment.sky.zenith", DynamicValue::Make(DirectX::XMFLOAT3{ 0.5f, 0.25f, 2.0f })));
				CHECK(EditorSettingsAccess::Change(document, "postProcess.toneMapping", DynamicValue::MakeEnum("Aces")));
				CHECK(EditorSettingsAccess::Change(document, "postProcess.bloom.intensity", DynamicValue::Make(5.0f)));
				CHECK(EditorSettingsAccess::Change(document, "timeScale", DynamicValue::Make(0.5f)));
			});

		CHECK(world.app.scene.GetPostProcess().bloom.intensity == 1.0f);

		const std::filesystem::path path = world.folder.path / "settings.scene";
		SaveAs(world, path);
		Open(world, path);

		CHECK(world.app.scene.GetEnvironment().fog.enabled);
		CHECK(world.app.scene.GetEnvironment().sky.zenith.z == 2.0f);
		CHECK(world.app.scene.GetPostProcess().toneMapping == ToneMapping::Aces);
		CHECK(world.app.scene.GetPostProcess().bloom.intensity == 1.0f);
		CHECK(world.app.scene.GetTimeScale() == 0.5f);
	}

	TEST_CASE("a setting which doesn't exist or doesn't change is no step")
	{
		World world;
		const size_t steps = world.document->GetHistory().GetUndoCount();

		world.Frame([&]()
			{
				EditorDocument& document = *world.document;

				CHECK_FALSE(EditorSettingsAccess::Change(document, "environment.fog.nothing", DynamicValue::Make(1.0f)));
				CHECK_FALSE(EditorSettingsAccess::Change(document, "environment.fog", DynamicValue::Make(1.0f)));
				CHECK_FALSE(EditorSettingsAccess::Change(document, "postProcess.toneMapping", DynamicValue::MakeEnum("Nothing")));
				CHECK_FALSE(EditorSettingsAccess::Change(document, "environment.fog.density", DynamicValue::Make(std::nanf(""))));
				CHECK_FALSE(EditorSettingsAccess::Change(document, "environment.fog.enabled", DynamicValue::Make(false)));
			});

		CHECK(world.document->GetHistory().GetUndoCount() == steps);

		const std::vector<EditorSettingsField> fields = EditorSettingsAccess::GetFields(EditorSettingsAccess::Get(world.app.scene));
		const auto has = [&](std::string_view path) { return std::ranges::contains(fields, path, &EditorSettingsField::path); };

		CHECK(has("environment.ambientSky"));
		CHECK(has("environment.sky.mode"));
		CHECK(has("postProcess.ambientOcclusion.radius"));
		CHECK(has("timeScale"));
	}

	TEST_CASE("endpoints are listed with what keeps a game from hearing them")
	{
		World world;

		const std::uint64_t trigger = Make(world, "Trigger box");
		const std::uint64_t box = Make(world, "Box");
		const std::uint64_t empty = Make(world, "Empty");

		AddEndpoint(world, trigger, "TriggerEnter", "goal");
		AddEndpoint(world, box, "TriggerEnter", "goal");
		AddEndpoint(world, empty, "ContactBegin", "");

		std::vector<EditorEndpoint> endpoints = EditorEndpoints::Collect(*world.document);
		REQUIRE(endpoints.size() == 3);

		const auto find = [&](std::uint64_t id) -> const EditorEndpoint& { return *std::ranges::find(endpoints, id, &EditorEndpoint::id); };

		CHECK(find(trigger).warnings.empty());
		CHECK(find(trigger).entitiesWithName == 2);
		CHECK(find(box).warnings.size() == 1); // no trigger body
		CHECK(find(empty).warnings.size() == 2); // no name and no body
		CHECK(find(empty).entitiesWithName == 0);

		// a trigger has no contacts
		AddEndpoint(world, trigger, "ContactEnd", "goal");
		endpoints = EditorEndpoints::Collect(*world.document);
		CHECK(find(trigger).warnings.size() == 1);

		AddEndpoint(world, trigger, "Custom", "goal");
		endpoints = EditorEndpoints::Collect(*world.document);
		CHECK(find(trigger).warnings.empty());

		CHECK(EditorEndpoints::Matches(find(trigger), "GOA"));
		CHECK(EditorEndpoints::Matches(find(trigger), "custom"));
		CHECK(EditorEndpoints::Matches(find(trigger), find(trigger).entity));
		CHECK_FALSE(EditorEndpoints::Matches(find(trigger), "nothing"));
	}

	TEST_CASE("the camera orbits a point which stays ahead of it")
	{
		EditorCameraPose pose;
		pose.position = { 0.0f, 0.0f, -10.0f };

		const EditorCameraPose turned = EditorCamera::Orbit(pose, { 0.0f, 0.0f, 0.0f }, DirectX::XM_PIDIV2, 0.0f);
		CHECK(IsNear(turned.position, { -10.0f, 0.0f, 0.0f }));
		CHECK(IsNear(EditorCamera::GetForward(turned), { 1.0f, 0.0f, 0.0f }));

		// from above it looks down at it
		const EditorCameraPose above = EditorCamera::Orbit(pose, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.5f);
		CHECK(above.position.y == doctest::Approx(10.0f * std::sin(0.5f)));
		CHECK(EditorCamera::GetForward(above).y < 0.0f);

		// and never over the top
		CHECK(EditorCamera::Orbit(pose, {}, 0.0f, 10.0f).pitch < DirectX::XM_PIDIV2);
	}

	TEST_CASE("a pan moves what is ahead with the mouse")
	{
		EditorCameraPose pose;

		// 90 degrees and a window of 100 points: 10 ahead, the window is 20 high
		const EditorCameraPose moved = EditorCamera::Pan(pose, { 10.0f, 5.0f }, 10.0f, DirectX::XM_PIDIV2, 100.0f);

		CHECK(IsNear(moved.position, { -2.0f, 1.0f, 0.0f }));
	}

	TEST_CASE("views along the axes look at the middle of what is shown")
	{
		const EditorSphere sphere = { { 1.0f, 2.0f, 3.0f }, 1.0f };
		const float fov = DirectX::XM_PIDIV2;
		const float distance = 1.0f / std::sin(fov * 0.5f);

		const EditorCameraPose front = EditorCamera::ViewAlong(EditorAxisView::Front, sphere, fov);
		CHECK(IsNear(front.position, { 1.0f, 2.0f, 3.0f - distance }));

		const EditorCameraPose right = EditorCamera::ViewAlong(EditorAxisView::Right, sphere, fov);
		CHECK(IsNear(right.position, { 1.0f + distance, 2.0f, 3.0f }));

		const EditorCameraPose top = EditorCamera::ViewAlong(EditorAxisView::Top, sphere, fov);
		CHECK(top.position.y > 3.0f);
		CHECK(EditorCamera::GetForward(top).y < -0.99f);

		const EditorCameraPose bottom = EditorCamera::ViewAlong(EditorAxisView::Bottom, sphere, fov);
		CHECK(EditorCamera::GetForward(bottom).y > 0.99f);
	}

	TEST_CASE("what is behind or beside the window is out of sight")
	{
		CameraComponent camera;
		camera.view = DirectX::XMMatrixIdentity();
		camera.projection = DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PIDIV2, 1.0f, 0.1f, 100.0f);
		const ScreenView view = ScenePicking::GetView(camera, 500, 500);

		CHECK(EditorCamera::IsInSight(view, { { 0.0f, 0.0f, 10.0f }, 1.0f }));
		CHECK_FALSE(EditorCamera::IsInSight(view, { { 0.0f, 0.0f, -10.0f }, 1.0f }));
		CHECK_FALSE(EditorCamera::IsInSight(view, { { 30.0f, 0.0f, 10.0f }, 1.0f }));
		CHECK_FALSE(EditorCamera::IsInSight(view, { { 9.9f, 0.0f, 10.0f }, 1.0f }));
	}

	TEST_CASE("the wheel changes the speed of the camera within limits")
	{
		CHECK(EditorCamera::ChangeSpeed(8.0f, 1.0f) == doctest::Approx(10.0f));
		CHECK(EditorCamera::ChangeSpeed(10.0f, -1.0f) == doctest::Approx(8.0f));
		CHECK(EditorCamera::ChangeSpeed(8.0f, 1000.0f) == 500.0f);
		CHECK(EditorCamera::ChangeSpeed(8.0f, -1000.0f) == 0.25f);
	}

	TEST_CASE("the grid lies just over the ground with coloured axes and fades out")
	{
		DebugDraw debugDraw;
		EditorGrid::Draw(debugDraw, { 3.3f, 4.0f, -2.7f });
		debugDraw.EndFrame();

		const auto vertices = debugDraw.GetVertices(DebugDepth::Tested);
		REQUIRE(vertices.size() > 1000);
		CHECK(debugDraw.GetDroppedLineCount() == 0);

		bool hasRed = false;
		bool hasBlue = false;
		std::uint32_t faintest = 255;

		for (const DebugVertex& vertex : vertices)
		{
			const float x = vertex.position.x - 3.3f;
			const float z = vertex.position.z + 2.7f;

			// above the floor, by more the further it is, and never by much
			CHECK(vertex.position.y > 0.0f);
			CHECK(vertex.position.y < 0.1f);
			CHECK(std::hypot(x, z) < 52.0f);

			const std::uint32_t red = vertex.color & 0xff;
			const std::uint32_t blue = (vertex.color >> 16) & 0xff;
			faintest = (std::min)(faintest, vertex.color >> 24);

			hasRed = hasRed || (red > 200 && blue < 100 && std::fabs(vertex.position.z) < 0.001f);
			hasBlue = hasBlue || (blue > 200 && red < 100 && std::fabs(vertex.position.x) < 0.001f);
		}

		CHECK(hasRed);
		CHECK(hasBlue);
		CHECK(faintest < 10);

		// from below the ground it is on the other side, and from high up its cells are bigger
		EditorGrid::Draw(debugDraw, { 0.0f, -2.0f, 0.0f });
		debugDraw.EndFrame();
		CHECK(debugDraw.GetVertices(DebugDepth::Tested).front().position.y < 0.0f);

		CHECK(EditorGrid::GetCellSize(3.0f) == 1.0f);
		CHECK(EditorGrid::GetCellSize(-100.0f) == 10.0f);
		CHECK(EditorGrid::GetCellSize(1000.0f) == 100.0f);
	}

	TEST_CASE("an autosave copies unsaved work beside the file and never over it")
	{
		World world;
		const std::filesystem::path file = world.folder.path / "map.scene";
		const std::filesystem::path autosaves = world.folder.path / "Autosave";

		SaveAs(world, file);
		const std::string saved = EditorTest::Read(file);

		EditorAutosave autosave(autosaves);
		const auto update = [&](float seconds)
			{
				world.Frame([&]() { autosave.Update(*world.document, world.folder.path, seconds); });
				autosave.Wait();
			};

		// nothing unsaved
		update(1000.0f);
		CHECK(autosave.GetCopy().empty());

		Make(world, "Box");
		update(10.0f);
		CHECK(autosave.GetCopy().empty());

		update(EditorAutosave::interval);
		REQUIRE_FALSE(autosave.GetCopy().empty());
		CHECK(std::filesystem::exists(autosave.GetCopy()));
		CHECK(EditorTest::Read(file) == saved);
		CHECK(world.document->IsModified());

		// not offered while the editor which made it runs
		CHECK(EditorAutosave::FindRecoveries(autosaves).empty());

		// saved, so there is nothing to keep
		const std::filesystem::path copy = autosave.GetCopy();
		SaveAs(world, file);
		update(0.1f);
		CHECK(autosave.GetCopy().empty());
		CHECK_FALSE(std::filesystem::exists(copy));
	}

	TEST_CASE("the copy of an editor which is gone is restored as unsaved work on its file")
	{
		World world;
		const std::filesystem::path file = world.folder.path / "map.scene";
		const std::filesystem::path autosaves = world.folder.path / "Autosave";

		SaveAs(world, file);
		const std::string saved = EditorTest::Read(file);

		std::string expected;
		const std::uint64_t box = Make(world, "Box");

		{
			EditorAutosave autosave(autosaves);
			world.Frame([&]() { autosave.Write(*world.document, world.folder.path); });
		}

		World other;
		const std::vector<EditorRecovery> recoveries = EditorAutosave::FindRecoveries(autosaves);
		REQUIRE(recoveries.size() == 1);
		CHECK(recoveries.front().original == file);
		CHECK(recoveries.front().project == world.folder.path);

		bool isRestored = false;
		other.Frame([&]() { isRestored = other.document->Restore(recoveries.front().copy, recoveries.front().original, { "a loss" }); });

		REQUIRE(isRestored);
		CHECK(other.document->GetPath() == file);
		CHECK(other.document->IsModified());
		CHECK_FALSE(other.Find(box).IsNull());
		CHECK(other.document->LosesOnSaveTo(file));
		CHECK(EditorTest::Read(file) == saved);

		EditorAutosave::Remove(recoveries.front());
		CHECK(EditorAutosave::FindRecoveries(autosaves).empty());
		CHECK(std::filesystem::is_empty(autosaves));
	}

	TEST_CASE("old copies and more than a few are removed")
	{
		World world;
		const std::filesystem::path autosaves = world.folder.path / "Autosave";

		for (size_t i = 0; i < EditorAutosave::maxKept + 2; i++)
		{
			EditorAutosave autosave(autosaves);
			world.Frame([&]() { autosave.Write(*world.document, world.folder.path); });
		}

		std::vector<EditorRecovery> recoveries = EditorAutosave::FindRecoveries(autosaves);
		CHECK(recoveries.size() == EditorAutosave::maxKept);

		std::filesystem::last_write_time(recoveries.front().copy,
			std::filesystem::file_time_type::clock::now() - EditorAutosave::maxAge - std::chrono::hours(1));

		CHECK(EditorAutosave::FindRecoveries(autosaves).size() == EditorAutosave::maxKept - 1);
	}
}
