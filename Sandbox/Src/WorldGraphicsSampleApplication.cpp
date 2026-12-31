#include "WorldGraphicsSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Foliage.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/FoliageComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/WaterComponent.h"
#include "Macros/ErrorMacros.h"

#include <imgui.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace
{
	// of the ground, made of square columns
	constexpr float cellSize = 2.0f;
	constexpr float groundMinX = -40.0f;
	constexpr float groundMaxX = 44.0f;
	constexpr float groundMinZ = -24.0f;
	constexpr float groundMaxZ = 64.0f;
	constexpr float groundBottom = -4.0f;

	constexpr float lakeX = 16.0f;
	constexpr float lakeZ = 24.0f;
	constexpr float lakeRadius = 15.0f;

	// paved and flat, in front of the walls
	constexpr float plazaMinX = -14.0f;
	constexpr float plazaMaxX = 0.0f;
	constexpr float plazaMinZ = -4.0f;
	constexpr float plazaMaxZ = 16.0f;

	constexpr float waterHeight = -0.3f;
	constexpr unsigned int grassCount = 200000;

	float Saturate(float value)
	{
		return std::clamp(value, 0.0f, 1.0f);
	}

	float GetLakeDistance(float x, float z)
	{
		return std::sqrt((x - lakeX) * (x - lakeX) + (z - lakeZ) * (z - lakeZ));
	}

	bool IsOnPlaza(float x, float z)
	{
		return x >= plazaMinX && x < plazaMaxX && z >= plazaMinZ && z < plazaMaxZ;
	}

	// top of the column which holds the point
	float GetGroundHeight(float x, float z)
	{
		const float centerX = groundMinX + (std::floor((x - groundMinX) / cellSize) + 0.5f) * cellSize;
		const float centerZ = groundMinZ + (std::floor((z - groundMinZ) / cellSize) + 0.5f) * cellSize;

		if (IsOnPlaza(centerX, centerZ))
			return 0.0f;

		const float lakeDistance = GetLakeDistance(centerX, centerZ);

		float height = 0.0f;

		if (lakeDistance < lakeRadius)
			height = -(std::min)(2.75f, (lakeRadius - lakeDistance) * 0.3f);
		else
		{
			// hills, which flatten towards the shore
			const float hills = 0.9f + 1.1f * std::sin(centerX * 0.13f) * std::cos(centerZ * 0.11f) + 0.5f * std::sin(centerX * 0.29f + centerZ * 0.21f);

			height = (std::max)(hills, 0.0f) * Saturate((lakeDistance - lakeRadius) / 10.0f);
		}

		return std::round(height * 4.0f) * 0.25f;
	}

	// value noise of the generated images, 0..1
	float Noise(float x, float y, std::uint32_t seed)
	{
		const auto hash = [seed](int column, int row)
			{
				std::uint32_t h = static_cast<std::uint32_t>(column) * 374761393u + static_cast<std::uint32_t>(row) * 668265263u + seed * 2246822519u;
				h = (h ^ (h >> 13)) * 1274126177u;

				return float((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
			};

		const int column = static_cast<int>(std::floor(x));
		const int row = static_cast<int>(std::floor(y));
		const float u = x - float(column);
		const float v = y - float(row);
		const float smoothU = u * u * (3.0f - 2.0f * u);
		const float smoothV = v * v * (3.0f - 2.0f * v);

		return std::lerp(std::lerp(hash(column, row), hash(column + 1, row), smoothU), std::lerp(hash(column, row + 1), hash(column + 1, row + 1), smoothU), smoothV);
	}

	std::uint32_t Pack(float red, float green, float blue, float alpha)
	{
		const auto byte = [](float value) { return static_cast<std::uint32_t>(Saturate(value) * 255.0f + 0.5f); };

		return byte(red) | byte(green) << 8 | byte(blue) << 16 | byte(alpha) << 24;
	}

	// 'pixel' gets coordinates from -1 to 1, y down
	template<class Function>
	std::shared_ptr<const DecalImage> CreateImage(unsigned int size, Function&& pixel)
	{
		std::shared_ptr<DecalImage> image = std::make_shared<DecalImage>();
		image->width = size;
		image->height = size;
		image->pixels.resize(static_cast<size_t>(size) * size);

		for (unsigned int y = 0; y < size; y++)
			for (unsigned int x = 0; x < size; x++)
				image->pixels[static_cast<size_t>(y) * size + x] = pixel((float(x) + 0.5f) / float(size) * 2.0f - 1.0f, (float(y) + 0.5f) / float(size) * 2.0f - 1.0f);

		return image;
	}

	// normal map of a height over the image
	template<class Function>
	std::shared_ptr<const DecalImage> CreateNormalImage(unsigned int size, float steepness, Function&& height)
	{
		const float step = 2.0f / float(size);

		return CreateImage(size, [&](float x, float y)
			{
				const float slopeX = (height(x + step, y) - height(x - step, y)) / (2.0f * step) * steepness;
				const float slopeY = (height(x, y + step) - height(x, y - step)) / (2.0f * step) * steepness;
				const float length = std::sqrt(slopeX * slopeX + slopeY * slopeY + 1.0f);

				return Pack(0.5f - 0.5f * slopeX / length, 0.5f - 0.5f * slopeY / length, 0.5f + 0.5f / length, 1.0f);
			});
	}

	// value after an argument, empty without it
	std::string_view GetArgument(std::string_view commandLine, std::string_view argument)
	{
		const size_t found = commandLine.find(argument);

		if (found == std::string_view::npos)
			return {};

		const size_t begin = (std::min)(commandLine.find_first_not_of(' ', found + argument.size()), commandLine.size());
		const size_t end = (std::min)(commandLine.find(' ', begin), commandLine.size());

		return commandLine.substr(begin, end - begin);
	}
}

WorldGraphicsSampleApplication::WorldGraphicsSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine)
	:
	Application(width, height, name),
	m_view(GetArgument(commandLine, "-view ")),
	m_isMoving(std::string_view(commandLine).find("-move") != std::string_view::npos)
{
	// the sun is behind the default camera
	m_cycle.GetSettings().sunTilt = -DirectX::XM_PI / 5.0f;
	m_cycle.GetSettings().hour = 10.0f;
	m_cycle.GetSettings().paused = true;

	const std::string_view hourText = GetArgument(commandLine, "-hour ");

	if (!hourText.empty())
	{
		float hour = 0.0f;
		const std::from_chars_result result = std::from_chars(hourText.data(), hourText.data() + hourText.size(), hour);

		THROW_INTERNAL_ERROR_IF("\"-hour\" needs a number from 0 to 24", result.ec != std::errc{} || !(hour >= 0.0f && hour <= 24.0f));

		m_cycle.GetSettings().hour = hour;
	}
}

std::string WorldGraphicsSampleApplication::GetReportDetails()
{
	const FoliageComponent& foliage = scene.GetRegistry().Get<FoliageComponent>(m_grass);

	std::vector<unsigned int> levels(4, 0);

	for (const Entity entity : m_leveled)
		if (const std::optional<unsigned int> level = scene.GetLevelOfDetail(entity))
			levels[(std::min)(*level, 3u)]++;

	char text[160];
	std::snprintf(text, sizeof(text), "grass %zu, decals %zu, objects per level of detail %u/%u/%u, culled %u",
		foliage.field ? foliage.field->instances.size() : size_t(0), m_decals.size(), levels[0], levels[1], levels[2], levels[3]);

	return text;
}

void WorldGraphicsSampleApplication::InitializeScene()
{
	m_cameraPosition = { -18.0f, 9.0f, -18.0f };
	m_cameraRotation = { 0.33f, 0.62f, 0.0f };

	if (m_view == "grass")
	{
		m_cameraPosition = { -30.0f, 4.0f, -18.0f };
		m_cameraRotation = { 0.2f, 0.35f, 0.0f };
	}
	else if (m_view == "lod")
	{
		m_cameraPosition = { -36.0f, 8.0f, -22.0f };
		m_cameraRotation = { 0.2f, 0.6f, 0.0f };
	}
	else if (m_view == "decals")
	{
		m_cameraPosition = { -7.0f, 5.5f, -5.0f };
		m_cameraRotation = { 0.42f, 0.0f, 0.0f };
	}
	else if (m_view == "water")
	{
		m_cameraPosition = { 0.0f, 5.0f, 4.0f };
		m_cameraRotation = { 0.27f, 0.68f, 0.0f };
	}



	m_camera = EntityFactory::CreateCamera(graphics, scene, m_cameraPosition, m_cameraRotation);

	// the sun has to be created before the moon
	m_sun = EntityFactory::CreateDirectionalLight(scene, { 1.0f, 0.0f, 0.0f });
	m_moon = EntityFactory::CreateDirectionalLight(scene, { -1.0f, 0.0f, 0.0f });

	{
		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.toneMapping = ToneMapping::Neutral;
		postProcess.bloom.enabled = true;
		postProcess.bloom.threshold = 1.0f;
		postProcess.bloom.knee = 0.2f;
		postProcess.bloom.intensity = 0.5f;
		postProcess.bloom.scatter = 0.85f;
		postProcess.ambientOcclusion.enabled = true;
		postProcess.ambientOcclusion.radius = 1.0f;
	}

	SceneEnvironment& environment = scene.GetEnvironment();
	environment.sky.mode = SkyMode::Gradient;
	environment.fog.enabled = true;
	environment.fog.density = 0.006f;
	environment.fog.startDistance = 30.0f;
	environment.fog.heightFalloff = 0.07f;

	CreateMaterials();
	CreateGround();
	CreateWalls();
	CreateTrees();
	CreateGrass();
	CreateDecals();
	CreateLake();

	m_cycle.Update(scene, m_sun, m_moon, 0.0f);
}

void WorldGraphicsSampleApplication::CreateMaterials()
{
	const auto add = [this](const char* name, DirectX::XMFLOAT3 color, float roughness, float metalness = 0.0f)
		{
			scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness));
		};

	add("worldSoil", { 0.16f, 0.2f, 0.08f }, 0.95f);
	add("worldSand", { 0.55f, 0.45f, 0.28f }, 0.9f);
	add("worldBed", { 0.22f, 0.19f, 0.13f }, 0.9f);
	add("worldPaving", { 0.38f, 0.37f, 0.35f }, 0.8f);
	add("worldWall", { 0.62f, 0.58f, 0.5f }, 0.85f);
	add("worldWood", { 0.2f, 0.11f, 0.05f }, 0.85f);
	add("worldPost", { 0.8f, 0.78f, 0.72f }, 0.6f);

	// the levels of the view of them have colors of their own, so that it shows which one is drawn
	const bool showsLevels = m_view == "lod";

	add("worldLeaves0", { 0.06f, 0.2f, 0.04f }, 0.8f);
	add("worldLeaves1", showsLevels ? DirectX::XMFLOAT3(0.5f, 0.35f, 0.02f) : DirectX::XMFLOAT3(0.06f, 0.2f, 0.04f), 0.8f);
	add("worldLeaves2", showsLevels ? DirectX::XMFLOAT3(0.45f, 0.04f, 0.02f) : DirectX::XMFLOAT3(0.06f, 0.2f, 0.04f), 0.8f);
}

