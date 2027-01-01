#include "WorldBuilder.h"
#include "WorldCar.h"
#include "WorldMap.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Assets/DataFile.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Decals.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/ModelShapes.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/WorldDescription.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "System/JobSystem.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainFile.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>

namespace
{
	using Float3 = DirectX::XMFLOAT3;

	// raise it when the world changes, so that it is built again
	constexpr int generatorVersion = 3;

	constexpr const char* crateModel = "Assets/Models/glTF/BoxTextured/glTF/BoxTextured.gltf";

	std::string GetStamp()
	{
		return std::format("world {} terrain {} scene {}", generatorVersion, TerrainFile::version, SceneFile::version);
	}

	std::filesystem::path GetStampPath()
	{
		return std::filesystem::path(WorldFiles::folder) / "World.stamp";
	}

	// numbers which are the same everywhere for a seed
	class Random
	{
	public:
		explicit Random(std::uint64_t seed)
			:
			m_state(seed)
		{}

		float Get(float low, float high)
		{
			m_state += 0x9E3779B97F4A7C15ull;

			std::uint64_t value = m_state;
			value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
			value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
			value ^= value >> 31;

			return low + (high - low) * static_cast<float>(value >> 40) / static_cast<float>(1u << 24);
		}

	private:
		std::uint64_t m_state;
	};

	void AddMaterials(Scene& scene)
	{
		scene.AddMaterialData("worldWall", Material::DescribeColored({ 0.62f, 0.56f, 0.46f }, 0.85f, 0.0f));
		scene.AddMaterialData("worldBrick", Material::DescribeTextured("Assets/Images/brickwall.jpg", 0.85f, 0.0f));
		scene.AddMaterialData("worldRoof", Material::DescribeColored({ 0.4f, 0.09f, 0.05f }, 0.7f, 0.0f));
		scene.AddMaterialData("worldDoor", Material::DescribeColored({ 0.18f, 0.09f, 0.04f }, 0.6f, 0.0f));
		scene.AddMaterialData("worldBark", Material::DescribeColored({ 0.16f, 0.09f, 0.045f }, 0.95f, 0.0f));
		scene.AddMaterialData("worldLeaves", Material::DescribeColored({ 0.035f, 0.13f, 0.025f }, 0.9f, 0.0f));
		scene.AddMaterialData("worldNeedles", Material::DescribeColored({ 0.02f, 0.075f, 0.035f }, 0.9f, 0.0f));
		scene.AddMaterialData("worldRock", Material::DescribeColored({ 0.27f, 0.26f, 0.24f }, 0.9f, 0.0f));
		scene.AddMaterialData("worldPost", Material::DescribeColored({ 0.75f, 0.73f, 0.68f }, 0.6f, 0.0f));
		scene.AddMaterialData("worldCellar", Material::DescribeColored({ 0.3f, 0.28f, 0.3f }, 0.9f, 0.0f));
		scene.AddMaterialData("worldTreasure", Material::DescribeColored({ 1.0f, 0.65f, 0.08f }, 0.35f, 0.1f));
		scene.AddMaterialData("worldCarPaint", Material::DescribeColored({ 0.5f, 0.02f, 0.02f }, 0.3f, 0.2f));
		scene.AddMaterialData("worldCarGlass", Material::DescribeColored({ 0.03f, 0.05f, 0.07f }, 0.1f, 0.4f));
		scene.AddMaterialData("worldTire", Material::DescribeColored({ 0.015f, 0.015f, 0.015f }, 0.9f, 0.0f));
	}

	DirectX::XMFLOAT4 Rotation(float pitch, float yaw, float roll = 0.0f)
	{
		DirectX::XMFLOAT4 result;
		DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionRotationRollPitchYaw(pitch, yaw, roll));

