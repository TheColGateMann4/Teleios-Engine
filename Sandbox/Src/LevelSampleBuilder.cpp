#include "LevelSampleBuilder.h"
#include "LevelSampleCheck.h"

#include "HeadlessApplication.h"
#include "Assets/AssetList.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/ModelShapes.h"
#include "Scene/Prefab.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/PrefabComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Macros/ErrorMacros.h"

#include <cstdio>

namespace
{
	using Float3 = DirectX::XMFLOAT3;

	constexpr const char* assetListPath = "Assets/AssetList.txt";
	constexpr const char* gltf = "Assets/Models/glTF/";

	DirectX::XMFLOAT4 Yaw(float yaw)
	{
		DirectX::XMFLOAT4 result;
		DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionRotationRollPitchYaw(0.0f, yaw, 0.0f));

		return result;
	}

	std::string GetModelPath(const char* model)
	{
		return std::string(gltf) + model + "/glTF/" + model + ".gltf";
	}

	// what Graphics would not be needed for, as parts of a headless application
	struct Builder
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		std::unique_ptr<AudioSystem> audio = AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions());
		Scene scene;

		Builder() = default;
		Builder(const Builder&) = delete;
		Builder(Builder&&) = delete;
		Builder& operator=(const Builder&) = delete;
		Builder& operator=(Builder&&) = delete;

		SceneLoadContext GetContext() const
		{
			return { nullptr, physics.get(), audio.get() };
		}

		Entity AddBox(const char* name, const char* material, Float3 size, Float3 position, float yaw = 0.0f)
		{
			return EntityFactory::CreatePrimitive(scene, material, { .type = PrimitiveType::Box, .halfExtents = { size.x * 0.5f, size.y * 0.5f, size.z * 0.5f } },
				position, Yaw(yaw), name);
		}

		void AddBody(Entity entity, std::shared_ptr<const PhysicsShape> shape, PhysicsMotionType motionType, float mass = 1.0f)
		{
			PhysicsBodyDescription description;
			description.shape = std::move(shape);
			description.motionType = motionType;
			description.mass = mass;
			description.friction = 0.6f;

			scene.AddPhysicsBody(entity, *physics, description);
		}

		// static body shaped like the primitive
		Entity AddSolidBox(const char* name, const char* material, Float3 size, Float3 position, float yaw = 0.0f)
		{
			const Entity entity = AddBox(name, material, size, position, yaw);
			AddBody(entity, PrimitiveMesh::GetPhysicsShape(scene.GetRegistry().Get<PrimitiveComponent>(entity).description), PhysicsMotionType::Static);

			return entity;
		}

		// turned around the up axis, on top of the rotation of the file
		Entity AddModel(const char* model, float scale, Float3 position, float yaw = 0.0f)
		{
			const Entity root = scene.AddModelFromFile(GetModelPath(model).c_str(), scale);

			THROW_INTERNAL_ERROR_IF("A model of the level can't be loaded", root.IsNull());

			TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(root);
			const DirectX::XMFLOAT4 turn = Yaw(yaw);
			transform.SetQuaternionRotation(DirectX::XMQuaternionMultiply(transform.GetQuaternionRotation(), DirectX::XMLoadFloat4(&turn)));
			transform.SetPosition(position);

			return root;
		}

		void AddModelBody(Entity root, ModelShapeType type, PhysicsMotionType motionType, float mass = 1.0f)
		{
			AddBody(root, ModelShapes::GetShared(scene.GetRegistry(), root, type), motionType, mass);
		}
	};

	void AddMaterials(Scene& scene)
	{
		scene.AddMaterialData("levelGround", Material::DescribeColored({ 0.25f, 0.24f, 0.22f }, 0.9f, 0.0f));
		scene.AddMaterialData("levelWall", Material::DescribeTextured("Assets/Images/brickwall.jpg", 0.85f, 0.0f));
		scene.AddMaterialData("levelCap", Material::DescribeColored({ 0.4f, 0.37f, 0.32f }, 0.8f, 0.0f));
		scene.AddMaterialData("levelStone", Material::DescribeColored({ 0.55f, 0.52f, 0.47f }, 0.7f, 0.0f));
		scene.AddMaterialData("levelWood", Material::DescribeColored({ 0.22f, 0.1f, 0.04f }, 0.6f, 0.0f));
		scene.AddMaterialData("levelIron", Material::DescribeColored({ 0.06f, 0.07f, 0.08f }, 0.45f, 0.8f));
		scene.AddMaterialData("levelRadio", Material::DescribeColored({ 0.55f, 0.06f, 0.04f }, 0.35f, 0.2f));
	}

	// walls, whose sound is blocked by audio geometry
	void AddWall(Builder& builder, Float3 position, float yaw)
	{
		const Float3 size = { 3.0f, 2.4f, 0.5f };
		const Entity wall = builder.AddSolidBox("Wall", "levelWall", size, position, yaw);

		builder.scene.AddAudioGeometry(wall, *builder.audio,
			PrimitiveMesh::GetAudioMesh(builder.scene.GetRegistry().Get<PrimitiveComponent>(wall).description, AudioMaterial::Brick()));

		builder.AddBox("Wall cap", "levelCap", { 3.04f, 0.16f, 0.62f }, { position.x, position.y + 0.5f * size.y + 0.08f, position.z }, yaw);
	}

	// a ring with a mark in the middle, painted on the ground
	std::shared_ptr<const DecalImage> CreateMarkImage()
	{
		constexpr unsigned int size = 64;

		std::shared_ptr<DecalImage> image = std::make_shared<DecalImage>();
		image->width = size;
		image->height = size;

		for (unsigned int y = 0; y < size; y++)
			for (unsigned int x = 0; x < size; x++)
			{
				const float u = (float(x) + 0.5f) / float(size) * 2.0f - 1.0f;
				const float v = (float(y) + 0.5f) / float(size) * 2.0f - 1.0f;
				const float radius = std::sqrt(u * u + v * v);
				const bool isPainted = (radius > 0.76f && radius < 0.95f) || (std::abs(u) + std::abs(v) < 0.4f);

				image->pixels.push_back(isPainted ? 0xFF1AA8F0u : 0u);
			}

		return image;
	}

	void CreateGround(Builder& builder)
	{
		builder.AddSolidBox("Ground", "levelGround", { 40.0f, 1.0f, 40.0f }, { 0.0f, -0.5f, 0.0f });

		for (int i = -2; i <= 2; i++)
			AddWall(builder, { 3.0f * float(i), 1.2f, 8.0f }, 0.0f);

		for (const float side : { -1.0f, 1.0f })
			for (int i = 0; i < 2; i++)
				AddWall(builder, { side * 7.75f, 1.2f, 6.25f - 3.0f * float(i) }, DirectX::XM_PIDIV2);

		const Entity mark = builder.scene.CreateEntity("Painted mark");
		TransformComponent& transform = builder.scene.GetRegistry().Get<TransformComponent>(mark);
		transform.SetPosition({ 0.0f, 0.0f, 0.0f });
		transform.SetEulerRotation({ DirectX::XM_PIDIV2, 0.0f, 0.0f }); // projects downwards
		transform.SetScale({ 3.4f, 3.4f, 0.4f });

		std::shared_ptr<DecalMaterial> material = std::make_shared<DecalMaterial>();
		material->albedo = CreateMarkImage();
		material->roughness = 0.5f;

		builder.scene.GetRegistry().Add<DecalComponent>(mark).material = std::move(material);
	}

	void CreateExhibits(Builder& builder)
	{
		// the helmet on a pedestal
		builder.AddSolidBox("Pedestal", "levelStone", { 1.1f, 1.0f, 1.1f }, { -3.2f, 0.5f, 3.5f }, 0.4f);
		builder.AddModelBody(builder.AddModel("DamagedHelmet", 0.7f, { -3.2f, 1.7f, 3.5f }, DirectX::XM_PI - 0.3f), ModelShapeType::Mesh, PhysicsMotionType::Static);

		// chess on a table
		builder.AddSolidBox("Table top", "levelWood", { 2.8f, 0.16f, 2.8f }, { 3.0f, 0.82f, 3.2f });

		for (const float x : { -1.2f, 1.2f })
			for (const float z : { -1.2f, 1.2f })
				builder.AddBox("Table leg", "levelWood", { 0.16f, 0.74f, 0.16f }, { 3.0f + x, 0.37f, 3.2f + z });

		builder.AddModelBody(builder.AddModel("ABeautifulGame", 4.6f, { 3.0f, 0.9f, 3.2f }), ModelShapeType::Mesh, PhysicsMotionType::Static);

		// ducks, which settle on the ground
		builder.AddModelBody(builder.AddModel("Duck", 0.55f, { -1.4f, 0.4f, 2.4f }, -0.8f), ModelShapeType::Convex, PhysicsMotionType::Dynamic, 2.0f);
		builder.AddModelBody(builder.AddModel("Duck", 0.35f, { -0.3f, 1.2f, 3.4f }, 2.6f), ModelShapeType::Convex, PhysicsMotionType::Dynamic, 1.0f);

		// animated characters, which have no colliders
		const Entity fox = builder.AddModel("Fox", 0.014f, { -5.2f, 0.0f, 1.2f }, 2.4f);
		builder.scene.GetRegistry().Get<AnimatorComponent>(fox).Play("Survey");

		const Entity man = builder.AddModel("CesiumMan", 1.15f, { 5.6f, 0.0f, 0.4f }, -2.4f);
		builder.scene.GetRegistry().Get<AnimatorComponent>(man).Play(0u);
	}

	void CreateRadio(Builder& builder)
	{
		const Entity radio = builder.AddSolidBox("Radio", "levelRadio", { 0.7f, 0.45f, 0.35f }, { -6.2f, 0.225f, 5.8f }, -0.5f);

		AudioSourceDescription description;
		description.isLooping = true;
		description.volume = 0.35f;
		description.minDistance = 2.0f;
		description.maxDistance = 40.0f;

		builder.scene.AddAudioSource(radio, *builder.audio, builder.audio->LoadClip("Assets/Audio/Melody.flac"), description).source->Play();
	}

	void CreateLightsAndCamera(Builder& builder)
	{
		Scene& scene = builder.scene;

		EntityFactory::CreateDirectionalLight(scene, { 0.85f, 0.55f, 0.0f }, { 3.4f, 3.1f, 2.7f });

		// lights of the exhibits, without balls in the air
		const auto addPointLight = [&scene](const char* name, Float3 position, Float3 color)
			{
				const Entity light = scene.CreateEntity(name);
				scene.GetRegistry().Get<TransformComponent>(light).SetPosition(position);

				PointLightComponent& component = scene.GetRegistry().Add<PointLightComponent>(light);
				component.color = color;
				component.range = 14.0f;
			};

		addPointLight("Helmet light", { -3.6f, 2.9f, 2.0f }, { 4.0f, 6.0f, 10.0f });
		addPointLight("Table light", { 3.2f, 3.2f, 1.6f }, { 9.0f, 6.5f, 4.0f });

		CameraSettings settings;
		settings.fovAngleY = DirectX::XMConvertToRadians(65.0f);
		settings.aspectRatio = 16.0f / 9.0f;

		const Entity camera = EntityFactory::CreateCamera(scene, { 0.0f, 3.9f, -5.0f }, { 0.38f, 0.0f, 0.0f }, &settings);
		scene.GetRegistry().Get<FreeCameraComponent>(camera).speed = 5.0f;
		scene.SetActiveCamera(camera);

		SceneEnvironment& environment = scene.GetEnvironment();
		environment.sky.mode = SkyMode::Gradient;
		environment.ambientSky = { 0.18f, 0.23f, 0.32f };
		environment.ambientGround = { 0.11f, 0.09f, 0.07f };
		environment.fog.enabled = true;
		environment.fog.density = 0.008f;

		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.toneMapping = ToneMapping::Aces;
		postProcess.bloom.enabled = true;
		postProcess.ambientOcclusion.enabled = true;
	}

	// templates of the prefabs, in a scene of their own
	Entity CreateCrateTemplate(Builder& builder)
	{
		const Entity crate = builder.AddModel("BoxTextured", 0.85f, { 0.0f, 0.5f, 0.0f });
		builder.AddModelBody(crate, ModelShapeType::Convex, PhysicsMotionType::Dynamic, 8.0f);

		return crate;
	}

	Entity CreateLampTemplate(Builder& builder)
	{
		const Entity post = builder.AddSolidBox("Lamp", "levelIron", { 0.16f, 2.6f, 0.16f }, { 0.0f, 1.3f, 0.0f });

		const Entity light = EntityFactory::CreatePointLight(builder.scene, { 0.0f, 1.45f, 0.0f }, { 12.0f, 8.0f, 3.5f });
		builder.scene.GetRegistry().Get<PointLightComponent>(light).range = 16.0f;
		builder.scene.GetRegistry().Get<LightSphereComponent>(light).diameter = 0.34f;
		builder.scene.SetParent(light, post);

		return post;
	}

	std::vector<std::byte> SavePrefab(const std::filesystem::path& root, const char* path, Entity (*createTemplate)(Builder&))
	{
		Builder builder;
		AddMaterials(builder.scene);

		const PrefabCreateResult created = Prefab::CreateFromEntity(builder.scene, createTemplate(builder));

		THROW_INTERNAL_ERROR_IF("A prefab of the level was not saved completely", !created.issues.empty());

		created.prefab->SaveToFile(root / path);
		std::printf("wrote %s, %zu bytes\n", path, created.prefab->GetData().size());

		return created.prefab->GetData();
	}

	AssetPath List(AssetList& list, const char* path, AssetType type)
	{
		if (const AssetListEntry* entry = list.Find(path, type))
			return { entry->id.GetValue(), entry->path };

		const AssetId id = list.Add(path, type);
		std::printf("listed %s\n", path);

		return { id.GetValue(), path };
	}

	// the program is in Build/<Configuration>/
	std::filesystem::path GetRepositoryRoot()
	{
		std::wstring path(32768, L'\0');
		path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));

		return std::filesystem::path(path).parent_path().parent_path().parent_path();
	}
}