void WorldGraphicsSampleApplication::CreateGround()
{
	for (float z = groundMinZ + 0.5f * cellSize; z < groundMaxZ; z += cellSize)
		for (float x = groundMinX + 0.5f * cellSize; x < groundMaxX; x += cellSize)
		{
			const float top = GetGroundHeight(x, z);
			const float height = top - groundBottom;

			const char* material = "worldSoil";

			if (IsOnPlaza(x, z))
				material = "worldPaving";
			else if (top < -1.0f)
				material = "worldBed";
			else if (GetLakeDistance(x, z) < lakeRadius + 2.0f)
				material = "worldSand";

			EntityFactory::CreateCube(graphics, scene, material, { cellSize, height, cellSize }, { x, groundBottom + 0.5f * height, z });
		}
}

void WorldGraphicsSampleApplication::CreateWalls()
{
	// behind the plaza, with a side wall
	EntityFactory::CreateCube(graphics, scene, "worldWall", { 12.0f, 4.0f, 0.6f }, { -7.0f, 2.0f, 13.0f });
	EntityFactory::CreateCube(graphics, scene, "worldWall", { 0.6f, 3.0f, 6.0f }, { -13.4f, 1.5f, 9.6f });

	// a ball and a block on the plaza, which decals wrap around
	EntityFactory::CreateSphere(graphics, scene, "worldPost", 1.6f, { -3.4f, 0.55f, 7.0f });
	EntityFactory::CreateCube(graphics, scene, "worldPost", { 1.4f, 0.8f, 1.4f }, { -11.0f, 0.4f, 6.5f });

	// posts in the lake, which show the depth of the water
	for (unsigned int i = 0; i < 6; i++)
		EntityFactory::CreateCube(graphics, scene, "worldPost", { 0.35f, 4.0f, 0.35f }, { 6.0f + 2.6f * float(i), -1.0f, 20.0f + 1.4f * float(i) });
}

