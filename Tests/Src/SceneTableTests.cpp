// what scene files hold in tables: decals, foliage, render textures and audio, and scenes as assets
#include "Assets/AssetLibrary.h"
#include "Assets/AssetList.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "HeadlessApplication.h"
#include "Importer/AssetImport.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/AudioGeometryComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/CameraRenderTargetComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/FoliageComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>

namespace
{
	namespace fs = std::filesystem;

	constexpr const char* clipPath = "Assets/Audio/Clap.wav";
	constexpr const char* imagePath = "Assets/Images/brickwall.jpg";

	struct TableWorld
	{
		std::unique_ptr<AudioSystem> audio = AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions());
		std::unique_ptr<AudioBus> music = audio->CreateBus("music");
		Scene scene;

		TableWorld() = default;
		TableWorld(const TableWorld&) = delete;
		TableWorld& operator=(const TableWorld&) = delete;

		SceneLoadContext GetContext()
		{
			SceneLoadContext context;
			context.audio = audio.get();
			context.findBus = [this](std::string_view name) { return name == music->GetName() ? music.get() : nullptr; };

			return context;
		}

		Registry& GetRegistry()
		{
			return scene.GetRegistry();
		}

		Entity Find(const std::string& name)
		{
			const Entity entity = scene.FindEntity(name);
			REQUIRE_FALSE(entity.IsNull());

			return entity;
		}

		template<class T>
		T& Get(const std::string& name)
		{
			return GetRegistry().Get<T>(Find(name));
		}