		return result;
	}

	// ring, dashes of the road and a dark stain
	std::shared_ptr<const DecalMaterial> CreateDecalMaterial(int kind)
	{
		constexpr unsigned int size = 64;

		std::shared_ptr<DecalImage> image = std::make_shared<DecalImage>();
		image->width = size;
		image->height = size;
		image->pixels.resize(size * size);

		for (unsigned int y = 0; y < size; y++)
			for (unsigned int x = 0; x < size; x++)
			{
				const float u = (static_cast<float>(x) + 0.5f) / (size * 0.5f) - 1.0f;
				const float v = (static_cast<float>(y) + 0.5f) / (size * 0.5f) - 1.0f;
				const float radius = std::hypot(u, v);

				// RGBA, red in the lowest byte
				std::uint32_t pixel = 0;

				if (kind == 0 && ((radius > 0.7f && radius < 0.95f) || radius < 0.25f))
					pixel = 0xFF20B0F0u;
				else if (kind == 1 && std::abs(u) < 0.2f && std::abs(v) < 0.8f)
					pixel = 0xE0E8E8E8u;
				else if (kind == 2 && radius < 0.95f)
					pixel = static_cast<std::uint32_t>(200.0f * (1.0f - radius)) << 24 | 0x00081018u;

				image->pixels[static_cast<size_t>(y) * size + x] = pixel;
			}

		std::shared_ptr<DecalMaterial> material = std::make_shared<DecalMaterial>();
		material->albedo = std::move(image);

		return material;
	}

	class RegionBuilder
	{
	public:
		RegionBuilder(PhysicsWorld& physics, int regionX, int regionZ, const std::array<std::shared_ptr<const DecalMaterial>, 3>& decals)
			:
			m_physics(physics),
			m_decals(decals),
			m_random(0x5EED0000ull + static_cast<std::uint64_t>(regionZ * WorldMap::regionsPerSide + regionX) * 7919ull),
			m_cornerX(WorldMap::GetCorner(regionX)),
			m_cornerZ(WorldMap::GetCorner(regionZ))
		{
			AddMaterials(m_scene);
		}

		Scene& Create(const AssetLibrary& library, AssetId tile, const std::string& tileName)
		{
			CreateGround(library, tile, tileName);
			CreateCar();
			CreateCellar();
			CreateHouses();
			CreatePosts();
			CreateTrees();
			CreateRocks();
			CreateDecals();

			m_scene.UpdateHeadless();

			return m_scene;
		}

	private:
		bool IsInside(float x, float z) const
		{
			return x >= m_cornerX && x < m_cornerX + WorldMap::regionSize && z >= m_cornerZ && z < m_cornerZ + WorldMap::regionSize;
		}

		// where nothing is put, so that the roads stay free
		bool IsBlocked(float x, float z, float margin) const
		{
			if (std::abs(z - WorldMap::GetRoadZ(x)) < 9.0f + margin || std::abs(x - WorldMap::GetCrossRoadX(z)) < 8.0f + margin)
				return true;

			if (std::abs(x - WorldMap::GetRiverX(z)) < 22.0f + margin || std::hypot(x - WorldMap::holeX, z - WorldMap::holeZ) < 28.0f + margin)
				return true;

			for (const Float3& house : m_houses)
				if (std::hypot(x - house.x, z - house.z) < 11.0f + margin)
					return true;

			return false;
		}

		Float3 GetPlace(float margin)
		{
			const float x = m_cornerX + m_random.Get(margin, WorldMap::regionSize - margin);
			const float z = m_cornerZ + m_random.Get(margin, WorldMap::regionSize - margin);

			return { x, WorldMap::GetHeight(x, z), z };
		}

		Entity Add(const char* name, const char* material, const PrimitiveDescription& description, Float3 position, DirectX::XMFLOAT4 rotation = EntityFactory::noRotation)
		{
			return EntityFactory::CreatePrimitive(m_scene, material, description, position, rotation, name);
		}

		void AddBody(Entity entity, std::shared_ptr<const PhysicsShape> shape, PhysicsMotionType motionType = PhysicsMotionType::Static, float mass = 1.0f)
		{
			PhysicsBodyDescription description;
			description.shape = std::move(shape);
			description.motionType = motionType;
			description.mass = mass;
			description.friction = 0.6f;

			m_scene.AddPhysicsBody(entity, m_physics, description);
		}

		Entity AddSolid(const char* name, const char* material, const PrimitiveDescription& description, Float3 position, DirectX::XMFLOAT4 rotation = EntityFactory::noRotation)
		{
			const Entity entity = Add(name, material, description, position, rotation);
			AddBody(entity, PrimitiveMesh::GetPhysicsShape(m_scene.GetRegistry().Get<PrimitiveComponent>(entity).description));

			return entity;
		}

		// every size of a basic shape is a mesh of its own, so there are only a few of each
		static float Pick(float value, float step)
		{
			return std::round(value / step) * step;
		}

		static PrimitiveDescription Box(float x, float y, float z)
		{
			return { .type = PrimitiveType::Box, .halfExtents = { x * 0.5f, y * 0.5f, z * 0.5f } };
		}

		void CreateGround(const AssetLibrary& library, AssetId tile, const std::string& name)
		{
			const Entity entity = m_scene.CreateEntity(name);

			m_scene.GetRegistry().Get<TransformComponent>(entity).SetPosition({ m_cornerX, 0.0f, m_cornerZ });
			m_scene.AddTerrain(entity, TerrainAssets::GetShared(library, tile));
			AddBody(entity, TerrainAssets::GetSharedShape(library, tile));
		}

		void CreateCar()
		{
			const float x = WorldMap::carStartX;
			const float z = WorldMap::GetRoadZ(x) - 4.0f;

			if (IsInside(x, z))
				WorldCar::CreateEntities(m_scene, { x, WorldMap::GetHeight(x, z) + 1.0f, z }, DirectX::XM_PIDIV2);
		}

		void CreateCellar()
		{
			const float x = WorldMap::holeX;
			const float z = WorldMap::holeZ;

			if (!IsInside(x, z))
				return;

			constexpr float half = 6.0f;
			const float floor = WorldMap::GetHeight(x, z) - WorldMap::cellarDepth;
			const float wallHeight = WorldMap::cellarDepth - 0.1f;
			const float wallY = floor + 0.5f * wallHeight;

			AddSolid("Cellar floor", "worldCellar", Box(2.0f * half, 0.5f, 2.0f * half), { x, floor - 0.25f, z });

			for (const float side : { -1.0f, 1.0f })
			{
				AddSolid("Cellar wall", "worldCellar", Box(0.5f, wallHeight, 2.0f * half), { x + side * half, wallY, z });
				AddSolid("Cellar wall", "worldCellar", Box(2.0f * half, wallHeight, 0.5f), { x, wallY, z + side * half });
			}

			// around the hole, over the edge of the ground
			constexpr float rimWidth = 0.6f;
			constexpr float rimPlace = WorldMap::holeHalfSize + 0.5f * rimWidth;
			const float rimY = WorldMap::GetHeight(x, z) + 0.1f;

			for (const float side : { -1.0f, 1.0f })
			{
				AddSolid("Cellar rim", "worldCellar", Box(rimWidth, 0.6f, 2.0f * (WorldMap::holeHalfSize + rimWidth)), { x + side * rimPlace, rimY, z });
				AddSolid("Cellar rim", "worldCellar", Box(2.0f * WorldMap::holeHalfSize, 0.6f, rimWidth), { x, rimY, z + side * rimPlace });
			}

			Add("Treasure", "worldTreasure", { .type = PrimitiveType::Pyramid, .halfExtents = { 1.5f, 1.5f, 1.5f } }, { x, floor + 1.5f, z });

			const Entity light = EntityFactory::CreatePointLight(m_scene, { x + 2.0f, floor + 3.0f, z - 2.0f }, { 5.0f, 3.0f, 1.5f });
			m_scene.GetRegistry().Get<PointLightComponent>(light).range = 14.0f;
		}

		void CreateHouses()
		{
			for (int attempt = 0; attempt < 40 && m_houses.size() < 3; attempt++)
			{
				const Float3 place = GetPlace(16.0f);

				if (IsBlocked(place.x, place.z, 4.0f))
					continue;

				// only where the ground is nearly level
				float lowest = place.y;
				float highest = place.y;

				for (const float x : { -4.0f, 4.0f })
					for (const float z : { -3.0f, 3.0f })
					{
						const float height = WorldMap::GetHeight(place.x + x, place.z + z);
						lowest = (std::min)(lowest, height);
						highest = (std::max)(highest, height);
					}

				if (highest - lowest > 1.6f)
					continue;

				m_houses.push_back(place);

				const float bottom = lowest - 0.3f;
				const float top = bottom + Pick(highest + 3.6f - bottom, 0.5f);

				AddSolid("House", m_houses.size() == 2 ? "worldBrick" : "worldWall", Box(8.0f, top - bottom, 6.0f), { place.x, 0.5f * (top + bottom), place.z });
				Add("Roof", "worldRoof", { .type = PrimitiveType::Pyramid, .halfExtents = { 4.6f, 1.5f, 3.6f } }, { place.x, top + 1.5f, place.z });
				Add("Door", "worldDoor", Box(1.2f, 2.4f, 0.2f), { place.x - 1.5f, highest + 1.0f, place.z - 3.05f });

				CreateCrates(place);

				// one lamp for each region, without a shadow: only the first lights of a scene have one
				if (m_houses.size() == 1)
				{
					const float x = place.x + 1.5f;
					const float z = place.z - 5.0f;
					const float ground = WorldMap::GetHeight(x, z);

					AddSolid("Lamp post", "worldPost", Box(0.16f, 3.2f, 0.16f), { x, ground + 1.5f, z });

					const Entity light = EntityFactory::CreatePointLight(m_scene, { x, ground + 3.4f, z }, { 8.0f, 5.5f, 2.5f });
					PointLightComponent& pointLight = m_scene.GetRegistry().Get<PointLightComponent>(light);
					pointLight.range = 16.0f;
					pointLight.castsShadows = false;
				}
			}
		}

		void CreateCrates(const Float3& house)
		{
			for (int i = 0; i < 3; i++)
			{
				const float x = house.x + 5.4f + 1.1f * static_cast<float>(i % 2);
				const float z = house.z + m_random.Get(-2.5f, -1.5f) + 1.4f * static_cast<float>(i);

				const Entity crate = m_scene.AddModelFromFile(crateModel, 0.9f);

				THROW_INTERNAL_ERROR_IF("The crate of the world can't be loaded", crate.IsNull());

				TransformComponent& transform = m_scene.GetRegistry().Get<TransformComponent>(crate);
				transform.SetPosition({ x, WorldMap::GetHeight(x, z) + 0.55f, z });

				AddBody(crate, ModelShapes::GetShared(m_scene.GetRegistry(), crate, ModelShapeType::Convex), PhysicsMotionType::Dynamic, 10.0f);
			}
		}

		// along the main road, on both sides
		void CreatePosts()
		{
			for (float x = m_cornerX + 8.0f; x < m_cornerX + WorldMap::regionSize; x += 24.0f)
				for (const float side : { -1.0f, 1.0f })
				{
					const float z = WorldMap::GetRoadZ(x) + side * 7.0f;

					if (z >= m_cornerZ && z < m_cornerZ + WorldMap::regionSize && std::abs(x - WorldMap::GetCrossRoadX(z)) > 9.0f)
						AddSolid("Road post", "worldPost", Box(0.25f, 1.3f, 0.25f), { x, WorldMap::GetHeight(x, z) + 0.55f, z });
				}
		}

		void CreateTrees()
		{
			for (int i = 0; i < 70; i++)
			{
				const Float3 place = GetPlace(3.0f);
				const float size = Pick(m_random.Get(0.75f, 1.35f), 0.3f);
				const float turn = m_random.Get(0.0f, DirectX::XM_2PI);

				if (IsBlocked(place.x, place.z, 1.0f))
					continue;

				PrimitiveDescription trunk = { .type = PrimitiveType::Capsule };
				trunk.radius = 0.3f * size;
				trunk.height = 4.0f * size;

				AddSolid("Trunk", "worldBark", trunk, { place.x, place.y + 1.6f * size, place.z });
				Add("Crown", i % 3 == 0 ? "worldLeaves" : "worldNeedles", { .type = PrimitiveType::Pyramid, .halfExtents = { 2.0f * size, 2.8f * size, 2.0f * size } },
					{ place.x, place.y + 5.4f * size, place.z }, Rotation(0.0f, turn));
			}
		}

		void CreateRocks()
		{
			for (int i = 0; i < 30; i++)
			{
				const Float3 place = GetPlace(3.0f);
				const float size = Pick(m_random.Get(0.5f, 1.0f), 0.25f) * (i % 7 == 0 ? 4.0f : 1.6f);
				const DirectX::XMFLOAT4 turn = Rotation(m_random.Get(-0.5f, 0.5f), m_random.Get(0.0f, DirectX::XM_2PI), m_random.Get(-0.5f, 0.5f));

				if (IsBlocked(place.x, place.z, 1.0f))
					continue;

				if (i % 2 == 0)
				{
					PrimitiveDescription ball = { .type = PrimitiveType::Sphere };
					ball.radius = 0.5f * size;

					AddSolid("Rock", "worldRock", ball, { place.x, place.y + 0.15f * size, place.z });
				}
				else
					AddSolid("Rock", "worldRock", Box(size, 0.7f * size, 1.3f * size), { place.x, place.y + 0.1f * size, place.z }, turn);
			}
		}

		void AddDecal(const char* name, int kind, float x, float z, float yaw, Float3 size)
		{
			const Entity entity = m_scene.CreateEntity(name);

			TransformComponent& transform = m_scene.GetRegistry().Get<TransformComponent>(entity);
			transform.SetPosition({ x, WorldMap::GetHeight(x, z), z });
			transform.SetEulerRotation({ DirectX::XM_PIDIV2, yaw, 0.0f });
			transform.SetScale(size);

			m_scene.GetRegistry().Add<DecalComponent>(entity).material = m_decals[static_cast<size_t>(kind)];
		}

		void CreateDecals()
		{
			// marks on the road, which run across the borders of the regions
			for (float x = m_cornerX; x < m_cornerX + WorldMap::regionSize; x += 32.0f)
				if (IsInside(x, WorldMap::GetRoadZ(x)))
				{
					const float slope = WorldMap::GetRoadZ(x + 1.0f) - WorldMap::GetRoadZ(x - 1.0f);

					AddDecal("Road mark", 1, x, WorldMap::GetRoadZ(x), std::atan2(2.0f, slope), { 1.5f, 6.0f, 3.0f });
				}

			// where four regions meet
			AddDecal("Corner ring", 0, m_cornerX + 0.5f, m_cornerZ + 0.5f, 0.0f, { 6.0f, 6.0f, 6.0f });

			for (const Float3& house : m_houses)
				AddDecal("Stain", 2, house.x + 2.0f, house.z - 5.0f, m_random.Get(0.0f, 6.0f), { 5.0f, 5.0f, 3.0f });
		}

	private:
		PhysicsWorld& m_physics;
		const std::array<std::shared_ptr<const DecalMaterial>, 3>& m_decals;
		Scene m_scene;
		Random m_random;
		float m_cornerX;
		float m_cornerZ;
		std::vector<Float3> m_houses;
	};

	AssetInfo CreateInfo(const std::string& path, AssetType type)
	{
		// the same for the same path, so that the files of two builds are the same
		const AssetId id(AssetFile::Hash(std::as_bytes(std::span(path))));

		AssetInfo info;
		info.id = id;
		info.type = type;
		info.path = path;
		info.fileName = id.ToString() + ".asset";

		return info;
	}
}