void WorldGraphicsSampleApplication::CreateTrees()
{
	for (unsigned int i = 0; i < 260; i++)
	{
		// spread by two irrational steps, the same in every run
		const float x = groundMinX + std::fmod(float(i) * 0.6180339f, 1.0f) * (groundMaxX - groundMinX);
		const float z = groundMinZ + std::fmod(float(i) * 0.7548776f, 1.0f) * (groundMaxZ - groundMinZ);

		// not in the lake, on the plaza or right before the cameras
		if (GetLakeDistance(x, z) < lakeRadius + 2.0f || (x > plazaMinX - 2.0f && x < plazaMaxX + 2.0f && z > plazaMinZ - 8.0f && z < plazaMaxZ + 2.0f) || (x < -14.0f && z < -6.0f))
			continue;

		const float ground = GetGroundHeight(x, z);
		const float size = 0.8f + 0.5f * std::fmod(float(i) * 0.37f, 1.0f);

		PrimitiveLevel trunk[3];
		trunk[0] = { { PrimitiveType::Capsule, {}, 0.18f * size, 2.4f * size }, "worldWood", 0.1f };
		trunk[1] = { { PrimitiveType::Box, { 0.16f * size, 1.2f * size, 0.16f * size } }, "worldWood", 0.04f };
		trunk[2] = { { PrimitiveType::Box, { 0.13f * size, 1.2f * size, 0.13f * size } }, "worldWood", 0.02f };

		m_leveled.push_back(EntityFactory::CreatePrimitiveWithLevels(graphics, scene, trunk, { x, ground + 1.2f * size, z }, EntityFactory::noRotation, "Trunk"));

		PrimitiveLevel crown[3];
		crown[0] = { { PrimitiveType::Sphere, {}, 1.1f * size }, "worldLeaves0", 0.16f };
		crown[1] = { { PrimitiveType::Pyramid, { 1.05f * size, 1.2f * size, 1.05f * size } }, "worldLeaves1", 0.07f };
		crown[2] = { { PrimitiveType::Box, { 0.8f * size, 0.9f * size, 0.8f * size } }, "worldLeaves2", 0.02f };

		m_leveled.push_back(EntityFactory::CreatePrimitiveWithLevels(graphics, scene, crown, { x, ground + 2.9f * size, z }, EntityFactory::noRotation, "Crown"));
	}
}