		template<class T>
		T& Add(const std::string& name)
		{
			return GetRegistry().Add<T>(scene.CreateEntity(name));
		}
	};

	// loads into the empty world and checks that saving it again gives the same bytes
	void LoadAndCompare(const std::vector<std::byte>& data, TableWorld& loaded)
	{
		const SceneLoadResult result = SceneFile::Load(loaded.scene, data, loaded.GetContext());

		CHECK(result.issues.empty());
		CHECK((SceneFile::Save(loaded.scene).data == data));
	}

	bool Contains(const std::vector<std::string>& issues, const std::string& first, const std::string& second)
	{
		return std::ranges::any_of(issues, [&](const std::string& issue)
			{
				return issue.find(first) != std::string::npos && issue.find(second) != std::string::npos;
			});
	}

	std::shared_ptr<const DecalImage> MakeImage(unsigned int width, unsigned int height, std::uint32_t color)
	{
		auto image = std::make_shared<DecalImage>();
		image->width = width;
		image->height = height;

		for (unsigned int i = 0; i < width * height; i++)
			image->pixels.push_back(color + i);

		return image;
	}

	std::shared_ptr<const FoliageField> MakeField()
	{
		FoliageScatterSettings settings;
		settings.areaMin = { -2.0f, -2.0f };
		settings.areaMax = { 2.0f, 2.0f };
		settings.density = 2.0f;
		settings.cellSize = 2.0f;

		FoliageKind grass;
		grass.vertices = Foliage::CreateGrassTuft(1, 0.3f, 0.05f, 0.05f);
		grass.weight = 2.0f;
		grass.baseColor = { 0.1f, 0.2f, 0.3f };
		grass.minScale = 0.5f;

		FoliageKind other = grass;
		other.weight = 1.0f;
		other.maxScale = 2.0f;

		return std::make_shared<const FoliageField>(Foliage::Scatter(settings, { grass, other }));
	}

	// a render texture of which only the size can be asked, every number in it is 64
	std::shared_ptr<RenderTexture> MakeFakeTexture()
	{
		static std::array<std::uint32_t, 64> memory = []()
			{
				std::array<std::uint32_t, 64> values;
				values.fill(64);
				return values;
			}();

		return std::shared_ptr<RenderTexture>(std::shared_ptr<void>(), reinterpret_cast<RenderTexture*>(memory.data()));
	}

	void AddDecals(TableWorld& world)
	{
		const auto dirt = MakeImage(3, 2, 0xFF102030);

		auto first = std::make_shared<DecalMaterial>();
		first->albedo = dirt;
		first->normal = MakeImage(1, 1, 0xFFFF8080);
		first->color = { 0.5f, 0.25f, 0.125f };

		auto second = std::make_shared<DecalMaterial>();
		second->albedo = dirt;
		second->roughness = 0.75f;

		auto third = std::make_shared<DecalMaterial>();
		third->albedoPath = imagePath;

		for (const auto& [name, material] : std::initializer_list<std::pair<const char*, std::shared_ptr<const DecalMaterial>>>{
			{ "one", first }, { "two", first }, { "three", second }, { "four", third }, { "none", nullptr } })
		{
			DecalComponent& decal = world.Add<DecalComponent>(name);
			decal.material = material;
			decal.opacity = 0.5f;
			decal.fadeStartAngle = 0.25f;
			decal.fadeEndAngle = 0.75f;
			decal.normalStrength = 2.0f;
			decal.sortOrder = -3;
		}
	}

	void AddFoliage(TableWorld& world)
	{
		const auto field = MakeField();

		for (const char* name : { "meadow", "copy" })
		{
			FoliageComponent& foliage = world.Add<FoliageComponent>(name);
			foliage.field = field;
			foliage.settings = { 1.0f, 2.0f, 0.5f, 3.0f, 0.2f, 0.4f, 0.6f };
		}
	}

	void AddRenderTargets(TableWorld& world)
	{
		const auto texture = MakeFakeTexture();

		CameraRenderTargetComponent& target = world.Add<CameraRenderTargetComponent>("mirror");
		target.texture = texture;
		target.enabled = false;
		target.updateInterval = 3;

		MaterialData material;
		material.properties.renderTexture = texture;
		world.scene.AddMaterialData("glass", material);
	}

	// one of two sources plays a clip from memory, the other one streams it
	void AddSources(TableWorld& world)
	{
		const auto clip = world.audio->LoadClip(clipPath);
		const auto stream = world.audio->LoadClip(clipPath, AudioLoadMode::Stream);

		AudioSourceDescription description;
		description.isSpatial = false;
		description.minDistance = 2.0f;
		description.maxDistance = 30.0f;
		description.radius = 0.25f;
		description.directivity = 0.5f;
		description.dopplerFactor = 2.0f;
		description.hasOcclusion = false;
		description.hasReflections = false;

		for (const char* name : { "first", "second", "third" })
		{
			const Entity entity = world.scene.CreateEntity(name);
			AudioSourceComponent& audio = world.scene.AddAudioSource(entity, *world.audio, std::string(name) == "third" ? stream : clip, description);

			// changed after its creation
			audio.source->SetVolume(0.5f);
			audio.source->SetPitch(1.5f);
			audio.source->SetLooping(true);
			audio.source->SetPriority(7);
			audio.source->SetReflectionsVolume(0.25f);
		}

		AudioSourceDescription onBus;
		onBus.bus = world.music.get();
		world.scene.AddAudioSource(world.scene.CreateEntity("band"), *world.audio, clip, onBus).source->Play();
	}

	void AddGeometry(TableWorld& world)
	{
		auto mesh = std::make_shared<AudioGeometryMesh>();
		mesh->vertices = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } };
		mesh->indices = { 0, 1, 2 };

		const Entity parent = world.scene.CreateEntity("house");
		world.GetRegistry().Get<TransformComponent>(parent).SetScale({ 2.0f, 3.0f, -1.0f });

		for (const char* name : { "wall", "door" })
		{
			const Entity entity = world.scene.CreateEntity(name);
			world.scene.SetParent(entity, parent);
			world.GetRegistry().Get<TransformComponent>(entity).SetScale({ 4.0f, 1.0f, 1.0f });
			world.scene.AddAudioGeometry(entity, *world.audio, mesh, AudioMaterial::Wood(), std::string(name) == "door");
		}
	}

	struct TemporaryProject
	{
		fs::path root;
		AssetImport::Options options;

		TemporaryProject()
		{
			root = fs::temp_directory_path() / ("TeleiosScene_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			fs::create_directories(root / "Assets");

			options.root = root;
			options.contentFolder = root / "Build" / "Content";
		}

		~TemporaryProject()
		{
			std::error_code error;
			fs::remove_all(root, error);
		}
	};
}

