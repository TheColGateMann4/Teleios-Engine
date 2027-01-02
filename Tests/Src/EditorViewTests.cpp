// what an editor needs: updates without simulation, rays from the screen and picking
#include "TestApplication.h"

#include "Scene/ScenePicking.h"
#include "Scene/MeshGeometry.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Physics/PhysicsShape.h"
#include "Terrain/TerrainQueries.h"

#include <doctest/doctest.h>

#include <cmath>

namespace
{
	constexpr float frame = 1.0f / 60.0f;

	class EditorApplication : public TestApplication
	{
	public:
		using HeadlessApplication::SetSimulating;
		using HeadlessApplication::IsSimulating;
	};

	// a camera at the position which looks along +Z
	ScreenView CreateView(DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f }, DirectX::XMFLOAT2 size = { 800.0f, 600.0f })
	{
		CameraComponent camera;
		camera.view = DirectX::XMMatrixTranslation(-position.x, -position.y, -position.z);
		camera.projection = DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PIDIV2, size.x / size.y, 0.1f, 400.0f);

		return ScenePicking::GetView(camera, static_cast<unsigned int>(size.x), static_cast<unsigned int>(size.y));
	}

	void CheckNear(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT3& expected, float tolerance = 0.001f)
	{
		CHECK(value.x == doctest::Approx(expected.x).epsilon(tolerance).scale(1.0));
		CHECK(value.y == doctest::Approx(expected.y).epsilon(tolerance).scale(1.0));
		CHECK(value.z == doctest::Approx(expected.z).epsilon(tolerance).scale(1.0));
	}

	// where the ray is at that depth
	DirectX::XMFLOAT3 AtDepth(const PickRay& ray, float z)
	{
		const float distance = (z - ray.origin.z) / ray.direction.z;

		return { ray.origin.x + ray.direction.x * distance, ray.origin.y + ray.direction.y * distance, z };
	}

	Entity CreatePrimitive(TestApplication& app, const std::string& name, DirectX::XMFLOAT3 position, const PrimitiveDescription& primitive = {})
	{
		const Entity entity = app.CreateEntityAt(name, position);

		MeshSource source;
		source.primitive = primitive;
		app.scene.GetRegistry().Add<MeshSourceComponent>(entity).meshes.push_back(source);

		return entity;
	}
}