void WorldGraphicsSampleApplication::CreateGrass()
{
	// the sand and the plaza stay bare
	const auto surface = [](float x, float z)
		{
			FoliageSurface result;
			result.height = GetGroundHeight(x, z);
			result.allowed = !IsOnPlaza(x, z) && GetLakeDistance(x, z) >= lakeRadius + 2.0f;

			return result;
		};

	// the density which gives the wanted count on the allowed part of the area
	unsigned int allowed = 0;
	unsigned int samples = 0;

	for (float z = groundMinZ + 0.25f; z < groundMaxZ; z += 0.5f)
		for (float x = groundMinX + 0.25f; x < groundMaxX; x += 0.5f, samples++)
			allowed += surface(x, z).allowed;

	FoliageScatterSettings settings;
	settings.areaMin = { groundMinX, groundMinZ };
	settings.areaMax = { groundMaxX, groundMaxZ };
	settings.density = float(grassCount) / ((groundMaxX - groundMinX) * (groundMaxZ - groundMinZ) * float(allowed) / float(samples));

	FoliageKind grass;
	grass.vertices = Foliage::CreateGrassTuft(4, 0.34f, 0.035f, 0.09f);

	FoliageKind dry = grass;
	dry.vertices = Foliage::CreateGrassTuft(3, 0.45f, 0.025f, 0.07f, 7);
	dry.weight = 0.15f;
	dry.baseColor = { 0.12f, 0.12f, 0.03f };
	dry.tipColor = { 0.5f, 0.42f, 0.12f };

	m_grass = scene.CreateEntity("Grass");

	FoliageComponent& foliage = scene.GetRegistry().Add<FoliageComponent>(m_grass);
	foliage.field = std::make_shared<const FoliageField>(Foliage::Scatter(settings, { grass, dry }, surface));
	foliage.settings.fullDensityDistance = 18.0f;
	foliage.settings.endDistance = 75.0f;
}

