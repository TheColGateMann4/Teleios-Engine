// scene files with models, animators and refused values, without a GPU
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Assets/ModelContent.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "HeadlessApplication.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentTypes.h"
#include "Scene/EntityFactory.h"
#include "Scene/ModelData.h"
#include "Scene/ModelShapes.h"
#include "Scene/SceneFile.h"
#include "Scene/SceneModelTypes.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/JointAttachmentComponent.h"
#include "Scene/Components/LodComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/NameComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/WaterComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>

namespace SceneModelFileTest
{
	// a component of a game which refuses some values
	struct Limited
	{
		float value = 0.0f;
	};

	void Describe(TypeBuilder<Limited>& type)
	{
		type.SetName("SceneTestLimited");
		type.Field("value", &Limited::value);
	}
}

namespace
{
	using SceneModelFileTest::Limited;

	const std::string duck = "Assets/Models/glTF/Duck/glTF/Duck.gltf";
	const std::string fox = "Assets/Models/glTF/Fox/glTF/Fox.gltf";
	const std::string cube = "Assets/Models/glTF/AnimatedCube/glTF/AnimatedCube.gltf";

	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		std::unique_ptr<AudioSystem> audio = AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions());
		Scene scene;

		World() = default;
		World(const World&) = delete;
		World& operator=(const World&) = delete;

		SceneLoadContext GetContext(const AssetLibrary* library = nullptr) const
		{
			SceneLoadContext context{ nullptr, physics.get(), audio.get() };
			context.assets = library;

			return context;
		}

		Registry& GetRegistry()
		{
			return scene.GetRegistry();
		}
	};

	std::vector<std::byte> Save(World& world, const AssetLibrary* library = nullptr)
	{
		const SceneSaveResult result = SceneFile::Save(world.scene, library);
		CHECK(result.issues.empty());

		return result.data;
	}

	// loads into the empty world and checks that saving it again gives the same bytes
	SceneLoadResult LoadAndCompare(const std::vector<std::byte>& data, World& loaded)
	{
		const SceneLoadResult result = SceneFile::Load(loaded.scene, data, loaded.GetContext());

		for (const std::string& issue : result.issues)
			MESSAGE(issue);

		CHECK(result.issues.empty());
		CHECK((Save(loaded) == data));

		loaded.scene.UpdateHeadless();

		return result;
	}

	Entity Find(const Scene& scene, const std::string& name)
	{
		const Entity entity = scene.FindEntity(name);
		REQUIRE_FALSE(entity.IsNull());

		return entity;
	}

	// the entities with a component, oldest first
	template<class T>
	std::vector<Entity> FindAll(World& world, const std::vector<Entity>& entities)
	{
		std::vector<Entity> result;

		for (const Entity entity : entities)
			if (world.GetRegistry().Has<T>(entity))
				result.push_back(entity);

		return result;
	}

	bool IsSamePose(const AnimatorComponent& first, const AnimatorComponent& second)
	{
		const std::vector<DirectX::XMMATRIX>& a = first.GetModelMatrices();
		const std::vector<DirectX::XMMATRIX>& b = second.GetModelMatrices();

		return !a.empty() && a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(DirectX::XMMATRIX)) == 0;
	}

	size_t CountIssues(const SceneLoadResult& result, const std::string& first, const std::string& second = "")
	{
		return static_cast<size_t>(std::ranges::count_if(result.issues, [&](const std::string& issue)
			{
				return issue.find(first) != std::string::npos && issue.find(second) != std::string::npos;
			}));
	}

	void FillModels(World& world)
	{
		world.scene.AddModelsFromFile(duck.c_str(), 1.0f, 2);
		world.scene.AddModelsFromFile(fox.c_str(), 0.01f, 2);
		world.scene.AddModelFromFile(cube.c_str(), 2.0f);
		EntityFactory::CreateCamera(world.scene);
		EntityFactory::CreatePointLight(world.scene);
		world.scene.UpdateHeadless();
	}

	struct TemporaryLibrary
	{
		std::filesystem::path path;

		TemporaryLibrary(const std::string& name, const std::vector<std::pair<std::uint64_t, std::string>>& assets, AssetType type = AssetType::Model)
			:
			path(std::filesystem::temp_directory_path() / ("teleios_scene_models_" + name))
		{
			std::filesystem::create_directories(path);

			std::vector<AssetInfo> infos;

			for (const auto& [id, source] : assets)
			{
				AssetInfo info;
				info.id = AssetId(id);
				info.type = type;
				info.path = source;
				info.fileName = info.id.ToString();
				infos.push_back(std::move(info));
			}

			AssetIndex::Save(path, infos);
		}

		TemporaryLibrary(const TemporaryLibrary&) = delete;
		TemporaryLibrary& operator=(const TemporaryLibrary&) = delete;

		~TemporaryLibrary()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}
	};
}

