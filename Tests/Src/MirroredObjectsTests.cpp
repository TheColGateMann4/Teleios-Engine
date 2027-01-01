#include <doctest/doctest.h>

#include "Ecs/Registry.h"
#include "Scene/MirroredObjects.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Systems/MeshSystem.h"

using DirectX::XMMatrixScaling;

namespace
{
	struct Instance
	{
		unsigned int sceneIndex;
	};

	struct Draw
	{
		bool isMirrored;
		std::vector<unsigned int> sceneIndices;
	};

	// as a geometry pass splits the instances of a job, leaving out the draws without instances
	std::vector<Draw> SplitDraws(const MirroredObjects& mirrored, const std::vector<Instance>& instances, unsigned int hiddenIndex)
	{
		std::vector<Draw> draws;

		ForEachWinding(mirrored.GetFlags(), [&](const Instance& instance) { return instance.sceneIndex != hiddenIndex; },
			[&](bool isMirrored, const auto& accepts)
			{
				Draw draw = { isMirrored, {} };

				for (const Instance& instance : instances)
					if (accepts(instance))
						draw.sceneIndices.push_back(instance.sceneIndex);

				if (!draw.sceneIndices.empty())
					draws.push_back(draw);
			});

		return draws;
	}
}

TEST_SUITE("MirroredObjects")
{
	TEST_CASE("An odd number of negative axes mirrors")
	{
		MirroredObjects mirrored;
		mirrored.Reserve(1);

		const auto isMirrored = [&](DirectX::XMMATRIX transform)
			{
				mirrored.Set(0, transform);

				return mirrored.GetFlags() != nullptr;
			};

		const DirectX::XMMATRIX rotation = DirectX::XMMatrixRotationRollPitchYaw(0.4f, 1.3f, -2.0f);
		const DirectX::XMMATRIX translation = DirectX::XMMatrixTranslation(-3.0f, 2.0f, -1.0f);

		CHECK_FALSE(isMirrored(rotation * translation));
		CHECK(isMirrored(XMMatrixScaling(-1.0f, 1.0f, 1.0f) * rotation * translation));
		CHECK(isMirrored(XMMatrixScaling(1.0f, -2.0f, 1.0f) * rotation));
		CHECK(isMirrored(XMMatrixScaling(-1.0f, -1.0f, -1.0f)));
		CHECK_FALSE(isMirrored(XMMatrixScaling(-1.0f, -1.0f, 1.0f) * rotation));
		CHECK_FALSE(isMirrored(XMMatrixScaling(0.0f, 1.0f, 1.0f)));
	}

	TEST_CASE("Flags are there only while an object is mirrored")
	{
		MirroredObjects mirrored;
		CHECK(mirrored.GetFlags() == nullptr);

		mirrored.Reserve(3);
		mirrored.Set(1, XMMatrixScaling(-1.0f, 1.0f, 1.0f));
		mirrored.Set(1, XMMatrixScaling(-2.0f, 1.0f, 1.0f));
		mirrored.Set(2, XMMatrixScaling(1.0f, 1.0f, -1.0f));

		REQUIRE(mirrored.GetFlags() != nullptr);
		CHECK(mirrored.GetFlags()[0] == 0);
		CHECK(mirrored.GetFlags()[1] != 0);

		mirrored.Set(1, XMMatrixScaling(1.0f, 1.0f, 1.0f));
		CHECK(mirrored.GetFlags() != nullptr);

		mirrored.Release(2);
		mirrored.Release(7);
		CHECK(mirrored.GetFlags() == nullptr);
	}

	TEST_CASE("Instances of the two windings get draws of their own")
	{
		MirroredObjects mirrored;
		mirrored.Reserve(4);

		const std::vector<Instance> instances = { { 0 }, { 1 }, { 2 }, { 3 } };

		std::vector<Draw> draws = SplitDraws(mirrored, instances, 3);
		REQUIRE(draws.size() == 1);
		CHECK_FALSE(draws[0].isMirrored);
		CHECK(draws[0].sceneIndices == std::vector<unsigned int>{ 0, 1, 2 });

		mirrored.Set(1, XMMatrixScaling(-1.0f, 1.0f, 1.0f));
		mirrored.Set(3, XMMatrixScaling(-1.0f, 1.0f, 1.0f));

		draws = SplitDraws(mirrored, instances, 3);
		REQUIRE(draws.size() == 2);
		CHECK_FALSE(draws[0].isMirrored);
		CHECK(draws[0].sceneIndices == std::vector<unsigned int>{ 0, 2 });
		CHECK(draws[1].isMirrored);
		CHECK(draws[1].sceneIndices == std::vector<unsigned int>{ 1 });
	}

	TEST_CASE("Collected transforms set the flags, also when an object becomes mirrored later")
	{
		Registry registry;
		const Entity entity = registry.Create();
		TransformComponent& transform = registry.Add<TransformComponent>(entity);

		MeshComponent& mesh = registry.Add<MeshComponent>(entity);
		mesh.initialized = true;
		mesh.sceneIndex = 2;

		MirroredObjects mirrored;
		std::vector<DirectX::XMMATRIX> transforms;
		std::vector<BoundingBox> bounds;
		std::vector<unsigned int> changed;
		std::vector<unsigned int> casters;

		const auto collect = [&](float scale)
			{
				transform.SetScale({ scale, 1.0f, 1.0f });
				transform.UpdateWorldTransform(DirectX::XMMatrixIdentity());

				MeshSystem::CollectChanges(registry, { entity }, 3, transforms, bounds, changed, casters, nullptr, &mirrored);
			};

		collect(-1.0f);
		REQUIRE(mirrored.GetFlags() != nullptr);
		CHECK(mirrored.GetFlags()[2] != 0);

		collect(1.0f);
		CHECK(mirrored.GetFlags() == nullptr);
	}
}