void WorldGraphicsSampleApplication::AddDecal(const char* name, std::shared_ptr<const DecalMaterial> material, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 rotation, DirectX::XMFLOAT3 size, int sortOrder)
{
	const Entity entity = scene.CreateEntity(name);

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);
	transform.SetPosition(position);
	transform.SetEulerRotation(rotation);
	transform.SetScale(size);

	DecalComponent& decal = scene.GetRegistry().Add<DecalComponent>(entity);
	decal.material = std::move(material);
	decal.sortOrder = sortOrder;

	m_decals.push_back(entity);
}

void WorldGraphicsSampleApplication::CreateDecals()
{
	// pitched by a right angle, decals project downwards
	constexpr float down = DirectX::XM_PIDIV2;

	const auto blob = [](float x, float y)
		{
			const float noise = Noise(x * 4.0f + 7.0f, y * 4.0f, 1) * 0.65f + Noise(x * 11.0f, y * 11.0f, 2) * 0.35f;

			return Saturate((0.95f - std::sqrt(x * x + y * y) - (noise - 0.5f) * 0.9f) * 4.0f);
		};

	std::shared_ptr<DecalMaterial> dirt = std::make_shared<DecalMaterial>();
	dirt->albedo = CreateImage(256, [&](float x, float y)
		{
			const float shade = 0.6f + 0.4f * Noise(x * 14.0f, y * 14.0f, 3);

			return Pack(0.62f * shade, 0.48f * shade, 0.32f * shade, blob(x, y));
		});
	dirt->roughness = 0.97f;

	// ripples on a dark and smooth surface
	std::shared_ptr<DecalMaterial> puddle = std::make_shared<DecalMaterial>();
	puddle->albedo = CreateImage(256, [&](float x, float y) { return Pack(0.36f, 0.38f, 0.4f, blob(x, y) * 0.85f); });
	puddle->normal = CreateNormalImage(256, 0.05f, [](float x, float y) { return std::sin(std::sqrt(x * x + y * y) * 28.0f); });
	puddle->roughness = 0.08f;

	// a ring with a cross, keeps the roughness of the ground
	std::shared_ptr<DecalMaterial> mark = std::make_shared<DecalMaterial>();
	mark->albedo = CreateImage(256, [](float x, float y)
		{
			const float radius = std::sqrt(x * x + y * y);
			const bool painted = (radius > 0.72f && radius < 0.92f) || (radius < 0.55f && (std::abs(x - y) < 0.12f || std::abs(x + y) < 0.12f));

			return Pack(0.95f, 0.72f, 0.05f, painted ? 1.0f : 0.0f);
		});

	// a colored poster with letters of blocks
	std::shared_ptr<DecalMaterial> poster = std::make_shared<DecalMaterial>();
	poster->albedo = CreateImage(256, [](float x, float y)
		{
			const bool frame = std::abs(x) > 0.9f || std::abs(y) > 0.9f;
			const bool sun = (x + 0.35f) * (x + 0.35f) + (y + 0.35f) * (y + 0.35f) < 0.09f;
			const bool hill = y > 0.15f + 0.3f * std::sin(x * 3.0f);

			if (frame)
				return Pack(0.1f, 0.08f, 0.06f, 1.0f);

			if (sun)
				return Pack(1.0f, 0.8f, 0.1f, 1.0f);

			return hill ? Pack(0.15f, 0.55f, 0.2f, 1.0f) : Pack(0.45f, 0.7f, 0.95f, 1.0f);
		});

	// bumps and dents, only a normal map which leaves the color almost as it is
	std::shared_ptr<DecalMaterial> dents = std::make_shared<DecalMaterial>();
	dents->albedo = CreateImage(256, [](float x, float y) { return Pack(0.8f, 0.78f, 0.73f, Saturate((1.0f - (std::max)(std::abs(x), std::abs(y))) * 8.0f)); });
	dents->normal = CreateNormalImage(256, 0.09f, [](float x, float y) { return Noise(x * 5.0f, y * 5.0f, 9) + 0.4f * Noise(x * 13.0f, y * 13.0f, 10); });

	std::shared_ptr<DecalMaterial> bricks = std::make_shared<DecalMaterial>();
	bricks->albedoPath = "Assets/Images/brickwall.jpg";

	AddDecal("Dirt", dirt, { -9.0f, 0.0f, 3.0f }, { down, 0.3f, 0.0f }, { 3.6f, 3.6f, 1.0f });
	AddDecal("Mark", mark, { -5.0f, 0.0f, 2.5f }, { down, 0.0f, 0.0f }, { 2.4f, 2.4f, 1.0f }, 1);
	AddDecal("Puddle", puddle, { -7.0f, 0.0f, 7.0f }, { down, 1.1f, 0.0f }, { 3.4f, 2.6f, 1.0f });
	AddDecal("Dirt on the ball", dirt, { -3.4f, 1.0f, 7.0f }, { down, 0.0f, 0.0f }, { 1.6f, 1.6f, 1.6f }, 2);
	AddDecal("Mark on the block", mark, { -11.0f, 0.8f, 6.5f }, { down, 0.0f, 0.0f }, { 1.3f, 1.3f, 0.6f }, 1);
	AddDecal("Poster", poster, { -9.5f, 2.2f, 12.7f }, { 0.0f, 0.0f, 0.0f }, { 2.6f, 2.6f, 0.4f }, 1);
	AddDecal("Bricks", bricks, { -5.9f, 1.5f, 12.7f }, { 0.0f, 0.0f, 0.0f }, { 2.6f, 2.6f, 0.4f });
	AddDecal("Dents", dents, { -2.9f, 2.0f, 12.7f }, { 0.0f, 0.0f, 0.0f }, { 2.6f, 2.6f, 0.4f });
	AddDecal("Mark on the side wall", mark, { -13.1f, 1.6f, 9.0f }, { 0.0f, -DirectX::XM_PIDIV2, 0.0f }, { 1.8f, 1.8f, 0.4f }, 1);

	// down the hills behind the walls, over several columns
	for (unsigned int i = 0; i < 8; i++)
	{
		const float x = -26.0f + 3.0f * float(i % 4);
		const float z = 20.0f + 4.0f * float(i / 4);

		AddDecal("Dirt on the hills", dirt, { x, GetGroundHeight(x, z), z }, { down, float(i), 0.0f }, { 3.0f, 3.0f, 2.0f });
	}
}