TEST_SUITE("EditorView")
{
	TEST_CASE("a ray starts on the near plane and goes through the point of the window")
	{
		const ScreenView view = CreateView({ 1.0f, 2.0f, 3.0f });

		const PickRay center = ScenePicking::GetRay(view, { 400.0f, 300.0f });
		CheckNear(center.origin, { 1.0f, 2.0f, 3.1f });
		CheckNear(center.direction, { 0.0f, 0.0f, 1.0f });

		// 90 degrees from top to bottom, so at depth 10 the window is 20 high and 4:3 as wide
		const float width = 40.0f / 3.0f;
		CheckNear(AtDepth(ScenePicking::GetRay(view, { 0.0f, 0.0f }), 13.0f), { 1.0f - width, 12.0f, 13.0f });
		CheckNear(AtDepth(ScenePicking::GetRay(view, { 800.0f, 0.0f }), 13.0f), { 1.0f + width, 12.0f, 13.0f });
		CheckNear(AtDepth(ScenePicking::GetRay(view, { 0.0f, 600.0f }), 13.0f), { 1.0f - width, -8.0f, 13.0f });
		CheckNear(AtDepth(ScenePicking::GetRay(view, { 800.0f, 600.0f }), 13.0f), { 1.0f + width, -8.0f, 13.0f });

		CHECK_THROWS(ScenePicking::GetRay(ScreenView{}, { 0.0f, 0.0f }));
	}

	TEST_CASE("screen and world agree, also with a projection whose middle is off center")
	{
		ScreenView view = CreateView({ -2.0f, 1.0f, 0.0f });
		DirectX::XMStoreFloat4x4(&view.view, DirectX::XMMatrixLookAtLH(DirectX::XMVectorSet(-2.0f, 1.0f, 0.0f, 1.0f),
			DirectX::XMVectorSet(3.0f, -1.0f, 7.0f, 1.0f), DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));

		for (const bool isOffCenter : { false, true })
		{
			if (isOffCenter)
				DirectX::XMStoreFloat4x4(&view.projection, DirectX::XMMatrixPerspectiveOffCenterLH(-0.05f, 0.25f, -0.02f, 0.08f, 0.1f, 100.0f));

			for (const DirectX::XMFLOAT2 point : { DirectX::XMFLOAT2{ 0.0f, 0.0f }, { 400.0f, 300.0f }, { 799.0f, 17.0f }, { 123.0f, 599.0f } })
			{
				const PickRay ray = ScenePicking::GetRay(view, point);
				const DirectX::XMFLOAT3 position = { ray.origin.x + ray.direction.x * 5.0f, ray.origin.y + ray.direction.y * 5.0f,
					ray.origin.z + ray.direction.z * 5.0f };

				const std::optional<DirectX::XMFLOAT3> screen = ScenePicking::ToScreen(view, position);
				REQUIRE(screen);
				CHECK(screen->x == doctest::Approx(point.x).epsilon(0.001).scale(100.0));
				CHECK(screen->y == doctest::Approx(point.y).epsilon(0.001).scale(100.0));
				CHECK(screen->z > 0.0f);
			}
		}
	}

	TEST_CASE("nothing behind the camera is on the screen, and sizes follow the depth")
	{
		const ScreenView view = CreateView();

		CHECK_FALSE(ScenePicking::ToScreen(view, { 0.0f, 0.0f, -5.0f }));
		CHECK_FALSE(ScenePicking::ToScreen(view, { 0.0f, 0.0f, 0.05f }));
		CHECK(ScenePicking::ToScreen(view, { 0.0f, 0.0f, 10.0f })->z == doctest::Approx(10.0f));

		// 600 pixels are 20 at depth 10
		CHECK(ScenePicking::GetWorldSize(view, { 3.0f, 0.0f, 10.0f }, 30.0f) == doctest::Approx(1.0f));
		CHECK(ScenePicking::GetWorldSize(view, { 0.0f, 0.0f, -10.0f }, 30.0f) == 0.0f);
	}

	TEST_CASE("rays hit boxes and spheres from outside and inside")
	{
		const PickRay ray{ { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } };

		const auto box = ScenePicking::IntersectBox(ray, BoundingBox({ 2.0f, -1.0f, -1.0f }, { 3.0f, 1.0f, 1.0f }));
		REQUIRE(box);
		CHECK(box->distance == doctest::Approx(2.0f));
		CheckNear(*box->normal, { -1.0f, 0.0f, 0.0f });

		const auto inside = ScenePicking::IntersectBox(ray, BoundingBox({ -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f }));
		REQUIRE(inside);
		CHECK(inside->distance == 0.0f);
		CHECK_FALSE(inside->normal);

		CHECK_FALSE(ScenePicking::IntersectBox(ray, BoundingBox({ -3.0f, -1.0f, -1.0f }, { -2.0f, 1.0f, 1.0f })));
		CHECK_FALSE(ScenePicking::IntersectBox(ray, BoundingBox({ 2.0f, 2.0f, -1.0f }, { 3.0f, 3.0f, 1.0f })));
		CHECK_FALSE(ScenePicking::IntersectBox(ray, BoundingBox()));

		const auto sphere = ScenePicking::IntersectSphere(ray, { 5.0f, 0.0f, 0.0f }, 1.0f);
		REQUIRE(sphere);
		CHECK(sphere->distance == doctest::Approx(4.0f));
		CheckNear(*sphere->normal, { -1.0f, 0.0f, 0.0f });
		CHECK(ScenePicking::IntersectSphere(ray, { 0.5f, 0.0f, 0.0f }, 1.0f)->distance == 0.0f);
		CHECK_FALSE(ScenePicking::IntersectSphere(ray, { -5.0f, 0.0f, 0.0f }, 1.0f));
		CHECK_FALSE(ScenePicking::IntersectSphere(ray, { 5.0f, 2.0f, 0.0f }, 1.0f));
	}

	TEST_CASE("triangles are hit from both sides, placed by their transform")
	{
		const DirectX::XMFLOAT3 positions[] = { { -1.0f, -1.0f, 0.0f }, { -1.0f, 1.0f, 0.0f }, { 1.0f, -1.0f, 0.0f } };
		const std::uint32_t indices[] = { 0, 1, 2 };
		const DirectX::XMMATRIX transform = DirectX::XMMatrixScaling(4.0f, 2.0f, 1.0f) * DirectX::XMMatrixTranslation(0.0f, 0.0f, 6.0f);

		for (const float side : { 1.0f, -1.0f })
		{
			const PickRay ray{ { -2.0f, -1.0f, 6.0f - 5.0f * side }, { 0.0f, 0.0f, side } };
			const auto hit = ScenePicking::IntersectTriangles(ray, positions, indices, transform);

			REQUIRE(hit);
			CHECK(hit->distance == doctest::Approx(5.0f));
			CheckNear(*hit->normal, { 0.0f, 0.0f, -side });
		}

		// inside of the box around it, but beside the triangle
		CHECK_FALSE(ScenePicking::IntersectTriangles({ { 3.0f, 1.5f, 0.0f }, { 0.0f, 0.0f, 1.0f } }, positions, indices, transform));
		CHECK_FALSE(ScenePicking::IntersectTriangles({ { -2.0f, -1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } }, positions, indices,
			DirectX::XMMatrixScaling(0.0f, 1.0f, 1.0f)));
	}

	TEST_CASE("terrain is hit on the triangles of its collider")
	{
		TerrainTileData tile = TerrainTileData::Create(32.0f, 33, 0.0f, 20.0f);

		for (std::uint32_t z = 0; z < 33; z++)
			for (std::uint32_t x = 0; x < 33; x++)
				tile.SetSampleHeight(x, z, 4.0f + std::sin(static_cast<float>(x) * 0.7f) * 2.0f + std::cos(static_cast<float>(z) * 0.9f) * 2.0f);

		const DirectX::XMFLOAT3 corner = { 10.0f, -3.0f, 20.0f };

		// down and across many cells, in all directions
		for (const DirectX::XMFLOAT3 towards : { DirectX::XMFLOAT3{ 1.0f, -0.3f, 0.4f }, { -0.2f, -0.5f, -1.0f }, { 0.0f, -1.0f, 0.0f }, { -1.0f, -0.4f, 0.9f } })
		{
			PickRay ray;
			ray.origin = { corner.x + 16.3f - towards.x * 8.0f, corner.y + 5.0f - towards.y * 20.0f, corner.z + 15.7f - towards.z * 8.0f };
			DirectX::XMStoreFloat3(&ray.direction, DirectX::XMVector3Normalize(DirectX::XMLoadFloat3(&towards)));

			const auto hit = ScenePicking::IntersectTerrain(ray, tile, corner);
			REQUIRE(hit);

			const float x = ray.origin.x + ray.direction.x * hit->distance - corner.x;
			const float y = ray.origin.y + ray.direction.y * hit->distance - corner.y;
			const float z = ray.origin.z + ray.direction.z * hit->distance - corner.z;
			CHECK(y == doctest::Approx(*TerrainQueries::GetHeight(tile, x, z)).epsilon(0.001).scale(1.0));
			CHECK(hit->normal->y > 0.0f);

			// nothing of the ground is before it
			for (float distance = 0.0f; distance < hit->distance - 0.05f; distance += 0.05f)
			{
				const std::optional<float> height = TerrainQueries::GetHeight(tile, ray.origin.x + ray.direction.x * distance - corner.x,
					ray.origin.z + ray.direction.z * distance - corner.z);

				if (height)
					REQUIRE(ray.origin.y + ray.direction.y * distance - corner.y > *height - 0.001f);
			}
		}

		const PickRay down{ { corner.x + 5.5f, 30.0f, corner.z + 7.5f }, { 0.0f, -1.0f, 0.0f } };
		CHECK(ScenePicking::IntersectTerrain(down, tile, corner));

		tile.SetHole(5, 7, true);
		CHECK_FALSE(ScenePicking::IntersectTerrain(down, tile, corner));

		CHECK_FALSE(ScenePicking::IntersectTerrain({ { 0.0f, 30.0f, 0.0f }, { 0.0f, -1.0f, 0.0f } }, tile, corner));
		CHECK_FALSE(ScenePicking::IntersectTerrain({ { corner.x + 5.5f, 30.0f, corner.z + 9.5f }, { 0.0f, 1.0f, 0.0f } }, tile, corner));
	}

	TEST_CASE("picking gives the nearest first, with what is known of each hit")
	{
		TestApplication app;

		const Entity farBox = CreatePrimitive(app, "Far", { 0.0f, 0.0f, 20.0f });
		const Entity nearSphere = CreatePrimitive(app, "Near", { 0.0f, 0.0f, 10.0f }, { .type = PrimitiveType::Sphere, .radius = 1.0f });

		MeshGeometryDescription description;
		description.vertices.resize(3);
		description.vertices[0].position = { -1.0f, -1.0f, 0.0f };
		description.vertices[1].position = { 0.0f, 1.0f, 0.0f };
		description.vertices[2].position = { 1.0f, -1.0f, 0.0f };
		description.indices = { 0, 1, 2 };

		const Entity generated = app.CreateEntityAt("Generated", { 0.0f, 0.0f, 15.0f });
		MeshSource source;
		source.type = MeshSourceType::Generated;
		source.geometry = MeshGeometry::Create(description);
		app.scene.GetRegistry().Add<MeshSourceComponent>(generated).meshes.push_back(source);

		const Entity empty = app.CreateEntityAt("Empty", { 0.0f, 0.0f, 30.0f });

		// a light shows only a ball, which is picked as a marker
		const Entity light = app.CreateEntityAt("Light", { 0.0f, 0.0f, 40.0f });
		source = {};
		source.type = MeshSourceType::LightSphere;
		app.scene.GetRegistry().Add<MeshSourceComponent>(light).meshes.push_back(source);

		// where the camera is, and behind it
		app.CreateEntityAt("AtCamera", { 0.0f, 0.0f, 0.0f });
		app.CreateEntityAt("Behind", { 0.0f, 0.0f, -10.0f });

		const Entity destroyed = CreatePrimitive(app, "Destroyed", { 0.0f, 0.0f, 5.0f });
		app.Initialize();
		app.scene.DestroyEntity(destroyed);

		ScenePicker picker;
		const ScreenView view = CreateView();
		const DirectX::XMFLOAT2 middle = { 400.0f, 300.0f };

		std::vector<PickHit> hits = picker.Pick(app.scene, view, middle);
		REQUIRE(hits.size() == 5);

		const Entity order[] = { nearSphere, generated, farBox, empty, light };
		const float distances[] = { 8.9f, 14.9f, 19.4f };

		for (std::size_t i = 0; i < hits.size(); i++)
		{
			CHECK(hits[i].entity == order[i]);
			CHECK(hits[i].accuracy == (i < 3 ? PickAccuracy::Triangle : PickAccuracy::Marker));
			CHECK(hits[i].normal.has_value() == (i < 3));

			if (i < 3)
				CHECK(hits[i].distance == doctest::Approx(distances[i]).epsilon(0.01));
		}

		CheckNear(hits[2].point, { 0.0f, 0.0f, 19.5f });
		CheckNear(*hits[2].normal, { 0.0f, 0.0f, -1.0f });

		// the marker keeps its size on the screen: 12 pixels beside the middle it ends, whatever the depth is
		const auto isHit = [&](Entity entity, float x)
			{
				return std::ranges::contains(picker.Pick(app.scene, view, { x, 300.0f }), entity, &PickHit::entity);
			};

		CHECK(isHit(light, 411.0f));
		CHECK_FALSE(isHit(light, 413.5f));
		CHECK(isHit(empty, 411.0f));
		CHECK_FALSE(isHit(empty, 413.5f));

		PickOptions options;
		options.markerRadius = 0.0f;
		CHECK(picker.Pick(app.scene, view, middle, options).size() == 3);

		options.isPickable = [&](Entity entity) { return entity != nearSphere; };
		CHECK(picker.Pick(app.scene, view, middle, options).front().entity == generated);
	}

	TEST_CASE("picking terrain takes the position of its entity")
	{
		TestApplication app;

		const Entity ground = app.CreateEntityAt("Ground", { -16.0f, -5.0f, 0.0f });
		app.scene.AddTerrain(ground, std::make_shared<const TerrainTileData>(TerrainTileData::Create(32.0f, 33, 2.0f, 10.0f)));
		app.Initialize();

		ScenePicker picker;

		// down from the middle of the window
		const std::vector<PickHit> hits = picker.Pick(app.scene, CreateView(), { 400.0f, 450.0f });
		REQUIRE(hits.size() == 1);
		CHECK(hits[0].entity == ground);
		CHECK(hits[0].accuracy == PickAccuracy::Triangle);
		CheckNear(hits[0].point, { 0.0f, -3.0f, 6.0f });
		CheckNear(*hits[0].normal, { 0.0f, 1.0f, 0.0f });
	}

	TEST_CASE("without simulation nothing runs, time stands still and resuming doesn't catch up")
	{
		EditorApplication app;

		unsigned int fixedSteps = 0;
		unsigned int updates = 0;
		unsigned int lateUpdates = 0;
		unsigned int normalSystems = 0;
		unsigned int lateSystems = 0;
		unsigned int timers = 0;

		app.fixedUpdate = [&](float) { fixedSteps++; };
		app.update = [&](float) { updates++; };
		app.lateUpdate = [&](float) { lateUpdates++; };
		app.scene.AddSystem(UpdateStage::Normal, "normal", [&](Scene&, float) { normalSystems++; });
		app.scene.AddSystem(UpdateStage::Late, "late", [&](Scene&, float) { lateSystems++; });
		app.Initialize();
		app.scene.SetTimeout(0.5f, [&]() { timers++; });

		app.audio->GetMasterBus().SetMuted(false);
		app.SetSimulating(false);
		CHECK_FALSE(app.IsSimulating());
		CHECK(app.audio->GetMasterBus().IsMuted());

		for (int i = 0; i < 120; i++)
			app.Step(frame);

		CHECK(fixedSteps == 0);
		CHECK(normalSystems == 0);
		CHECK(lateSystems == 0);
		CHECK(timers == 0);
		CHECK(updates == 120);
		CHECK(lateUpdates == 120);

		app.SetSimulating(true);
		CHECK_FALSE(app.audio->GetMasterBus().IsMuted());

		app.Step(frame);

		CHECK(fixedSteps <= 2);
		CHECK(normalSystems == 1);
		CHECK(lateSystems == 1);
		CHECK(timers == 0);

		// what was muted before stays so
		app.audio->GetMasterBus().SetMuted(true);
		app.SetSimulating(false);
		app.SetSimulating(true);
		CHECK(app.audio->GetMasterBus().IsMuted());
	}

	TEST_CASE("bodies follow entities which are moved without simulation and keep their velocities")
	{
		EditorApplication app;

		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f });

		const Entity box = app.CreateEntityAt("Box", { 0.0f, 10.0f, 0.0f });
		app.scene.AddPhysicsBody(box, *app.physics, description).body->SetLinearVelocity({ 1.0f, 0.0f, 0.0f });

		description.motionType = PhysicsMotionType::Static;
		const Entity wall = app.CreateEntityAt("Wall", { 20.0f, 0.0f, 0.0f });
		app.scene.AddPhysicsBody(wall, *app.physics, description);

		const auto getBody = [&](Entity entity) -> PhysicsBody& { return *app.scene.GetRegistry().Get<PhysicsComponent>(entity).body; };

		app.SetSimulating(false);
		app.Step(frame);

		// nothing was moved, so nothing changes
		CheckNear(getBody(box).GetPose().position, { 0.0f, 10.0f, 0.0f });
		CheckNear(getBody(box).GetLinearVelocity(), { 1.0f, 0.0f, 0.0f });

		// as an editor does it, in the update of a frame
		app.update = [&](float)
			{
				app.GetTransform(box).SetPosition({ 3.0f, 4.0f, 5.0f });
				app.GetTransform(wall).SetEulerRotation({ 0.0f, 1.0f, 0.0f });
				app.GetTransform(wall).SetPosition({ 25.0f, 0.0f, 0.0f });
			};
		app.Step(frame);
		app.update = nullptr;

		CheckNear(getBody(box).GetPose().position, { 3.0f, 4.0f, 5.0f });
		CheckNear(getBody(box).GetLinearVelocity(), { 1.0f, 0.0f, 0.0f });
		CheckNear(getBody(wall).GetPose().position, { 25.0f, 0.0f, 0.0f });
		CHECK(getBody(wall).GetPose().rotation.y == doctest::Approx(std::sin(0.5f)));
		CHECK(app.physics->Raycast({ 25.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f));

		// outside of the update it is done by hand
		app.GetTransform(box).SetPosition({ -3.0f, 8.0f, 0.0f });
		app.scene.MoveBodiesToEntities();
		CheckNear(getBody(box).GetPose().position, { -3.0f, 8.0f, 0.0f });

		// right before resuming, without a step in between
		app.GetTransform(box).SetPosition({ -6.0f, 8.0f, 0.0f });
		app.SetSimulating(true);
		app.Step(frame);

		CHECK(app.GetTransform(box).GetPosition().x == doctest::Approx(-6.0f).epsilon(0.02));
		CHECK(app.GetTransform(box).GetPosition().y == doctest::Approx(8.0f).epsilon(0.02));
	}
}