TEST_SUITE("SceneTables")
{
	TEST_CASE("Decals, their materials and images come back and stay shared")
	{
		TableWorld original;
		AddDecals(original);

		const SceneSaveResult saved = SceneFile::Save(original.scene);
		CHECK(saved.issues.empty());

		TableWorld loaded;
		LoadAndCompare(saved.data, loaded);

		const DecalComponent& one = loaded.Get<DecalComponent>("one");
		const DecalComponent& three = loaded.Get<DecalComponent>("three");
		const DecalComponent& four = loaded.Get<DecalComponent>("four");

		REQUIRE(one.material != nullptr);
		CHECK(one.material == loaded.Get<DecalComponent>("two").material);
		CHECK(loaded.Get<DecalComponent>("none").material == nullptr);
		CHECK(one.material->albedo == three.material->albedo);
		CHECK(one.material->albedo->pixels == original.Get<DecalComponent>("one").material->albedo->pixels);
		CHECK(one.material->albedo->width == 3);
		CHECK(one.material->normal->pixels.size() == 1);
		CHECK(one.material->color.y == 0.25f);
		CHECK_FALSE(one.material->roughness.has_value());
		CHECK(three.material->roughness == 0.75f);
		CHECK(four.material->albedoPath == imagePath);
		CHECK(one.opacity == 0.5f);
		CHECK(one.fadeStartAngle == 0.25f);
		CHECK(one.fadeEndAngle == 0.75f);
		CHECK(one.normalStrength == 2.0f);
		CHECK(one.sortOrder == -3);
	}

	TEST_CASE("A foliage field comes back and stays shared")
	{
		TableWorld original;
		AddFoliage(original);

		const SceneSaveResult saved = SceneFile::Save(original.scene);
		CHECK(saved.issues.empty());

		TableWorld loaded;
		LoadAndCompare(saved.data, loaded);

		const FoliageComponent& foliage = loaded.Get<FoliageComponent>("meadow");
		const FoliageField& first = *original.Get<FoliageComponent>("meadow").field;

		CHECK(foliage.field == loaded.Get<FoliageComponent>("copy").field);
		CHECK(foliage.settings.roughness == 0.6f);
		CHECK(foliage.settings.endDistance == 2.0f);
		REQUIRE(foliage.field->instances.size() == first.instances.size());
		REQUIRE(foliage.field->cells.size() == first.cells.size());
		CHECK(std::memcmp(foliage.field->instances.data(), first.instances.data(), first.instances.size() * sizeof(FoliageInstance)) == 0);
		CHECK(foliage.field->cells.back().kind == first.cells.back().kind);
		CHECK(foliage.field->cells.back().bounds.max.y == first.cells.back().bounds.max.y);
		CHECK(foliage.field->kinds[1].maxScale == 2.0f);
		CHECK(foliage.field->kinds[1].vertices.size() == first.kinds[1].vertices.size());
	}

	TEST_CASE("Render textures are left out without a GPU")
	{
		TableWorld original;
		AddRenderTargets(original);

		const SceneSaveResult saved = SceneFile::Save(original.scene);
		CHECK(saved.issues.empty());

		TableWorld loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data);

		CHECK(result.entities.size() == 1);
		CHECK(result.issues.size() == 2);
		CHECK(Contains(result.issues, "mirror", "CameraRenderTargetComponent"));
		CHECK(Contains(result.issues, "Material glass", "GPU"));
		CHECK_FALSE(loaded.GetRegistry().Has<CameraRenderTargetComponent>(loaded.Find("mirror")));
		CHECK(loaded.scene.GetMaterialData().empty());
	}

	TEST_CASE("Audio sources come back with what was changed on them")
	{
		TableWorld original;
		AddSources(original);

		const SceneSaveResult saved = SceneFile::Save(original.scene);
		CHECK(saved.issues.empty());

		TableWorld loaded;
		LoadAndCompare(saved.data, loaded);

		const AudioSourceComponent& first = loaded.Get<AudioSourceComponent>("first");
		const AudioSourceComponent& third = loaded.Get<AudioSourceComponent>("third");
		const AudioSourceComponent& band = loaded.Get<AudioSourceComponent>("band");

		CHECK(first.clip == loaded.Get<AudioSourceComponent>("second").clip);
		CHECK(first.clip != third.clip);
		CHECK(first.clip == band.clip);
		CHECK(first.clip->GetPath() == clipPath);
		CHECK(first.clip->GetLoadMode() == AudioLoadMode::Decode);
		CHECK(third.clip->GetLoadMode() == AudioLoadMode::Stream);
		CHECK(first.source->GetVolume() == 0.5f);
		CHECK(first.source->GetPitch() == 1.5f);
		CHECK(first.source->IsLooping());
		CHECK(first.source->GetPriority() == 7);
		CHECK(first.source->GetReflectionsVolume() == 0.25f);
		CHECK_FALSE(first.source->IsPlaying());
		CHECK_FALSE(first.description.isSpatial);
		CHECK(first.description.maxDistance == 30.0f);
		CHECK(first.description.dopplerFactor == 2.0f);
		CHECK(first.source->GetOutputBus() == nullptr);
		CHECK(band.source->GetOutputBus() == loaded.music.get());
		CHECK(band.source->IsPlaying());
	}

	TEST_CASE("What of audio sources can't be saved or found is reported")
	{
		TableWorld original;
		AddSources(original);

		const std::vector<float> samples(100, 0.0f);
		original.scene.AddAudioSource(original.scene.CreateEntity("made"), *original.audio, original.audio->CreateClip(samples, 1, 48000));
		original.Get<AudioSourceComponent>("first").source->AddEffect(std::make_shared<AudioLowPassEffect>(1000.0f));

		SceneSaveResult saved = SceneFile::Save(original.scene);

		CHECK(saved.issues.size() == 2);
		CHECK(Contains(saved.issues, "made", "samples"));
		CHECK(Contains(saved.issues, "first", "effects"));

		SUBCASE("an unknown bus")
		{
			TableWorld loaded;
			SceneLoadContext context = loaded.GetContext();
			context.findBus = nullptr;

			const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data, context);

			CHECK(result.issues.size() == 1);
			CHECK(Contains(result.issues, "band", "music"));
			CHECK(loaded.Get<AudioSourceComponent>("band").source->GetOutputBus() == nullptr);
		}

		SUBCASE("a moved and a missing clip file")
		{
			const auto replace = [&saved](std::span<const std::byte> from, std::span<const std::byte> to)
				{
					for (auto found = std::search(saved.data.begin(), saved.data.end(), from.begin(), from.end()); found != saved.data.end();
						found = std::search(found + 1, saved.data.end(), from.begin(), from.end()))
						std::ranges::copy(to, found);
				};

			const std::string oldName = "Clap.wav", newName = "Nope.wav";
			replace(std::as_bytes(std::span(oldName)), std::as_bytes(std::span(newName)));

			// the id still finds it
			TableWorld moved;
			const SceneLoadResult found = SceneFile::Load(moved.scene, saved.data, moved.GetContext());
			CHECK(found.issues.empty());
			CHECK(moved.Get<AudioSourceComponent>("first").clip->GetPath() == clipPath);

			const std::uint64_t id = AssetLibrary::GetShared().Find(clipPath, AssetType::Audio).GetValue();
			const std::uint64_t unknown = id ^ 1;
			replace(std::as_bytes(std::span(&id, 1)), std::as_bytes(std::span(&unknown, 1)));

			TableWorld missing;
			const SceneLoadResult result = SceneFile::Load(missing.scene, saved.data, missing.GetContext());

			CHECK(result.issues.size() == 4);
			CHECK(Contains(result.issues, "band", "Nope.wav"));
			CHECK_FALSE(missing.GetRegistry().Has<AudioSourceComponent>(missing.Find("first")));
		}

		SUBCASE("without an audio system")
		{
			TableWorld loaded;

			const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data);

			// the sources, not their clips, which nothing is loaded for
			REQUIRE(result.issues.size() == 1);
			CHECK(result.issues.front().find("AudioSource") != std::string::npos);
			CHECK(result.entities.size() == original.scene.GetRegistry().GetEntityCount());
			CHECK(loaded.GetRegistry().Count<AudioSourceComponent>() == 0);
		}
	}

	TEST_CASE("Audio geometry comes back and shares its mesh")
	{
		TableWorld original;
		AddGeometry(original);

		const SceneSaveResult saved = SceneFile::Save(original.scene);
		CHECK(saved.issues.empty());

		TableWorld loaded;
		LoadAndCompare(saved.data, loaded);

		const AudioGeometryComponent& wall = loaded.Get<AudioGeometryComponent>("wall");
		const AudioGeometryComponent& door = loaded.Get<AudioGeometryComponent>("door");

		REQUIRE(wall.mesh != nullptr);
		CHECK(wall.mesh == door.mesh);
		// without the scale, which is applied when the geometry is added
		CHECK(wall.mesh->vertices[2].x == 1.0f);
		CHECK((wall.mesh->indices == std::vector<unsigned int>{ 0, 1, 2 }));
		CHECK(door.isMovable);
		CHECK_FALSE(wall.isMovable);
		CHECK(wall.material.transmission.x == AudioMaterial::Wood().transmission.x);

		TableWorld without;
		CHECK(SceneFile::Load(without.scene, saved.data).issues.size() == 1);
		CHECK(without.GetRegistry().Count<AudioGeometryComponent>() == 0);
	}

	TEST_CASE("Refused values leave only their component out")
	{
		TableWorld original;

		DecalComponent& decal = original.Add<DecalComponent>("decal");
		decal.opacity = std::numeric_limits<float>::quiet_NaN();

		auto broken = std::make_shared<DecalImage>(*MakeImage(2, 2, 0));
		broken->pixels.pop_back();
		auto material = std::make_shared<DecalMaterial>();
		material->albedo = broken;
		original.Add<DecalComponent>("image").material = material;

		auto field = std::make_shared<FoliageField>(*MakeField());
		field->cells.back().instanceCount += 1;
		original.Add<FoliageComponent>("meadow").field = field;

		original.Add<CameraRenderTargetComponent>("target").updateInterval = 0;

		const auto clip = original.audio->LoadClip(clipPath);
		const Entity source = original.scene.CreateEntity("source");
		original.scene.AddAudioSource(source, *original.audio, clip).description.minDistance = 0.0f;

		AddGeometry(original);
		original.Get<AudioGeometryComponent>("wall").material.scattering = 2.0f;

		const SceneSaveResult saved = SceneFile::Save(original.scene);

		TableWorld loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data, loaded.GetContext());

		CHECK(result.entities.size() == 8);
		CHECK(Contains(result.issues, "Entity decal", "DecalComponent"));
		CHECK(Contains(result.issues, "Entity image", "wrong size"));
		CHECK(Contains(result.issues, "Entity meadow", "out of range"));
		CHECK(Contains(result.issues, "Entity target", "interval"));
		CHECK(Contains(result.issues, "Entity source", "minimal distance"));
		CHECK(Contains(result.issues, "Entity wall", "AudioGeometryComponent"));
		CHECK_FALSE(loaded.GetRegistry().Has<DecalComponent>(loaded.Find("decal")));
		CHECK_FALSE(loaded.GetRegistry().Has<DecalComponent>(loaded.Find("image")));
		CHECK_FALSE(loaded.GetRegistry().Has<FoliageComponent>(loaded.Find("meadow")));
		CHECK_FALSE(loaded.GetRegistry().Has<AudioSourceComponent>(loaded.Find("source")));
		CHECK_FALSE(loaded.GetRegistry().Has<AudioGeometryComponent>(loaded.Find("wall")));
		CHECK(loaded.GetRegistry().Has<AudioGeometryComponent>(loaded.Find("door")));
	}

	TEST_CASE("A file without tables has none")
	{
		TableWorld world;
		world.scene.CreateEntity("thing");

		const std::vector<std::byte> data = SceneFile::Save(world.scene).data;

		SceneFile::CheckContent(data);

		std::vector<std::byte> longer = data;
		longer.insert(longer.end(), 4, std::byte{ 0 });

		TableWorld loaded;
		CHECK_THROWS_AS(SceneFile::Load(loaded.scene, longer), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneFile::CheckContent(longer), ErrorHandler::Exception);
	}

	TEST_CASE("Cut off and flipped tables throw or give a valid scene")
	{
		void (*add)(TableWorld&) = nullptr;

		SUBCASE("decals") { add = AddDecals; }
		SUBCASE("foliage") { add = AddFoliage; }
		SUBCASE("render textures") { add = AddRenderTargets; }
		SUBCASE("audio clips") { add = AddSources; }
		SUBCASE("audio geometry") { add = AddGeometry; }

		TableWorld original;
		add(original);

		const std::vector<std::byte> data = SceneFile::Save(original.scene).data;

		TableWorld world;

		const auto tryLoad = [&](std::span<const std::byte> damaged)
			{
				try
				{
					const SceneLoadResult result = SceneFile::Load(world.scene, damaged, world.GetContext());

					world.scene.UpdateHeadless();
					SceneFile::Save(world.scene);

					for (const Entity entity : result.roots)
						world.scene.DestroyEntity(entity);
				}
				catch (const ErrorHandler::Exception&)
				{
				}

				world.scene.UpdateHeadless();

				// frees what destroyed sources leave to the simulation, which is many gigabytes over all loads
				world.scene.UpdateAudio(*world.audio, 0.01f);

				REQUIRE(world.GetRegistry().GetEntityCount() == 0);
			};

		for (size_t length = 0; length < data.size(); length++)
		{
			CAPTURE(length);
			tryLoad(std::span(data).first(length));
		}

		for (size_t i = 0; i < data.size(); i++)
			for (const unsigned int mask : { 0x01u, 0x80u, 0xFFu })
			{
				CAPTURE(i);
				CAPTURE(mask);

				std::vector<std::byte> damaged = data;
				damaged[i] ^= static_cast<std::byte>(mask);

				tryLoad(damaged);
			}

		// cut off content is never taken by the importer's check, except exactly before the tables
		CHECK_THROWS_AS(SceneFile::CheckContent(std::span(data).first(data.size() - 1)), ErrorHandler::Exception);
	}

	TEST_CASE("A scene is imported and loaded by path and id")
	{
		TemporaryProject project;

		fs::create_directories(project.root / "Assets" / "Images");
		fs::copy_file(std::string("../../") + imagePath, project.root / imagePath);

		REQUIRE(AssetImport::Add(project.options, imagePath));
		REQUIRE(AssetImport::Import(project.options).errors.empty());

		{
			const AssetLibrary library(project.options.contentFolder);

			TableWorld original;
			auto material = std::make_shared<DecalMaterial>();
			material->albedoPath = imagePath;
			original.Add<DecalComponent>("poster").material = material;

			const SceneSaveResult saved = SceneFile::SaveToFile(original.scene, project.root / "Assets" / "level.scene", &library);
			CHECK(saved.issues.empty());
		}

		REQUIRE(AssetImport::Add(project.options, "Assets/level.scene"));
		CHECK_FALSE(AssetImport::Add(project.options, "Assets/level.scene"));
		REQUIRE(AssetImport::Import(project.options).errors.empty());

		// the image moves and keeps its id, which the scene finds it by
		const fs::path listFile = project.root / AssetImport::listPath;
		std::string list;
		{
			std::ifstream file(listFile, std::ios::binary);
			list.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		}

		list.replace(list.find(imagePath), std::strlen(imagePath), "Assets/Images/moved.jpg");
		std::ofstream(listFile, std::ios::binary | std::ios::trunc) << list;
		fs::rename(project.root / imagePath, project.root / "Assets" / "Images" / "moved.jpg");

		REQUIRE(AssetImport::Import(project.options).errors.empty());

		{
			const AssetLibrary library(project.options.contentFolder);

			for (const bool isByPath : { true, false })
			{
				TableWorld loaded;
				SceneLoadContext context = loaded.GetContext();
				context.assets = &library;

				const SceneLoadResult result = isByPath
					? SceneFile::LoadAsset(loaded.scene, "Assets/level.scene", context)
					: SceneFile::LoadAsset(loaded.scene, library.Find("Assets/level.scene", AssetType::Scene), context);

				CHECK(result.issues.empty());
				CHECK(loaded.Get<DecalComponent>("poster").material->albedoPath == "Assets/Images/moved.jpg");
			}

			TableWorld loaded;
			SceneLoadContext context = loaded.GetContext();
			context.assets = &library;
			CHECK_THROWS_AS(SceneFile::LoadAsset(loaded.scene, "Assets/nothing.scene", context), ErrorHandler::Exception);
		}

		// a damaged source fails the import with its name
		std::ofstream(project.root / "Assets" / "level.scene", std::ios::binary | std::ios::trunc) << "no scene";

		const AssetImport::Result result = AssetImport::Import(project.options);
		REQUIRE(result.errors.size() == 1);
		CHECK(result.errors[0].find("level.scene") != std::string::npos);
	}
}
