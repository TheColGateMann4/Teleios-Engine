// entities, components and the hierarchy, without anything which needs a GPU
#include "Error/ErrorHandler.h"
#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <random>

namespace
{
	struct ValueComponent
	{
		float value = 0.0f;
	};

	struct TagComponent
	{

	};

	// calculated from position, rotation and scale alone, without the matrices of the engine
	DirectX::XMMATRIX ExpectedWorldMatrix(const Registry& registry, Entity entity)
	{
		const TransformComponent& transform = registry.Get<TransformComponent>(entity);
		const DirectX::XMFLOAT3 position = transform.GetPosition();
		const DirectX::XMFLOAT3 scale = transform.GetScale();

		const DirectX::XMMATRIX local =
			DirectX::XMMatrixScaling(scale.x, scale.y, scale.z) *
			DirectX::XMMatrixRotationQuaternion(transform.GetQuaternionRotation()) *
			DirectX::XMMatrixTranslation(position.x, position.y, position.z);

		const Entity parent = registry.Get<HierarchyComponent>(entity).parent;

		return parent.IsNull() ? local : local * ExpectedWorldMatrix(registry, parent);
	}

	float LargestDifference(DirectX::XMMATRIX first, DirectX::XMMATRIX second)
	{
		float difference = 0.0f;

		for (unsigned int row = 0; row < 4; row++)
			for (unsigned int column = 0; column < 4; column++)
				difference = std::max(difference, std::fabs(DirectX::XMVectorGetByIndex(first.r[row], column) - DirectX::XMVectorGetByIndex(second.r[row], column)));

		return difference;
	}

	bool Contains(const std::vector<Entity>& entities, Entity entity)
	{
		return std::find(entities.begin(), entities.end(), entity) != entities.end();
	}

	// levels of the entity and of its deepest descendant
	unsigned int Depth(const Registry& registry, Entity entity)
	{
		unsigned int depth = 0;

		for (; !entity.IsNull(); entity = registry.Get<HierarchyComponent>(entity).parent)
			depth++;

		return depth;
	}

	unsigned int Height(const Registry& registry, Entity entity)
	{
		unsigned int height = 0;

		for (const Entity child : registry.Get<HierarchyComponent>(entity).children)
			height = std::max(height, Height(registry, child));

		return height + 1;
	}
}

