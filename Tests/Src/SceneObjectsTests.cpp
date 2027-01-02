// objects of the menu of an editor, and changes of their components, without a GPU
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "HeadlessApplication.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentAccess.h"
#include "Scene/Decals.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/SceneObjects.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/LodComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/PrimitiveComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>

namespace
{
	using DirectX::XMFLOAT2;
	using DirectX::XMFLOAT3;

	const std::string duckPath = "Assets/Models/glTF/Duck/glTF/Duck.gltf";
	const std::string clapPath = "Assets/Audio/Clap.wav";

	struct MenuScene
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		std::unique_ptr<AudioSystem> audio = AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions());
		Scene scene;

		SceneLoadContext GetContext() const
		{
			SceneLoadContext context;
			context.physics = physics.get();
			context.audio = audio.get();

			return context;
		}

		Entity Make(const char* name, const std::string& asset = {})
		{
			const SceneObjects::Result result = SceneObjects::Create(scene, name, GetContext(), { { 1.0f, 2.0f, 3.0f }, asset });
			CHECK((result.issues == std::vector<std::string>{}));
			REQUIRE(!result.root.IsNull());
			scene.UpdateHeadless();

			return result.root;
		}

		std::vector<std::string> Set(Entity entity, const char* component, const char* path, DynamicValue value)
		{
			return ComponentAccess::Set(scene, entity, component, path, std::move(value), GetContext());
		}

		std::vector<std::byte> Save(Entity entity, const char* component) const
		{
			return ComponentAccess::Save(scene, entity, component);
		}

		std::vector<std::string> Load(Entity entity, const char* component, const std::vector<std::byte>& data)
		{
			return ComponentAccess::Load(scene, entity, component, data, GetContext());
		}
	};

	void CheckRoundTrip(const Scene& scene)
	{
		const SceneSaveResult saved = SceneFile::Save(scene);
		CHECK((saved.issues == std::vector<std::string>{}));

		MenuScene loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data, loaded.GetContext());
		CHECK((result.issues == std::vector<std::string>{}));
		loaded.scene.UpdateHeadless();

		CHECK((SceneFile::Save(loaded.scene).data == saved.data));
	}

	void CheckUndo(MenuScene& menu, Entity entity, const char* component, const char* path, DynamicValue value)
	{
		CAPTURE(std::string(component));
		CAPTURE(std::string(path));

		const std::vector<std::byte> before = menu.Save(entity, component);
		const std::vector<std::byte> sceneBefore = SceneFile::Save(menu.scene).data;

		CHECK((menu.Set(entity, component, path, std::move(value)) == std::vector<std::string>{}));

		const std::vector<std::byte> after = menu.Save(entity, component);
		CHECK((after != before));

		CHECK(menu.Load(entity, component, before).empty());
		CHECK((menu.Save(entity, component) == before));
		CHECK((SceneFile::Save(menu.scene).data == sceneBefore));

		CHECK(menu.Load(entity, component, after).empty());
		CHECK((menu.Save(entity, component) == after));
	}

	void CheckRefused(MenuScene& menu, Entity entity, const char* component, const char* path, DynamicValue value)
	{
		CAPTURE(std::string(component));
		CAPTURE(std::string(path));

		const std::vector<std::byte> before = menu.Save(entity, component);

		CHECK(menu.Set(entity, component, path, std::move(value)).size() == 1);
		CHECK((menu.Save(entity, component) == before));
	}
}

