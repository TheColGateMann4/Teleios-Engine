// casts, overlaps and penetrations with any shape
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"

#include <doctest/doctest.h>

#include <algorithm>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	constexpr XMFLOAT4 noRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	constexpr XMFLOAT3 right = { 1.0f, 0.0f, 0.0f };
	constexpr XMFLOAT3 down = { 0.0f, -1.0f, 0.0f };

	std::shared_ptr<PhysicsShape> Box(float x = 0.5f, float y = 0.5f, float z = 0.5f)
	{
		return std::make_shared<PhysicsBoxShape>(XMFLOAT3{ x, y, z });
	}

	std::shared_ptr<PhysicsShape> Sphere(float radius = 0.5f)
	{
		return std::make_shared<PhysicsSphereShape>(radius);
	}

	std::shared_ptr<PhysicsShape> Capsule(float radius, float height)
	{
		return std::make_shared<PhysicsCapsuleShape>(radius, height);
	}

	// cube of half size 0.5 with its bottom at the origin
	std::shared_ptr<PhysicsShape> CubeHull()
	{
		std::vector<XMFLOAT3> points;

		for (const float x : { -0.5f, 0.5f })
			for (const float y : { 0.0f, 1.0f })
				for (const float z : { -0.5f, 0.5f })
					points.push_back({ x, y, z });

		return std::make_shared<PhysicsConvexShape>(points);
	}

	// square at y = 0 facing up
	std::shared_ptr<PhysicsShape> Floor(float halfSize)
	{
		const std::vector<XMFLOAT3> vertices = { { -halfSize, 0.0f, -halfSize }, { -halfSize, 0.0f, halfSize }, { halfSize, 0.0f, halfSize }, { halfSize, 0.0f, -halfSize } };
		const std::vector<std::uint32_t> indices = { 0, 1, 2, 0, 2, 3 };

		return std::make_shared<PhysicsMeshShape>(vertices, indices);
	}

	std::shared_ptr<PhysicsShape> Compound(std::initializer_list<std::pair<std::shared_ptr<PhysicsShape>, XMFLOAT3>> parts)
	{
		std::vector<PhysicsCompoundPart> result;

		for (const auto& [shape, position] : parts)
		{
			PhysicsCompoundPart& part = result.emplace_back();
			part.shape = shape;
			part.position = position;
		}

		return std::make_shared<PhysicsCompoundShape>(std::move(result));
	}

	std::unique_ptr<PhysicsBody> CreateStatic(PhysicsWorld& world, std::shared_ptr<const PhysicsShape> shape, XMFLOAT3 position = { 0.0f, 0.0f, 0.0f }, unsigned int layer = 0, bool isTrigger = false)
	{
		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.motionType = PhysicsMotionType::Static;
		description.position = position;
		description.layer = layer;
		description.isTrigger = isTrigger;

		return world.CreateBody(description);
	}

	void CheckVector(const XMFLOAT3& value, float x, float y, float z, float tolerance = 0.01f)
	{
		CHECK(std::fabs(value.x - x) <= tolerance);
		CHECK(std::fabs(value.y - y) <= tolerance);
		CHECK(std::fabs(value.z - z) <= tolerance);
	}

	void CheckDistance(const std::optional<PhysicsRaycastHit>& hit, const PhysicsBody* body, float distance, unsigned int partIndex = 0)
	{
		REQUIRE(hit.has_value());
		CHECK(hit->body == body);
		CHECK(std::fabs(hit->distance - distance) <= 0.01f);
		CHECK(hit->partIndex == partIndex);
	}

	std::vector<PhysicsBody*> GetBodies(const std::vector<PhysicsRaycastHit>& hits)
	{
		std::vector<PhysicsBody*> result;

		for (const PhysicsRaycastHit& hit : hits)
			result.push_back(hit.body);

		return result;
	}

	bool HaveSameBodies(std::vector<PhysicsBody*> found, std::vector<PhysicsBody*> expected)
	{
		std::sort(found.begin(), found.end());
		std::sort(expected.begin(), expected.end());

		return found == expected;
	}

	// moves the shape out by all vectors, a few times
	bool GetsFree(const PhysicsWorld& world, const PhysicsShape& shape, XMFLOAT3 position)
	{
		constexpr float margin = 0.001f;

		for (int i = 0; i < 4; i++)
			for (const PhysicsPenetration& penetration : world.GetPenetrations(shape, position, noRotation))
			{
				position.x += penetration.direction.x * (penetration.depth + margin);
				position.y += penetration.direction.y * (penetration.depth + margin);
				position.z += penetration.direction.z * (penetration.depth + margin);
			}

		return world.OverlapShape(shape, position, noRotation).empty();
	}
}

