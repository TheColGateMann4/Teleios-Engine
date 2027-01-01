// the level of "Sandbox.exe -level", which is a file of the repository: what a server without a GPU gets from it
#include <doctest/doctest.h>

#include "HeadlessApplication.h"
#include "Assets/AssetLibrary.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/AudioGeometryComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PrefabComponent.h"

#include <algorithm>

namespace
{
	constexpr const char* levelPath = "Assets/Scenes/Level.scene";

	// what "Sandbox.exe -level -build" puts into the level: ground, 9 walls, pedestal, helmet, table top, chess, 2 ducks,
	// radio, 3 crates and 2 lamps
	constexpr size_t bodyCount = 22;
	constexpr size_t wallCount = 9;
	constexpr size_t prefabCount = 5;

	std::vector<std::byte> GetLevelContent()
	{
		const AssetLibrary& library = AssetLibrary::GetShared();

		return library.Load(library.Require(levelPath, AssetType::Scene), AssetType::Scene, SceneFile::version);
	}

	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		std::unique_ptr<AudioSystem> audio;
		Scene scene;

		World(bool hasAudio)
			:
			audio(hasAudio ? AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions()) : nullptr)
		{}

		World(const World&) = delete;
		World(World&&) = delete;
		World& operator=(const World&) = delete;
		World& operator=(World&&) = delete;

		SceneLoadResult Load()
		{
			const SceneLoadResult result = SceneFile::LoadAsset(scene, levelPath, { nullptr, physics.get(), audio.get() });
			scene.UpdateHeadless();

			return result;
		}
	};
}

TEST_SUITE("Level")
{
	TEST_CASE("The level loads headless and saves to the bytes of its file")
	{
		const std::vector<std::byte> content = GetLevelContent();

		World world(true);
		const SceneLoadResult result = world.Load();
		const Registry& registry = world.scene.GetRegistry();

		CHECK(result.issues.empty());
		CHECK(registry.Count<PhysicsComponent>() == bodyCount);
		CHECK(registry.Count<PrefabComponent>() == prefabCount);
		CHECK(registry.Count<AudioSourceComponent>() == 1);
		CHECK(registry.Count<AudioGeometryComponent>() == wallCount);
		CHECK(registry.Count<MeshComponent>() == 0);
		CHECK((SceneFile::Save(world.scene).data == content));

		// into the same scene again, as it is after removing everything
		world.scene.RemoveAllEntities(nullptr);
		CHECK(world.scene.GetRegistry().GetEntityCount() == 0);
		CHECK(world.scene.GetRootEntities().empty());

		CHECK(world.Load().issues.empty());
		CHECK((SceneFile::Save(world.scene).data == content));
	}

	TEST_CASE("Without an audio system the level has everything but its audio")
	{
		World world(false);
		const SceneLoadResult result = world.Load();
		const Registry& registry = world.scene.GetRegistry();

		// one for the source, one for all walls
		CHECK(result.issues.size() == 2);
		CHECK(registry.Count<PhysicsComponent>() == bodyCount);
		CHECK(registry.Count<AudioSourceComponent>() == 0);
		CHECK(registry.Count<AudioGeometryComponent>() == 0);
	}
}