TEST_SUITE("SceneObjects")
{
	TEST_CASE("Every object of the menu is saved and loaded without an issue")
	{
		for (const SceneObjects::Entry& entry : SceneObjects::GetEntries())
		{
			const std::string name(entry.name);
			CAPTURE(name);

			// a prefab needs a file of one, which has its own test
			if (entry.asset == AssetType::Prefab)
				continue;

			MenuScene menu;
			menu.Make(name.c_str(), entry.asset == AssetType::Model ? duckPath : std::string());
			CheckRoundTrip(menu.scene);
		}
	}

	TEST_CASE("A prefab of the menu is placed and saved")
	{
		const std::filesystem::path path = "SceneObjectsTest.prefab";

		{
			MenuScene source;
			const Entity box = source.Make("Box");
			Prefab::CreateFromEntity(source.scene, box).prefab->SaveToFile(path);
		}

		MenuScene menu;
		const Entity root = menu.Make("Prefab", path.string());
		CHECK(ComponentAccess::Get(menu.scene, root, "Transform", "position")->Get<XMFLOAT3>()->y == 2.0f);
		CheckRoundTrip(menu.scene);

		std::filesystem::remove(path);
	}

	TEST_CASE("What can't be made leaves nothing behind")
	{
		Scene scene;
		const SceneLoadContext context;

		for (const char* name : { "Trigger box", "Reverb volume", "Model", "Prefab" })
		{
			CAPTURE(name);

			const SceneObjects::Result result = SceneObjects::Create(scene, name, context);
			CHECK(result.root.IsNull());
			CHECK(result.issues.size() == 1);
		}

		CHECK(SceneObjects::Create(scene, "Model", context, { {}, "Missing.gltf" }).issues.size() == 1);
		CHECK_THROWS_AS(SceneObjects::Create(scene, "Dragon", context), ErrorHandler::Exception);
		scene.UpdateHeadless();
		CHECK(scene.GetRootEntities().empty());
	}

	TEST_CASE("A basic shape is changed, removed and added again")
	{
		MenuScene menu;
		const Entity box = menu.Make("Box");
		const Registry& registry = menu.scene.GetRegistry();

		CheckUndo(menu, box, "Primitive", "description.type", DynamicValue::MakeEnum("Sphere"));
		CheckUndo(menu, box, "Primitive", "description.radius", DynamicValue::Make(2.0f));
		CheckRefused(menu, box, "Primitive", "description.radius", DynamicValue::Make(-1.0f));

		CHECK(registry.Get<MeshSourceComponent>(box).meshes.front().primitive.radius == 2.0f);
		CHECK(registry.Get<MeshSourceComponent>(box).meshes.front().primitive.type == PrimitiveType::Sphere);

		const std::vector<std::byte> primitive = menu.Save(box, "Primitive");
		ComponentAccess::Remove(menu.scene, box, "Primitive");
		CHECK_FALSE(registry.Has<MeshSourceComponent>(box));
		CHECK_FALSE(registry.Has<MaterialComponent>(box));
		CheckRoundTrip(menu.scene);

		CHECK(menu.Load(box, "Primitive", primitive).empty());
		CHECK((menu.Save(box, "Primitive") == primitive));
		CHECK(registry.Get<MeshSourceComponent>(box).meshes.front().primitive.radius == 2.0f);
		CheckRoundTrip(menu.scene);
	}

	TEST_CASE("Materials and levels of detail follow the meshes")
	{
		MenuScene menu;
		const Entity box = menu.Make("Box");
		menu.scene.AddMaterialData("Red", {});

		CheckUndo(menu, box, "MaterialList", "materials[0]", DynamicValue::Make("Red"));
		CheckRefused(menu, box, "MaterialList", "materials[0]", DynamicValue::Make("Blue"));
		CHECK(ComponentAccess::SetCount(menu.scene, box, "MaterialList", "materials", 2).size() == 1);

		ComponentAccess::Add(menu.scene, box, "LevelsOfDetail");
		CHECK(menu.scene.GetRegistry().Get<LodComponent>(box).levels.front().meshes == std::vector<unsigned int>{ 0 });
		CheckUndo(menu, box, "LevelsOfDetail", "levels[0].minScreenSize", DynamicValue::Make(0.1f));
		CheckRefused(menu, box, "LevelsOfDetail", "levels[0].meshes[0]", DynamicValue::Make(5u));

		// it would take the levels with it
		CHECK_THROWS_AS(ComponentAccess::Remove(menu.scene, box, "Primitive"), ErrorHandler::Exception);
		CheckRoundTrip(menu.scene);

		ComponentAccess::Remove(menu.scene, box, "LevelsOfDetail");
		ComponentAccess::Remove(menu.scene, box, "Primitive");
		CheckRoundTrip(menu.scene);
	}

	TEST_CASE("Balls of lights and view models are added and removed")
	{
		MenuScene menu;
		const Entity light = menu.Make("Point light");
		const Entity box = menu.Make("Box");

		CheckUndo(menu, light, "LightSphere", "diameter", DynamicValue::Make(0.25f));
		// clamped like every field with limits
		CHECK(menu.Set(light, "LightSphere", "tesselation", DynamicValue::Make(1u)).size() == 1);
		CHECK(ComponentAccess::Get(menu.scene, light, "LightSphere", "tesselation")->Get<unsigned int>() >= 3u);
		ComponentAccess::Remove(menu.scene, light, "LightSphere");
		CheckRoundTrip(menu.scene);
		ComponentAccess::Add(menu.scene, light, "LightSphere");
		CHECK_FALSE(std::ranges::contains(ComponentAccess::GetAddable(menu.scene, box), "LightSphere"));
		CHECK_FALSE(std::ranges::contains(ComponentAccess::GetAddable(menu.scene, box), "Primitive"));

		ComponentAccess::Add(menu.scene, box, "ViewModel");
		CheckRoundTrip(menu.scene);
		ComponentAccess::Remove(menu.scene, box, "ViewModel");
		CheckRoundTrip(menu.scene);
	}

	TEST_CASE("Decals are changed and keep their shared material")
	{
		MenuScene menu;
		const Entity first = menu.Make("Decal");
		const Entity second = menu.Make("Decal");
		const Registry& registry = menu.scene.GetRegistry();

		auto shared = std::make_shared<DecalMaterial>();
		shared->albedo = std::make_shared<DecalImage>(DecalImage{ 1, 1, { 0xFF0000FF } });
		menu.scene.GetRegistry().Get<DecalComponent>(first).material = shared;
		menu.scene.GetRegistry().Get<DecalComponent>(second).material = shared;

		CheckUndo(menu, first, "Decal", "opacity", DynamicValue::Make(0.5f));
		CHECK(registry.Get<DecalComponent>(first).material == shared);

		CheckUndo(menu, first, "Decal", "color", DynamicValue::Make(XMFLOAT3{ 0.5f, 1.0f, 1.0f }));
		CHECK(registry.Get<DecalComponent>(first).material->albedo == shared->albedo);
		CHECK(registry.Get<DecalComponent>(second).material == shared);
		CHECK(menu.Load(first, "Decal", menu.Save(second, "Decal")).empty());
		CHECK(registry.Get<DecalComponent>(first).material == shared);

		CheckRefused(menu, first, "Decal", "opacity", DynamicValue::Make(2.0f));

		const std::vector<ComponentAccess::Field> fields = ComponentAccess::GetFields(menu.scene, first, "Decal");
		CHECK_FALSE(std::ranges::contains(fields, "reference", &ComponentAccess::Field::path));

		const std::vector<std::byte> decal = menu.Save(first, "Decal");
		ComponentAccess::Remove(menu.scene, first, "Decal");
		CHECK(menu.Load(first, "Decal", decal).empty());
		CHECK((menu.Save(first, "Decal") == decal));
		CheckRoundTrip(menu.scene);
	}

	TEST_CASE("An audio source gets its clip later")
	{
		MenuScene menu;
		const Entity sound = menu.Make("Sound");
		const Registry& registry = menu.scene.GetRegistry();

		CheckUndo(menu, sound, "AudioSource", "description.volume", DynamicValue::Make(0.5f));
		CheckRoundTrip(menu.scene);

		CheckRefused(menu, sound, "AudioSource", "clip", DynamicValue::Make("Missing.wav"));
		CheckUndo(menu, sound, "AudioSource", "clip", DynamicValue::Make(clapPath));
		REQUIRE(registry.Get<AudioSourceComponent>(sound).source != nullptr);

		CheckUndo(menu, sound, "AudioSource", "description.volume", DynamicValue::Make(0.25f));
		CheckUndo(menu, sound, "AudioSource", "description.isLooping", DynamicValue::Make(true));
		CheckUndo(menu, sound, "AudioSource", "description.maxDistance", DynamicValue::Make(20.0f));
		CheckUndo(menu, sound, "AudioSource", "isPlaying", DynamicValue::Make(true));
		CheckRefused(menu, sound, "AudioSource", "description.volume", DynamicValue::Make(-1.0f));
		CheckRefused(menu, sound, "AudioSource", "bus", DynamicValue::Make("nowhere"));
		CheckRoundTrip(menu.scene);

		ComponentAccess::Remove(menu.scene, sound, "AudioSource");
		ComponentAccess::Add(menu.scene, sound, "AudioSource");
		CheckRoundTrip(menu.scene);
	}

	TEST_CASE("Water and particle effects are added, changed and removed")
	{
		MenuScene menu;
		const Entity water = menu.Make("Water");
		const Entity effect = menu.Make("Particle effect");

		CheckUndo(menu, water, "Water", "size", DynamicValue::Make(XMFLOAT2{ 4.0f, 8.0f }));
		CheckUndo(menu, effect, "ParticleEffect", "description.emitters[0].description.rate", DynamicValue::Make(5.0f));
		CheckUndo(menu, effect, "ParticleEffect", "description.emitters[0].description.render.texturePath", DynamicValue::Make("smoke.png"));

		for (const auto& [entity, name] : { std::pair{ water, "Water" }, std::pair{ effect, "ParticleEffect" } })
		{
			const std::vector<std::byte> data = menu.Save(entity, name);
			ComponentAccess::Remove(menu.scene, entity, name);
			CHECK(menu.Load(entity, name, data).empty());
			CHECK((menu.Save(entity, name) == data));
		}

		CheckRoundTrip(menu.scene);
	}
}