void WorldGraphicsSampleApplication::CreateLake()
{
	// larger than the lake, the ground hides the rest
	m_water = scene.CreateEntity("Lake");

	scene.GetRegistry().Get<TransformComponent>(m_water).SetPosition({ lakeX, waterHeight, lakeZ });

	WaterComponent& water = scene.GetRegistry().Add<WaterComponent>(m_water);
	water.size = { 2.0f * lakeRadius + 2.0f, 2.0f * lakeRadius + 2.0f };

	// half under water: the part above is blended over the water, the part below is hidden by its depth
	scene.AddMaterial("worldGlass", Material::CreateColored(graphics, { 0.9f, 0.1f, 0.05f }, 0.08f, 0.0f, 0.4f));
	EntityFactory::CreateCube(graphics, scene, "worldGlass", { 3.0f, 2.0f, 0.08f }, { 9.0f, waterHeight + 0.6f, 19.0f }, EntityFactory::noRotation, "Glass");
}

void WorldGraphicsSampleApplication::OnUpdate(float deltaTime)
{
	m_time += deltaTime;

	DrawPanel();

	m_cycle.Update(scene, m_sun, m_moon, deltaTime);

	if (m_isMoving)
		MoveCamera();
}

// forwards and back along the view, over half a minute
void WorldGraphicsSampleApplication::MoveCamera()
{
	const float distance = 10.0f * (1.0f - std::cos(m_time * DirectX::XM_2PI / 30.0f));
	const float yaw = m_cameraRotation.y;

	scene.GetRegistry().Get<TransformComponent>(m_camera).SetPosition({ m_cameraPosition.x + std::sin(yaw) * distance, m_cameraPosition.y, m_cameraPosition.z + std::cos(yaw) * distance });
}