TEST_SUITE("Physics")
{
	TEST_CASE("Every shape which can move is cast to the expected distance")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const std::unique_ptr<PhysicsBody> wall = CreateStatic(*world, Box(1.0f, 2.0f, 2.0f), { 10.0f, 0.0f, 0.0f }); // face at x = 9

		const auto Cast = [&](const std::shared_ptr<PhysicsShape>& shape, XMFLOAT4 rotation = noRotation)
			{
				return world->ShapeCast(*shape, { 0.0f, 0.0f, 0.0f }, rotation, right, 20.0f);
			};

		CheckDistance(Cast(Box()), wall.get(), 8.5f);
		CheckDistance(Cast(Sphere()), wall.get(), 8.5f);
		CheckDistance(Cast(Capsule(0.5f, 2.0f)), wall.get(), 8.5f);
		CheckDistance(Cast(std::make_shared<PhysicsPyramidShape>(XMFLOAT3{ 0.5f, 0.5f, 0.5f })), wall.get(), 8.5f);
		CheckDistance(Cast(CubeHull()), wall.get(), 8.5f);

		// lying capsule reaches 1 ahead, the box turned by 45 degrees half of its diagonal
		const float half = std::sqrt(0.5f);
		CheckDistance(Cast(Capsule(0.5f, 2.0f), { 0.0f, 0.0f, half, half }), wall.get(), 8.0f);
		CheckDistance(Cast(Box(), { 0.0f, std::sin(DirectX::XM_PI / 8.0f), 0.0f, std::cos(DirectX::XM_PI / 8.0f) }), wall.get(), 9.0f - std::sqrt(0.5f));

		// the second part is ahead
		CheckDistance(Cast(Compound({ { Sphere(), { 0.0f, 0.0f, 0.0f } }, { Box(), { 2.0f, 0.0f, 0.0f } } })), wall.get(), 6.5f);
		CheckDistance(Cast(Compound({ { Box(), { 2.0f, 0.0f, 0.0f } }, { Sphere(), { 0.0f, 0.0f, 0.0f } } })), wall.get(), 6.5f);

		CHECK_FALSE(world->ShapeCast(*Box(), { 0.0f, 0.0f, 0.0f }, noRotation, right, 8.0f).has_value());
	}

	TEST_CASE("Casts give the part of mesh, convex and compound bodies")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const std::unique_ptr<PhysicsBody> mesh = CreateStatic(*world, Floor(1.0f), { -10.0f, 0.0f, 0.0f });
		const std::unique_ptr<PhysicsBody> convex = CreateStatic(*world, CubeHull(), { -5.0f, 0.0f, 0.0f });
		const std::unique_ptr<PhysicsBody> compound = CreateStatic(*world, Compound({ { Box(), { 0.0f, 0.0f, 0.0f } }, { Box(), { 3.0f, 0.0f, 0.0f } }, { Floor(1.0f), { 6.0f, 0.0f, 0.0f } } }));

		const auto Check = [&](float x, const PhysicsBody* body, float height, unsigned int partIndex)
			{
				CheckDistance(world->ShapeCast(*Sphere(), { x, 3.0f, 0.0f }, noRotation, down, 10.0f), body, 2.5f - height, partIndex);
				CheckDistance(world->SphereCast({ x, 3.0f, 0.0f }, 0.5f, down, 10.0f), body, 2.5f - height, partIndex);
				CheckDistance(world->Raycast({ x, 3.0f, 0.0f }, down, 10.0f), body, 3.0f - height, partIndex);

				const std::vector<PhysicsRaycastHit> all = world->ShapeCastAll(*Sphere(), { x, 3.0f, 0.0f }, noRotation, down, 10.0f);
				REQUIRE(all.size() == 1);
				CHECK(all[0].partIndex == partIndex);

				CHECK(world->OverlapShape(*Box(), { x, height, 0.0f }, noRotation) == std::vector<PhysicsBody*>{ const_cast<PhysicsBody*>(body) });
			};

		Check(-10.0f, mesh.get(), 0.0f, 0);
		Check(-5.0f, convex.get(), 1.0f, 0);
		Check(0.0f, compound.get(), 0.5f, 0);
		Check(3.0f, compound.get(), 0.5f, 1);
		Check(6.0f, compound.get(), 0.0f, 2);
	}

	TEST_CASE("A cast which starts inside of a shape hits it at distance 0")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const std::unique_ptr<PhysicsBody> body = CreateStatic(*world, Box(2.0f, 2.0f, 2.0f));
		const XMFLOAT3 position = { 0.5f, 0.25f, 0.0f };

		for (const std::shared_ptr<PhysicsShape>& shape : { Box(), Sphere(), Capsule(0.3f, 1.0f), CubeHull(), Compound({ { Sphere(), { 1.0f, 0.0f, 0.0f } } }) })
		{
			const std::optional<PhysicsRaycastHit> hit = world->ShapeCast(*shape, position, noRotation, right, 10.0f);

			CheckDistance(hit, body.get(), 0.0f);
			CheckVector(hit->point, position.x, position.y, position.z);
			CheckVector(hit->normal, -1.0f, 0.0f, 0.0f);

			const std::vector<PhysicsRaycastHit> all = world->ShapeCastAll(*shape, position, noRotation, right, 10.0f);
			REQUIRE(all.size() == 1);
			CHECK(all[0].distance == 0.0f);
			CheckVector(all[0].point, position.x, position.y, position.z);
		}
	}

	TEST_CASE("Casts give every body once, sorted by distance")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const std::unique_ptr<PhysicsBody> simple = CreateStatic(*world, Box(), { 12.0f, 0.0f, 0.0f });
		const std::unique_ptr<PhysicsBody> compound = CreateStatic(*world, Compound({ { Box(), { 8.0f, 0.0f, 0.0f } }, { Box(), { 5.0f, 0.0f, 0.0f } } }));
		const std::vector<PhysicsBody*> expected = { compound.get(), simple.get() };

		const std::vector<PhysicsRaycastHit> rays = world->RaycastAll({ 0.0f, 0.0f, 0.0f }, right, 30.0f);
		CHECK(GetBodies(rays) == expected);
		REQUIRE(rays.size() == 2);
		CHECK(rays[0].distance == doctest::Approx(4.5f));
		CHECK(rays[0].partIndex == 1);
		CHECK(rays[1].distance == doctest::Approx(11.5f));

		const std::shared_ptr<PhysicsShape> shape = Compound({ { Sphere(), { 0.0f, 0.0f, 0.0f } }, { Sphere(), { 1.0f, 0.0f, 0.0f } } });
		const std::vector<PhysicsRaycastHit> casts = world->ShapeCastAll(*shape, { 0.0f, 0.0f, 0.0f }, noRotation, right, 30.0f);
		CHECK(GetBodies(casts) == expected);
		REQUIRE(casts.size() == 2);
		CHECK(std::fabs(casts[0].distance - 3.0f) <= 0.01f);
		CHECK(casts[0].partIndex == 1);
		CHECK(std::fabs(casts[1].distance - 10.0f) <= 0.01f);
	}

	TEST_CASE("Every query follows the layer mask, triggers and the ignored body")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const std::unique_ptr<PhysicsBody> first = CreateStatic(*world, Box(), { 0.0f, 0.0f, 0.0f }, 3);
		const std::unique_ptr<PhysicsBody> trigger = CreateStatic(*world, Box(), { 2.0f, 0.0f, 0.0f }, 0, true);
		const std::unique_ptr<PhysicsBody> last = CreateStatic(*world, Box(), { 4.0f, 0.0f, 0.0f });

		const auto Check = [&](const PhysicsQueryFilter& filter, const std::vector<PhysicsBody*>& expected)
			{
				const XMFLOAT3 start = { -5.0f, 0.0f, 0.0f };
				const XMFLOAT3 middle = { 2.0f, 0.0f, 0.0f };
				const std::shared_ptr<PhysicsShape> probe = Sphere(0.25f);
				const std::shared_ptr<PhysicsShape> region = Box(3.0f, 0.4f, 0.4f);

				for (const std::optional<PhysicsRaycastHit>& hit : { world->Raycast(start, right, 20.0f, filter), world->SphereCast(start, 0.25f, right, 20.0f, filter), world->ShapeCast(*probe, start, noRotation, right, 20.0f, filter) })
				{
					REQUIRE(hit.has_value());
					CHECK(hit->body == expected.front());
				}

				CHECK(GetBodies(world->RaycastAll(start, right, 20.0f, filter)) == expected);
				CHECK(GetBodies(world->ShapeCastAll(*probe, start, noRotation, right, 20.0f, filter)) == expected);

				CHECK(HaveSameBodies(world->OverlapShape(*region, middle, noRotation, filter), expected));
				CHECK(HaveSameBodies(world->OverlapSphere(middle, 3.0f, filter), expected));
				CHECK(HaveSameBodies(world->OverlapBox(middle, { 3.0f, 0.4f, 0.4f }, noRotation, filter), expected));

				std::vector<PhysicsBody*> penetrated;

				for (const PhysicsPenetration& penetration : world->GetPenetrations(*region, middle, noRotation, filter))
					penetrated.push_back(penetration.body);

				CHECK(HaveSameBodies(penetrated, expected));
			};

		PhysicsQueryFilter filter;
		Check(filter, { first.get(), last.get() });

		filter.includeTriggers = true;
		Check(filter, { first.get(), trigger.get(), last.get() });

		filter.includeTriggers = false;
		filter.layerMask = ~(1u << 3);
		Check(filter, { last.get() });

		filter.layerMask = 0xFFFFFFFF;
		filter.ignoredBody = first.get();
		Check(filter, { last.get() });

		filter.includeTriggers = true;
		Check(filter, { trigger.get(), last.get() });
	}

	TEST_CASE("Penetrations push a shape out of a floor box and a mesh floor")
	{
		for (const std::shared_ptr<PhysicsShape>& floor : { Box(10.0f, 0.5f, 10.0f), Floor(10.0f) })
		{
			const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
			const float floorHeight = floor->GetType() == PhysicsShapeType::Box ? -0.5f : 0.0f;
			const std::unique_ptr<PhysicsBody> body = CreateStatic(*world, floor, { 0.0f, floorHeight, 0.0f });

			// each of them is 0.1 deep
			const std::pair<std::shared_ptr<PhysicsShape>, float> shapes[] = { { Box(), 0.4f }, { Sphere(), 0.4f }, { Capsule(0.3f, 1.4f), 0.6f } };

			for (const auto& [shape, height] : shapes)
			{
				const XMFLOAT3 position = { 1.0f, height, 0.5f };
				const std::vector<PhysicsPenetration> penetrations = world->GetPenetrations(*shape, position, noRotation);

				REQUIRE(penetrations.size() == 1);
				CHECK(penetrations[0].body == body.get());
				CHECK(std::fabs(penetrations[0].depth - 0.1f) <= 0.01f);
				CheckVector(penetrations[0].direction, 0.0f, 1.0f, 0.0f);
				CHECK(GetsFree(*world, *shape, position));
			}
		}
	}

	TEST_CASE("Penetrations push a shape out of a corner, the deepest first")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const std::unique_ptr<PhysicsBody> sideWall = CreateStatic(*world, Box(0.5f, 5.0f, 5.0f), { -0.5f, 0.0f, 0.0f });
		const std::unique_ptr<PhysicsBody> backWall = CreateStatic(*world, Box(5.0f, 5.0f, 0.5f), { 0.0f, 0.0f, -0.5f });

		const std::pair<std::shared_ptr<PhysicsShape>, XMFLOAT3> shapes[] = { { Box(), { 0.4f, 1.0f, 0.3f } }, { Sphere(), { 0.4f, 1.0f, 0.3f } }, { Capsule(0.3f, 1.4f), { 0.2f, 1.0f, 0.1f } } };

		for (const auto& [shape, position] : shapes)
		{
			const std::vector<PhysicsPenetration> penetrations = world->GetPenetrations(*shape, position, noRotation);

			REQUIRE(penetrations.size() == 2);
			CHECK(penetrations[0].body == backWall.get());
			CHECK(std::fabs(penetrations[0].depth - 0.2f) <= 0.01f);
			CheckVector(penetrations[0].direction, 0.0f, 0.0f, 1.0f);
			CHECK(penetrations[1].body == sideWall.get());
			CHECK(std::fabs(penetrations[1].depth - 0.1f) <= 0.01f);
			CheckVector(penetrations[1].direction, 1.0f, 0.0f, 0.0f);
			CHECK(GetsFree(*world, *shape, position));
		}
	}

	TEST_CASE("Penetrations list each part of a body once and leave out touching ones")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const std::unique_ptr<PhysicsBody> floor = CreateStatic(*world, Compound({ { Box(2.0f, 0.5f, 2.0f), { -2.0f, -0.5f, 0.0f } }, { Box(2.0f, 0.5f, 2.0f), { 2.0f, -0.5f, 0.0f } } }));

		const std::vector<PhysicsPenetration> both = world->GetPenetrations(*Box(), { 0.0f, 0.4f, 0.0f }, noRotation);
		REQUIRE(both.size() == 2);
		CHECK(both[0].partIndex != both[1].partIndex);

		// both spheres are in the second part, the second one deeper
		const std::shared_ptr<PhysicsShape> spheres = Compound({ { Sphere(), { 0.0f, 0.0f, 0.0f } }, { Sphere(), { 1.0f, -0.1f, 0.0f } } });
		const std::vector<PhysicsPenetration> deepest = world->GetPenetrations(*spheres, { 1.5f, 0.4f, 0.0f }, noRotation);
		REQUIRE(deepest.size() == 1);
		CHECK(deepest[0].partIndex == 1);
		CHECK(std::fabs(deepest[0].depth - 0.2f) <= 0.01f);

		CHECK(world->GetPenetrations(*Box(), { 2.0f, 0.5f, 0.0f }, noRotation).empty());
		CHECK(world->GetPenetrations(*Box(), { 2.0f, 2.0f, 0.0f }, noRotation).empty());
	}

	TEST_CASE("A triangle mesh can't be the shape of a query")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };

		for (const std::shared_ptr<PhysicsShape>& shape : { Floor(1.0f), Compound({ { Box(), position }, { Floor(1.0f), position } }) })
		{
			CHECK_THROWS(world->ShapeCast(*shape, position, noRotation, right, 1.0f));
			CHECK_THROWS(world->ShapeCastAll(*shape, position, noRotation, right, 1.0f));
			CHECK_THROWS(world->OverlapShape(*shape, position, noRotation));
			CHECK_THROWS(world->GetPenetrations(*shape, position, noRotation));
		}
	}

	TEST_CASE("An overlap with many bodies lists each once")
	{
		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create();
		const std::shared_ptr<PhysicsShape> pair = Compound({ { Box(), { 0.0f, 0.0f, 0.0f } }, { Box(), { 0.0f, 1.0f, 0.0f } } });

		std::vector<std::unique_ptr<PhysicsBody>> bodies;
		std::vector<PhysicsBody*> expected;

		for (int i = 0; i < 500; i++)
		{
			bodies.push_back(CreateStatic(*world, pair, { static_cast<float>(i) * 2.0f, 0.0f, 0.0f }));
			expected.push_back(bodies.back().get());
		}

		const std::shared_ptr<PhysicsShape> shape = Compound({ { Box(600.0f, 2.0f, 1.0f), { 0.0f, 0.0f, 0.0f } }, { Box(600.0f, 2.0f, 1.0f), { 0.0f, 0.5f, 0.0f } } });

		CHECK(HaveSameBodies(world->OverlapShape(*shape, { 500.0f, 0.0f, 0.0f }, noRotation), expected));
		CHECK(HaveSameBodies(world->OverlapBox({ 500.0f, 0.0f, 0.0f }, { 600.0f, 2.0f, 1.0f }, noRotation), expected));
	}
}