void WorldFiles::Ensure()
{
	const std::optional<std::string> stamp = AssetFile::ReadText(GetStampPath());

	if (!stamp || *stamp != GetStamp())
		Build();
}

const AssetLibrary& WorldFiles::GetLibrary()
{
	static const AssetLibrary library(folder);

	return library;
}

std::uint64_t WorldFiles::Build()
{
	const auto start = std::chrono::steady_clock::now();
	const std::filesystem::path root = folder;

	std::printf("building the world into %s\n", std::filesystem::absolute(root).string().c_str());
	std::fflush(stdout);

	std::filesystem::create_directories(root);
	std::filesystem::remove(GetStampPath());

	constexpr int side = WorldMap::regionsPerSide;
	constexpr size_t count = static_cast<size_t>(side) * side;

	std::vector<AssetInfo> tiles(count);
	std::vector<AssetInfo> scenes(count);

	// one tile for each region, side by side
	{
		JobSystem jobs;

		jobs.ParallelFor(count, 1, [&](size_t begin, size_t end)
			{
				for (size_t i = begin; i < end; i++)
				{
					const int x = static_cast<int>(i) % side;
					const int z = static_cast<int>(i) / side;

					tiles[i] = CreateInfo(std::format("World/Tile_{}_{}.terrain", x, z), AssetType::Terrain);

					const std::vector<std::byte> content = TerrainFile::Write(WorldMap::CreateTile(x, z));
					AssetFile::Write(root / tiles[i].fileName, AssetType::Terrain, TerrainFile::version, content);
					tiles[i].size = std::filesystem::file_size(root / tiles[i].fileName);
				}
			});
	}

	AssetIndex::Save(root, tiles);

	WorldDescription world;
	world.regionSize = WorldMap::regionSize;
	world.origin = { WorldMap::origin, WorldMap::origin };

	{
		const AssetLibrary library(root);
		const std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		const std::array<std::shared_ptr<const DecalMaterial>, 3> decals = { CreateDecalMaterial(0), CreateDecalMaterial(1), CreateDecalMaterial(2) };

		for (size_t i = 0; i < count; i++)
		{
			const int x = static_cast<int>(i) % side;
			const int z = static_cast<int>(i) / side;

			scenes[i] = CreateInfo(std::format("World/Region_{}_{}.scene", x, z), AssetType::Scene);

			RegionBuilder builder(*physics, x, z, decals);
			const Scene& scene = builder.Create(library, tiles[i].id, std::format("Terrain {} {}", x, z));
			const SceneSaveResult saved = SceneFile::SaveToFile(scene, root / scenes[i].fileName, &library);

			for (const std::string& issue : saved.issues)
				std::printf("region %d %d, not saved: %s\n", x, z, issue.c_str());

			THROW_INTERNAL_ERROR_IF("A region of the world was not saved completely", !saved.issues.empty());

			scenes[i].size = std::filesystem::file_size(root / scenes[i].fileName);
			world.regions.push_back({ x, z, { scenes[i].id.GetValue() } });
		}
	}

	AssetInfo definition = CreateInfo(definitionPath, AssetType::Data);
	DataFile::Save(root / definition.fileName, world);
	definition.size = std::filesystem::file_size(root / definition.fileName);

	std::vector<AssetInfo> infos = tiles;
	infos.insert(infos.end(), scenes.begin(), scenes.end());
	infos.push_back(definition);
	AssetIndex::Save(root, infos);

	std::uint64_t hash = 0;
	std::uint64_t bytes = 0;

	for (const AssetInfo& info : infos)
	{
		const std::optional<std::string> content = AssetFile::ReadText(root / info.fileName);

		THROW_INTERNAL_ERROR_IF("A file of the world can't be read", !content);

		hash = hash * 1099511628211ull ^ AssetFile::Hash(std::as_bytes(std::span(*content)));
		bytes += info.size;
	}

	const std::string stamp = GetStamp();
	AssetFile::WriteAtomically(GetStampPath(), std::as_bytes(std::span(stamp)));

	std::printf("world: %zu regions, %.1f MB in %.1f s, hash %016llx\n", count, static_cast<double>(bytes) / (1024.0 * 1024.0),
		std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), static_cast<unsigned long long>(hash));
	std::fflush(stdout);

	return hash;
}