TEST_SUITE("Ecs")
{
	TEST_CASE("Handle of a destroyed entity stays invalid after its slot is reused")
	{
		Registry registry;

		const Entity oldEntity = registry.Create();
		registry.Destroy(oldEntity);
		const Entity newEntity = registry.Create();

		constexpr std::uint32_t slotMask = 0xFFFFF;

		CHECK((oldEntity.GetHandle() & slotMask) == (newEntity.GetHandle() & slotMask));
		CHECK(oldEntity != newEntity);
		CHECK_FALSE(registry.IsValid(oldEntity));
		CHECK(registry.IsValid(newEntity));
		CHECK_THROWS_AS(registry.Add<ValueComponent>(oldEntity), ErrorHandler::Exception);
		CHECK(registry.GetEntityCount() == 1);
	}

	TEST_CASE("Components and tags are added and removed")
	{
		Registry registry;

		const Entity entity = registry.Create();
		CHECK_FALSE(registry.Has<ValueComponent>(entity));

		registry.Add<ValueComponent>(entity).value = 2.0f;
		registry.Add<TagComponent>(entity);
		CHECK_THROWS_AS(registry.Add<ValueComponent>(entity), ErrorHandler::Exception);

		unsigned int visited = 0;
		registry.ForEach<ValueComponent, TagComponent>([&](Entity, ValueComponent&) { visited++; });

		CHECK(visited == 1);
		CHECK(registry.Has<ValueComponent, TagComponent>(entity));
		CHECK(registry.Get<ValueComponent>(entity).value == 2.0f);
		CHECK(registry.Count<ValueComponent>() == 1);

		registry.Remove<ValueComponent>(entity);
		registry.Remove<TagComponent>(entity);

		CHECK_FALSE(registry.Has<TagComponent>(entity));
		CHECK(registry.TryGet<ValueComponent>(entity) == nullptr);
		CHECK_THROWS_AS(registry.Get<ValueComponent>(entity), ErrorHandler::Exception);
	}

	TEST_CASE("Destroying a parent destroys its children")
	{
		Scene scene;
		Registry& registry = scene.GetRegistry();

		const Entity parent = scene.CreateEntity("Parent");
		const Entity child = scene.CreateEntity("Child");
		const Entity grandchild = scene.CreateEntity("Grandchild");
		scene.SetParent(child, parent);
		scene.SetParent(grandchild, child);

		scene.DestroyEntity(parent);

		// not alive immediately, but components stay until the scene is updated
		CHECK_FALSE(scene.IsAlive(parent));
		CHECK_FALSE(scene.IsAlive(child));
		CHECK_FALSE(scene.IsAlive(grandchild));
		CHECK(registry.IsValid(grandchild));

		scene.UpdateHeadless();

		CHECK_FALSE(registry.IsValid(parent));
		CHECK_FALSE(registry.IsValid(child));
		CHECK_FALSE(registry.IsValid(grandchild));
		CHECK(registry.GetEntityCount() == 0);
		CHECK(scene.GetRootEntities().empty());
	}

	TEST_CASE("A child follows its parent")
	{
		Scene scene;
		Registry& registry = scene.GetRegistry();

		const Entity parent = scene.CreateEntity("Parent");
		const Entity child = scene.CreateEntity("Child");
		scene.SetParent(child, parent);

		registry.Get<TransformComponent>(parent).SetPosition({ 1.0f, 2.0f, 3.0f });
		registry.Get<TransformComponent>(child).SetPosition({ 0.5f, 0.0f, -1.0f });
		scene.UpdateHeadless();

		const auto position = [&]() { return registry.Get<TransformComponent>(child).GetWorldPosition(); };

		CHECK(position().x == doctest::Approx(1.5f));
		CHECK(position().y == doctest::Approx(2.0f));
		CHECK(position().z == doctest::Approx(2.0f));

		// only the parent moves
		registry.Get<TransformComponent>(parent).SetPosition({ -1.0f, 2.0f, 3.0f });
		scene.UpdateHeadless();

		CHECK(position().x == doctest::Approx(-0.5f));

		scene.SetParent(child, {});
		scene.UpdateHeadless();

		CHECK(position().x == doctest::Approx(0.5f));
		CHECK(position().z == doctest::Approx(-1.0f));
	}

	TEST_CASE("Cycles in the hierarchy throw")
	{
		Scene scene;

		const Entity parent = scene.CreateEntity("Parent");
		const Entity child = scene.CreateEntity("Child");
		const Entity grandchild = scene.CreateEntity("Grandchild");
		scene.SetParent(child, parent);
		scene.SetParent(grandchild, child);

		CHECK_THROWS_AS(scene.SetParent(parent, parent), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.SetParent(parent, grandchild), ErrorHandler::Exception);

		CHECK(scene.GetRegistry().Get<HierarchyComponent>(parent).parent.IsNull());
		CHECK(scene.GetRootEntities() == std::vector<Entity>{ parent });
	}

	TEST_CASE("Root list keeps the oldest first")
	{
		Scene scene;

		const Entity first = scene.CreateEntity("First");
		const Entity second = scene.CreateEntity("Second");
		const Entity third = scene.CreateEntity("Third");

		CHECK(scene.GetRootEntities() == std::vector<Entity>{ first, second, third });

		std::uint64_t revision = scene.GetHierarchyRevision();
		scene.SetParent(first, third);

		CHECK(scene.GetHierarchyRevision() != revision);
		CHECK(scene.GetRootEntities() == std::vector<Entity>{ second, third });

		scene.SetParent(first, {});
		CHECK(scene.GetRootEntities() == std::vector<Entity>{ first, second, third });

		revision = scene.GetHierarchyRevision();
		scene.DestroyEntity(second);
		scene.UpdateHeadless();

		CHECK(scene.GetHierarchyRevision() != revision);
		CHECK(scene.GetRootEntities() == std::vector<Entity>{ first, third });
	}

	TEST_CASE("Repeated names get a number")
	{
		Scene scene;

		const Entity first = scene.CreateEntity("Cube");
		const Entity second = scene.CreateEntity("Cube");

		CHECK(scene.GetDisplayName(first) == "Cube");
		CHECK(scene.GetDisplayName(second) == "Cube (1)");
		CHECK(scene.FindEntity("Cube") == first);
		CHECK(scene.FindEntity("Cube (1)") == second);
		CHECK(scene.FindEntity("Sphere").IsNull());

		scene.DestroyEntity(second);
		CHECK(scene.FindEntity("Cube (1)").IsNull());

		// numbers are not used twice
		CHECK(scene.GetDisplayName(scene.CreateEntity("Cube")) == "Cube (2)");
	}

	TEST_CASE("Random changes of the hierarchy keep world matrices correct")
	{
		Scene scene;
		Registry& registry = scene.GetRegistry();

		std::mt19937 generator(1);

		const auto random = [&](unsigned int count) { return generator() % count; };
		const auto randomFloat = [&](float minimum, float maximum) { return minimum + (maximum - minimum) * static_cast<float>(generator() % 10000) / 10000.0f; };

		std::vector<Entity> entities;

		for (unsigned int i = 0; i < 100; i++)
			entities.push_back(scene.CreateEntity("Random"));

		for (unsigned int frame = 0; frame < 100; frame++)
		{
			for (unsigned int operation = 0; operation < 20; operation++)
			{
				const Entity entity = entities[random(static_cast<unsigned int>(entities.size()))];

				if (!scene.IsAlive(entity))
					continue;

				TransformComponent& transform = registry.Get<TransformComponent>(entity);

				switch (random(8))
				{
					case 0:
						transform.SetPosition({ randomFloat(-5.0f, 5.0f), randomFloat(-5.0f, 5.0f), randomFloat(-5.0f, 5.0f) });
						break;

					case 1:
						transform.SetEulerRotation({ randomFloat(-3.0f, 3.0f), randomFloat(-3.0f, 3.0f), randomFloat(-3.0f, 3.0f) });
						break;

					case 2:
						transform.SetScale({ randomFloat(0.8f, 1.25f), randomFloat(0.8f, 1.25f), randomFloat(0.8f, 1.25f) });
						break;

					case 3:
					case 4:
					case 5:
					{
						const Entity parent = entities[random(static_cast<unsigned int>(entities.size()))];

						bool isAllowed = scene.IsAlive(parent) && Depth(registry, parent) + Height(registry, entity) <= 6;

						for (Entity ancestor = parent; isAllowed && !ancestor.IsNull(); ancestor = registry.Get<HierarchyComponent>(ancestor).parent)
							isAllowed = ancestor != entity;

						if (isAllowed)
							scene.SetParent(entity, parent);

						break;
					}

					case 6:
						scene.SetParent(entity, {});
						break;

					default:
						if (random(4) == 0)
							scene.DestroyEntity(entity);
						break;
				}
			}

			// new ones replace the destroyed ones
			std::erase_if(entities, [&](Entity entity) { return !scene.IsAlive(entity); });

			while (entities.size() < 100)
				entities.push_back(scene.CreateEntity("Random"));

			scene.UpdateHeadless();

			float difference = 0.0f;
			size_t rootCount = 0;
			bool areRootsListed = true;

			for (const Entity entity : entities)
			{
				difference = std::max(difference, LargestDifference(registry.Get<TransformComponent>(entity).GetWorldTransform(), ExpectedWorldMatrix(registry, entity)));

				if (registry.Get<HierarchyComponent>(entity).parent.IsNull())
				{
					rootCount++;
					areRootsListed = areRootsListed && Contains(scene.GetRootEntities(), entity);
				}
			}

			CAPTURE(frame);
			REQUIRE(difference < 0.002f);
			REQUIRE(areRootsListed);
			REQUIRE(scene.GetRootEntities().size() == rootCount);
			REQUIRE(registry.GetEntityCount() == entities.size());
		}
	}
}