TEST_SUITE("SceneModelFiles")
{
	TEST_CASE("Models are added without a GPU and come back")
	{
		World original;
		FillModels(original);

		Registry& registry = original.GetRegistry();

		CHECK(registry.Count<MeshComponent>() == 0);
		CHECK(registry.Count<AnimatorComponent>() == 3);
		CHECK(registry.Count<SkinComponent>() == 2);
		CHECK(registry.Count<JointAttachmentComponent>() >= 1);
		CHECK(registry.Count<MeshSourceComponent>() >= 7);

		const std::vector<std::byte> data = Save(original);

		World loaded;
		const SceneLoadResult result = LoadAndCompare(data, loaded);

		CHECK(loaded.GetRegistry().Count<AnimatorComponent>() == 3);
		CHECK(loaded.GetRegistry().Count<SkinComponent>() == 2);
		CHECK(loaded.GetRegistry().Count<JointAttachmentComponent>() == registry.Count<JointAttachmentComponent>());
		CHECK(loaded.GetRegistry().Count<MeshSourceComponent>() == registry.Count<MeshSourceComponent>());
		CHECK(loaded.GetRegistry().Count<ModelComponent>() == registry.Count<ModelComponent>());
		CHECK(loaded.GetRegistry().Count<MeshComponent>() == 0);

		const std::vector<Entity> skins = FindAll<SkinComponent>(loaded, result.entities);
		REQUIRE(skins.size() == 2);

		const SkinComponent& skin = loaded.GetRegistry().Get<SkinComponent>(skins[0]);
		CHECK_FALSE(skin.palette.empty());
		CHECK(skin.jointBounds.size() == skin.palette.size());
		CHECK(loaded.GetRegistry().Has<AnimatorComponent>(skin.animator));

		// the animation moves the joints on a server too
		loaded.scene.UpdateAnimations(0.1f);
		CHECK_FALSE(loaded.GetRegistry().Get<SkinComponent>(skins[0]).matrices.empty());

		World other;
		other.scene.CreateEntity("thing");
		CHECK((SceneFile::Load(other.scene, data, other.GetContext()).issues.empty()));
		CHECK((SceneFile::Load(other.scene, data, other.GetContext()).issues.empty()));
		CHECK(other.GetRegistry().Count<SkinComponent>() == 4);
	}

	TEST_CASE("Animated models without a GPU have the sources of their meshes")
	{
		World world;
		const Entity root = world.scene.AddModelFromFile(fox.c_str(), 0.01f);

		const std::vector<Entity> children = world.GetRegistry().Get<HierarchyComponent>(root).children;
		REQUIRE_FALSE(children.empty());

		const MaterialComponent& materials = world.GetRegistry().Get<MaterialComponent>(children[0]);
		const MeshSourceComponent& sources = world.GetRegistry().Get<MeshSourceComponent>(children[0]);

		REQUIRE(materials.materials.size() == sources.meshes.size());
		CHECK(materials.materials[0].starts_with("Fox.gltf@"));
		CHECK(materials.materials[0].ends_with("#skinned"));
		CHECK(sources.meshes[0].type == MeshSourceType::ModelMesh);
		CHECK(sources.meshes[0].path == fox);
		CHECK(sources.meshes[0].importScale == 0.01f);
	}

	TEST_CASE("An animator goes on as the saved one")
	{
		World original;
		const Entity root = original.scene.AddModelFromFile(fox.c_str(), 0.01f);

		AnimatorComponent& animator = original.GetRegistry().Get<AnimatorComponent>(root);
		const std::shared_ptr<const AnimationSet> animations = animator.GetAnimations();
		const Skeleton& skeleton = animations->skeleton;

		REQUIRE(animations->clips.size() >= 3);
		REQUIRE(skeleton.GetJointCount() > 12);

		animator.Play(0, 0.0f, true, 1.0f);
		animator.Update(0.4f);
		animator.Play(1, 1.0f, true, 1.5f);
		animator.Update(0.3f);

		BoneMask mask(skeleton);
		mask.Include(skeleton, skeleton.GetJoints()[6].name, 0.8f, 2);

		const size_t upper = animator.AddLayer("upper", mask);
		animator.PlayOnLayer(upper, 2, 0.5f, false, 0.7f);
		animator.SetLayerWeight(upper, 0.9f);
		animator.SetLayerWeight(upper, 0.4f, 2.0f);

		const size_t additive = animator.AddLayer("additive", {}, AnimationLayerMode::Additive, AdditiveReference::BindPose);
		animator.PlayOnLayer(additive, 0, 0.0f, true, -1.0f);
		animator.SetLayerWeight(additive, 0.3f);
		animator.StopLayer(additive, 3.0f);

		animator.SetJointOverride(8, { 0.1f, 0.2f, 0.3f, 0.9f }, 0.75f, JointOverrideSpace::LocalAdditive);
		animator.AimJointAt(11, { 0.0f, 0.0f, 1.0f }, { 1.0f, 2.0f, 3.0f }, 0.6f, 0.5f);
		animator.SetSpeed(1.3f);
		animator.Update(0.1f);

		const std::vector<std::byte> data = Save(original);

		World loaded;
		const SceneLoadResult result = LoadAndCompare(data, loaded);
		REQUIRE(result.roots.size() == 1);

		AnimatorComponent& copy = loaded.GetRegistry().Get<AnimatorComponent>(result.roots[0]);

		REQUIRE(copy.GetLayers().size() == 2);
		CHECK(copy.GetLayers()[0].name == "upper");
		CHECK(copy.GetPlayingClips().size() == 2);
		CHECK(copy.GetJointOverrides().size() == 2);
		CHECK(copy.GetSpeed() == 1.3f);

		AnimatorComponent& source = original.GetRegistry().Get<AnimatorComponent>(root);

		const auto advance = [&](int frames)
			{
				for (int i = 0; i < frames; i++)
				{
					source.Update(1.0f / 60.0f);
					copy.Update(1.0f / 60.0f);
				}
			};

		source.Update(0.0f);
		copy.Update(0.0f);
		CHECK(IsSamePose(source, copy));

		// through the ends of some fades, then of all
		advance(60);
		CHECK(IsSamePose(source, copy));

		advance(180);
		CHECK(IsSamePose(source, copy));

		// paused stays paused
		copy.SetPaused(true);
		const std::vector<std::byte> pausedData = Save(loaded);

		World paused;
		const SceneLoadResult pausedResult = SceneFile::Load(paused.scene, pausedData, paused.GetContext());
		CHECK(paused.GetRegistry().Get<AnimatorComponent>(pausedResult.roots[0]).IsPaused());
	}

	TEST_CASE("Changed entities of models come back")
	{
		World original;
		const Entity first = original.scene.AddModelFromFile(duck.c_str(), 1.0f);
		const std::vector<Entity> foxes = original.scene.AddModelsFromFile(fox.c_str(), 0.01f, 2);
		const Entity animatedCube = original.scene.AddModelFromFile(cube.c_str(), 1.0f);

		Registry& registry = original.GetRegistry();

		registry.Get<NameComponent>(first).name = "renamed";
		registry.Get<TransformComponent>(first).SetPosition({ 5.0f, 6.0f, 7.0f });

		// the skinned mesh moves to the duck, and its animator is destroyed
		const Entity skinned = registry.Get<HierarchyComponent>(foxes[0]).children.front();
		original.scene.SetParent(skinned, first);
		original.scene.DestroyEntity(foxes[0]);

		// an attachment which left its animator
		const Entity attached = registry.Get<HierarchyComponent>(animatedCube).children.front();
		original.scene.SetParent(attached, Entity());

		original.scene.DestroyEntity(registry.Get<HierarchyComponent>(foxes[1]).children.front());
		original.scene.UpdateHeadless();

		const std::vector<std::byte> data = Save(original);

		World loaded;
		LoadAndCompare(data, loaded);

		CHECK(loaded.GetRegistry().Count<AnimatorComponent>() == 2);
		CHECK(loaded.GetRegistry().Count<SkinComponent>() == 1);
		CHECK(loaded.GetRegistry().Get<TransformComponent>(Find(loaded.scene, "renamed")).GetPosition().y == 6.0f);
	}

	TEST_CASE("Nodes, joints and clips which moved or are gone")
	{
		ModelData model = ModelContent::Load(fox);
		REQUIRE(model.nodes.size() > 8);

		const std::string name = model.nodes[3].name;
		CHECK(SceneModelTypes::FindNode(model, 3, name) == 3u);

		// moved
		CHECK(SceneModelTypes::FindNode(model, 2, name) == 3u);
		CHECK(SceneModelTypes::FindNode(model, 1000, name) == 3u);
		CHECK_FALSE(SceneModelTypes::FindNode(model, 3, "no such node").has_value());

		// the number still fits, although another node has the name too
		model.nodes[4].name = name;
		CHECK(SceneModelTypes::FindNode(model, 4, name) == 4u);
		CHECK_FALSE(SceneModelTypes::FindNode(model, 2, name).has_value());

		const AnimationSet& animations = *model.animations;
		REQUIRE(animations.clips.size() >= 3);

		CHECK(SceneModelTypes::FindClip(animations, 0, animations.clips[1].name) == 1u);
		CHECK(SceneModelTypes::FindJoint(animations.skeleton, 0, animations.skeleton.GetJoints()[5].name) == 5u);

		SceneModelTypes::SavedAnimator saved;
		saved.base.fadeTime = 1.0f;
		saved.base.clips = {
			{ 0, animations.clips[0].name, 0.1f, 1.0f, true, 0.45f, 0.6f },
			{ 1, "gone", 0.1f, 1.0f, true, 0.3f, 0.4f },
			{ 2, animations.clips[2].name, 0.1f, 1.0f, true, 0.25f, 0.0f } };

		SceneModelTypes::SavedLayer& layer = saved.layers.emplace_back();
		layer.name = "layer";
		layer.hasMask = true;
		layer.mask = { { 5, animations.skeleton.GetJoints()[5].name, 0.5f }, { 6, "no joint", 1.0f } };
		layer.playback.clips = { { 7, "gone too", 0.0f, 1.0f, true, 1.0f, 0.0f } };

		saved.overrides.emplace_back().jointName = "no joint";

		std::vector<std::string> missing;
		const AnimatorComponent::State state = SceneModelTypes::RestoreAnimator(saved, animations, missing);

		CHECK(missing.size() == 4);
		REQUIRE(state.base.clips.size() == 2);
		CHECK(state.base.clips[0].fadeStartWeight == doctest::Approx(1.0f));
		CHECK(state.base.clips[0].weight == doctest::Approx(0.75f));
		CHECK(state.base.clips[1].weight == doctest::Approx(0.25f));
		CHECK(state.base.fadeTime == 1.0f);

		REQUIRE(state.layers.size() == 1);
		CHECK(state.layers[0].playback.clips.empty());
		CHECK(state.layers[0].mask.GetWeights()[5] == 0.5f);
		CHECK(state.overrides.empty());

		// the target of the fade is gone
		saved.base.clips[2].name = "gone";
		missing.clear();

		const AnimatorComponent::State other = SceneModelTypes::RestoreAnimator(saved, animations, missing);
		REQUIRE(other.base.clips.size() == 1);
		CHECK(other.base.clips[0].weight == 1.0f);
		CHECK(other.base.fadeTime == 0.0f);

		AnimatorComponent animator(std::make_shared<const AnimationSet>(animations));
		animator.SetState(other);
		animator.Update(0.1f);
		CHECK_FALSE(animator.GetModelMatrices().empty());
	}

	TEST_CASE("A skin finds its node by name, or is left out")
	{
		World original;
		const Entity root = original.scene.AddModelFromFile(fox.c_str(), 0.01f);
		const Entity mesh = original.GetRegistry().Get<HierarchyComponent>(root).children.front();

		MeshSource& source = original.GetRegistry().Get<MeshSourceComponent>(mesh).meshes.front();
		source.node += 3;

		const std::vector<std::byte> movedData = Save(original);

		World moved;
		const SceneLoadResult first = SceneFile::Load(moved.scene, movedData, moved.GetContext());
		CHECK(first.issues.empty());
		CHECK(moved.GetRegistry().Count<SkinComponent>() == 1);

		source.nodeName = "no such node";

		const std::vector<std::byte> goneData = Save(original);

		World gone;
		const SceneLoadResult second = SceneFile::Load(gone.scene, goneData, gone.GetContext());
		CHECK(CountIssues(second, "SkinComponent") == 1);
		CHECK(gone.GetRegistry().Count<SkinComponent>() == 0);
		CHECK(gone.GetRegistry().Count<AnimatorComponent>() == 1);
		CHECK(second.entities.size() == first.entities.size());
	}

	TEST_CASE("Moved assets are found by their ids")
	{
		const TemporaryLibrary before("before", { { 5, "Assets/Old/thing.gltf" } });
		const TemporaryLibrary after("after", { { 5, "Assets/New/other.gltf" } });
		const AssetLibrary oldLibrary(before.path);
		const AssetLibrary newLibrary(after.path);

		World original;
		const Entity thing = original.scene.CreateEntity("thing");
		original.GetRegistry().Add<ModelComponent>(thing) = { "Assets/Old/thing.gltf", 1.0f, "node" };

		const Entity unknown = original.scene.CreateEntity("unknown");
		original.GetRegistry().Add<ModelComponent>(unknown) = { "Assets/Nowhere/x.gltf", 1.0f, "node" };

		MeshSource source;
		source.type = MeshSourceType::ModelMesh;
		source.path = "Assets/Old/thing.gltf";
		original.GetRegistry().Add<MeshSourceComponent>(thing).meshes.push_back(source);

		const std::vector<std::byte> data = Save(original, &oldLibrary);

		World loaded;
		CHECK((SceneFile::Load(loaded.scene, data, loaded.GetContext(&newLibrary)).issues.empty()));
		CHECK(loaded.GetRegistry().Get<ModelComponent>(Find(loaded.scene, "thing")).filePath == "Assets/New/other.gltf");
		CHECK(loaded.GetRegistry().Get<MeshSourceComponent>(Find(loaded.scene, "thing")).meshes[0].path == "Assets/New/other.gltf");
		CHECK(loaded.GetRegistry().Get<ModelComponent>(Find(loaded.scene, "unknown")).filePath == "Assets/Nowhere/x.gltf");

		// a path which still leads to the asset stays as it is spelled
		World same;
		CHECK((SceneFile::Load(same.scene, data, same.GetContext(&oldLibrary)).issues.empty()));
		CHECK((Save(same, &oldLibrary) == data));
	}

	TEST_CASE("Moved textures of materials are found")
	{
		const TemporaryLibrary before("texture_before", { { 9, "Assets/Old/wood.png" } }, AssetType::Texture);
		const TemporaryLibrary after("texture_after", { { 9, "Assets/New/oak.png" } }, AssetType::Texture);
		const AssetLibrary oldLibrary(before.path);
		const AssetLibrary newLibrary(after.path);

		MaterialData wood;
		wood.filePath = "Assets/Old/";
		wood.properties.hasAnyMap = true;
		wood.properties.hasAlbedoMap = true;
		wood.properties.albedoMapPath = "wood.png";

		World original;
		original.scene.AddMaterialData("wood", wood);

		const std::vector<std::byte> data = Save(original, &oldLibrary);

		World loaded;
		CHECK((SceneFile::Load(loaded.scene, data, loaded.GetContext(&newLibrary)).issues.empty()));

		const MaterialData& result = loaded.scene.GetMaterialData().at("wood");
		CHECK(result.filePath + result.properties.albedoMapPath == "Assets/New/oak.png");

		World same;
		CHECK((SceneFile::Load(same.scene, data, same.GetContext(&oldLibrary)).issues.empty()));
		CHECK((Save(same, &oldLibrary) == data));
	}

	TEST_CASE("Shapes of models are saved by their description")
	{
		const std::shared_ptr<const PhysicsShape> mesh = ModelShapes::GetShared({ duck, 1.0f, ModelShapeType::Mesh });
		const std::shared_ptr<const PhysicsShape> hulls = ModelShapes::GetShared({ duck, 2.0f, ModelShapeType::ConvexParts });
		const std::shared_ptr<const PhysicsShape> compound = std::make_shared<PhysicsCompoundShape>(std::vector<PhysicsCompoundPart>{
			{ mesh, { 1.0f, 0.0f, 0.0f } } });

		World original;

		const auto addBody = [&](const std::string& name, std::shared_ptr<const PhysicsShape> shape, PhysicsMotionType type)
			{
				PhysicsBodyDescription description;
				description.shape = std::move(shape);
				description.motionType = type;

				original.scene.AddPhysicsBody(original.scene.CreateEntity(name), *original.physics, description);
			};

		addBody("mesh", mesh, PhysicsMotionType::Static);
		addBody("second mesh", mesh, PhysicsMotionType::Static);
		addBody("hulls", hulls, PhysicsMotionType::Dynamic);
		addBody("compound", compound, PhysicsMotionType::Static);

		const std::vector<std::byte> data = Save(original);

		// the triangles of the duck alone take over 100000 bytes
		MESSAGE("size " << data.size());
		CHECK(data.size() < 4000);

		World loaded;
		LoadAndCompare(data, loaded);

		const auto getShape = [&](const std::string& name)
			{
				return loaded.GetRegistry().Get<PhysicsComponent>(Find(loaded.scene, name)).description.shape;
			};

		CHECK((getShape("mesh") == mesh));
		CHECK((getShape("second mesh") == mesh));
		CHECK((getShape("hulls") == hulls));
		CHECK(getShape("compound")->GetType() == PhysicsShapeType::Compound);

		// as if the model was gone
		const std::uint64_t id = AssetLibrary::GetShared().Require(duck, AssetType::Model).GetValue();
		const TemporaryLibrary library("gone", { { id, "Assets/Gone/gone.gltf" } });
		const AssetLibrary gone(library.path);

		World without;
		const SceneLoadResult result = SceneFile::Load(without.scene, data, without.GetContext(&gone));

		CHECK(result.entities.size() == 4);
		CHECK(CountIssues(result, "PhysicsBody", "gone.gltf") == 4);
		CHECK(without.GetRegistry().Count<PhysicsComponent>() == 0);
	}

	TEST_CASE("Refused values leave out only their component")
	{
		static const bool isRegistered = []()
			{
				ComponentTypes::Register<Limited>([](const Limited& limited)
					{
						THROW_INTERNAL_ERROR_IF("Value is too large", limited.value > 10.0f);
					});

				return true;
			}();

		static_cast<void>(isRegistered);

		World original;
		Registry& registry = original.GetRegistry();

		// each entity has water too, which has to stay
		const auto create = [&](const std::string& name, DirectX::XMFLOAT3 position = {})
			{
				const Entity entity = original.scene.CreateEntity(name);
				registry.Add<WaterComponent>(entity);
				registry.Get<TransformComponent>(entity).SetPosition(position);

				return entity;
			};

		const auto addBody = [&](Entity entity, std::shared_ptr<const PhysicsShape> shape)
			{
				PhysicsBodyDescription description;
				description.shape = std::move(shape);
				description.motionType = PhysicsMotionType::Dynamic;

				return original.scene.AddPhysicsBody(entity, *original.physics, description).body.get();
			};

		const std::shared_ptr<const PhysicsShape> box = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f });

		addBody(create("heavy"), box)->SetMass(1.0e13f);
		addBody(create("far", { 2.0e9f, 0.0f, 0.0f }), box);
		addBody(create("tiny"), std::make_shared<PhysicsSphereShape>(0.00001f));
		addBody(create("fine"), box);

		registry.Add<CameraComponent>(create("camera")).settings.farZ = 0.1f;
		registry.Add<LodComponent>(create("levels")).levels = { { 0.25f, { 0 } }, { 0.5f, { 1 } } };
		registry.Add<Limited>(create("game")).value = 20.0f;

		const std::vector<std::byte> data = Save(original);

		World loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, data, loaded.GetContext());

		for (const std::string& issue : result.issues)
			MESSAGE(issue);

		CHECK(result.issues.size() == 6);
		CHECK(CountIssues(result, "heavy", "PhysicsBody") == 1);
		CHECK(CountIssues(result, "far", "PhysicsBody") == 1);
		CHECK(CountIssues(result, "tiny", "PhysicsBody") == 1);
		CHECK(CountIssues(result, "camera", "Camera") == 1);
		CHECK(CountIssues(result, "levels", "LevelsOfDetail") == 1);
		CHECK(CountIssues(result, "game", "SceneTestLimited") == 1);

		CHECK(result.entities.size() == 7);
		CHECK(loaded.GetRegistry().Count<WaterComponent>() == 7);
		CHECK(loaded.GetRegistry().Count<PhysicsComponent>() == 1);
		CHECK(loaded.GetRegistry().Count<CameraComponent>() == 0);
		CHECK(loaded.GetRegistry().Count<LodComponent>() == 0);
		CHECK(loaded.GetRegistry().Count<Limited>() == 0);
		CHECK(loaded.GetRegistry().Get<TransformComponent>(Find(loaded.scene, "far")).GetPosition().x == 2.0e9f);
	}

	TEST_CASE("Models, shapes, lights, decals and audio come back together")
	{
		World original;
		FillModels(original);

		auto image = std::make_shared<DecalImage>();
		image->width = 1;
		image->height = 1;
		image->pixels = { 0xFF102030 };

		auto material = std::make_shared<DecalMaterial>();
		material->albedo = image;

		const Entity stain = original.scene.CreateEntity("stain");
		original.GetRegistry().Add<DecalComponent>(stain).material = material;

		const auto clip = original.audio->LoadClip("Assets/Audio/Clap.wav");
		original.scene.AddAudioSource(original.scene.CreateEntity("speaker"), *original.audio, clip, {});
		original.scene.AddAudioReverbVolume(original.scene.CreateEntity("room"), *original.audio, {});

		PhysicsBodyDescription body;
		body.shape = ModelShapes::GetShared({ duck, 1.0f, ModelShapeType::ConvexParts });
		original.scene.AddPhysicsBody(original.scene.CreateEntity("crate"), *original.physics, body);

		original.scene.UpdateHeadless();
		const std::vector<std::byte> data = Save(original);

		// the importer reads all of it without knowing the types
		SceneFile::CheckContent(data);
		CHECK_THROWS_AS(SceneFile::CheckContent(std::span(data).first(data.size() - 1)), ErrorHandler::Exception);

		World loaded;
		LoadAndCompare(data, loaded);

		CHECK(loaded.GetRegistry().Count<ModelComponent>() == original.GetRegistry().Count<ModelComponent>());
		CHECK(loaded.GetRegistry().Count<AnimatorComponent>() == original.GetRegistry().Count<AnimatorComponent>());
		CHECK(loaded.GetRegistry().Count<DecalComponent>() == 1);
		CHECK(loaded.GetRegistry().Count<AudioSourceComponent>() == 1);
		CHECK(loaded.GetRegistry().Count<AudioReverbVolumeComponent>() == 1);
		CHECK(loaded.GetRegistry().Count<PhysicsComponent>() == 1);
	}
}