int BuildLevelSample()
{
	const std::filesystem::path root = GetRepositoryRoot();

	THROW_INTERNAL_ERROR_IF("There is no asset list two folders above the program", !std::filesystem::is_regular_file(root / assetListPath));

	// the ids of the files are needed before they are imported
	AssetList list = AssetList::Load(root / assetListPath);
	const AssetPath crateAsset = List(list, LevelSample::cratePath, AssetType::Prefab);
	const AssetPath lampAsset = List(list, LevelSample::lampPath, AssetType::Prefab);
	List(list, LevelSample::scenePath, AssetType::Scene);

	const std::vector<std::byte> crate = SavePrefab(root, LevelSample::cratePath, CreateCrateTemplate);
	const std::vector<std::byte> lamp = SavePrefab(root, LevelSample::lampPath, CreateLampTemplate);

	Builder builder;
	AddMaterials(builder.scene);
	CreateGround(builder);
	CreateExhibits(builder);
	CreateRadio(builder);
	CreateLightsAndCamera(builder);

	const auto addInstances = [&builder](const std::vector<std::byte>& data, const AssetPath& asset, std::initializer_list<PrefabPlacement> placements)
		{
			const std::shared_ptr<Prefab> prefab = Prefab::FromData(data);

			for (const PrefabPlacement& placement : placements)
			{
				const PrefabInstance instance = prefab->Instantiate(builder.scene, builder.GetContext(), placement);

				THROW_INTERNAL_ERROR_IF("A prefab of the level was not added completely", !instance.issues.empty());

				// the prefab is not imported yet, so the instance doesn't know its file
				builder.scene.GetRegistry().Add<PrefabComponent>(instance.root).prefab = asset;
			}
		};

	addInstances(crate, crateAsset,
		{
			{ .position = Float3{ 0.9f, 0.43f, 5.4f }, .rotation = Yaw(0.2f) },
			{ .position = Float3{ 1.85f, 0.43f, 5.5f }, .rotation = Yaw(-0.3f) },
			{ .position = Float3{ 1.35f, 2.2f, 5.45f }, .rotation = Yaw(0.6f) }
		});

	addInstances(lamp, lampAsset,
		{
			{ .position = Float3{ -5.6f, 1.3f, 6.6f } },
			{ .position = Float3{ 5.8f, 1.3f, 6.6f } }
		});

	builder.scene.UpdateHeadless();

	const SceneSaveResult saved = SceneFile::SaveToFile(builder.scene, root / LevelSample::scenePath);

	for (const std::string& issue : saved.issues)
		std::printf("not saved: %s\n", issue.c_str());

	std::printf("wrote %s, %zu bytes, %s\n", LevelSample::scenePath, saved.data.size(), CheckLevel(builder.scene).ToText().c_str());

	const bool isListChanged = list.Save(root / assetListPath);

	std::printf("asset list %s. Build, or run AssetImporter, to import the files\n", isListChanged ? "changed" : "unchanged");
	std::fflush(stdout);

	return saved.issues.empty() ? 0 : 1;
}