void WorldGraphicsSampleApplication::ApplyDecalSettings()
{
	for (const Entity entity : m_decals)
		if (scene.IsAlive(entity))
			scene.GetRegistry().Get<DecalComponent>(entity).opacity = m_showDecals ? m_decalOpacity : 0.0f;
}

void WorldGraphicsSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 370.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(360.0f, 520.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("World graphics sample"))
	{
		DayNightSettings& settings = m_cycle.GetSettings();

		ImGui::SliderFloat("hour", &settings.hour, 0.0f, 24.0f, "%.2f");
		ImGui::Checkbox("pause", &settings.paused);
		ImGui::Checkbox("move camera", &m_isMoving);

		if (ImGui::CollapsingHeader("Grass", ImGuiTreeNodeFlags_DefaultOpen))
		{
			FoliageComponent& foliage = scene.GetRegistry().Get<FoliageComponent>(m_grass);

			ImGui::Text("Copies: %zu", foliage.field ? foliage.field->instances.size() : size_t(0));
			ImGui::SliderFloat("full density to", &foliage.settings.fullDensityDistance, 0.0f, 60.0f, "%.0f m");
			ImGui::SliderFloat("end", &foliage.settings.endDistance, 10.0f, 150.0f, "%.0f m");
			ImGui::SliderFloat("density at the end", &foliage.settings.endDensity, 0.0f, 1.0f);
			ImGui::SliderFloat("wind", &foliage.settings.windStrength, 0.0f, 0.3f, "%.2f m");
		}

		if (ImGui::CollapsingHeader("Levels of detail", ImGuiTreeNodeFlags_DefaultOpen))
		{
			unsigned int levels[4] = {};

			for (const Entity entity : m_leveled)
				if (const std::optional<unsigned int> level = scene.GetLevelOfDetail(entity))
					levels[(std::min)(*level, 3u)]++;

			ImGui::Text("Objects per level: %u, %u, %u", levels[0], levels[1], levels[2]);
			ImGui::Text("Too small to be drawn: %u", levels[3]);
		}

		if (ImGui::CollapsingHeader("Decals", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Text("Decals: %zu", m_decals.size());

			bool changed = ImGui::Checkbox("show decals", &m_showDecals);
			changed |= ImGui::SliderFloat("opacity", &m_decalOpacity, 0.0f, 1.0f);

			if (changed)
				ApplyDecalSettings();
		}

		if (ImGui::CollapsingHeader("Water", ImGuiTreeNodeFlags_DefaultOpen))
		{
			WaterComponent& water = scene.GetRegistry().Get<WaterComponent>(m_water);

			ImGui::ColorEdit3("color", &water.color.x, ImGuiColorEditFlags_Float);
			ImGui::SliderFloat("clarity", &water.clarity, 0.1f, 15.0f, "%.1f m", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("wave size", &water.waveSize, 0.3f, 10.0f, "%.1f m", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("wave strength", &water.waveStrength, 0.0f, 0.5f);
			ImGui::SliderFloat("wave speed", &water.waveSpeed, 0.0f, 3.0f, "%.1f m/s");
			ImGui::SliderFloat("roughness", &water.roughness, 0.045f, 0.6f);
		}
	}

	ImGui::End();
}
