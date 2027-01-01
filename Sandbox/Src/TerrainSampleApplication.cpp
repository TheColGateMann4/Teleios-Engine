#include "TerrainSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Foliage.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/FoliageComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainQueries.h"
#include "Scene/Components/TerrainComponent.h"
#include "Macros/ErrorMacros.h"

#include <imgui.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace
{
	constexpr float tileSize = 128.0f;
	constexpr std::uint32_t tileSamples = 257;
	constexpr float lowestHeight = -20.0f;
	constexpr float heightRange = 80.0f;

	// the ground is flat around it, so that the room below fits
	constexpr float holeX = 18.0f;
	constexpr float holeZ = -14.0f;
	constexpr float holeRadius = 3.5f;
	constexpr float holeGround = 2.0f;
	constexpr float roomDepth = 6.0f;

	constexpr float ballRadius = 0.6f;
	constexpr size_t maxBalls = 60;

	constexpr float grassSquare = 16.0f;
	constexpr float grassReach = 48.0f; // from the origin along X and Z

	enum Layer : std::uint32_t
	{
		grassLayer,
		rockLayer,
		pathLayer,
		dirtLayer,
		layerCount
	};

	float Saturate(float value)
	{
		return std::clamp(value, 0.0f, 1.0f);
	}

	float Smooth(float low, float high, float value)
	{
		const float t = Saturate((value - low) / (high - low));

		return t * t * (3.0f - 2.0f * t);
	}

	float GetDistance(float x, float z, float otherX, float otherZ)
	{
		return std::hypot(x - otherX, z - otherZ);
	}

	// value noise, 0..1
	float Noise(float x, float y)
	{
		const auto hash = [](int column, int row)
			{
				std::uint32_t h = static_cast<std::uint32_t>(column) * 374761393u + static_cast<std::uint32_t>(row) * 668265263u;
				h = (h ^ (h >> 13)) * 1274126177u;

				return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
			};

		const int column = static_cast<int>(std::floor(x));
		const int row = static_cast<int>(std::floor(y));
		const float u = Smooth(0.0f, 1.0f, x - static_cast<float>(column));
		const float v = Smooth(0.0f, 1.0f, y - static_cast<float>(row));

		return std::lerp(std::lerp(hash(column, row), hash(column + 1, row), u), std::lerp(hash(column, row + 1), hash(column + 1, row + 1), u), v);
	}

	// distance from the middle of the path, which winds along Z
	float GetPathDistance(float x, float z)
	{
		return std::abs(x - (7.0f * std::sin(z * 0.05f) - 3.0f));
	}

	// the height of the ground at a place of the world. One function for all tiles, so that their edges agree
	float GetGroundHeight(float x, float z)
	{
		float height = 7.0f * (Noise(x / 48.0f + 3.0f, z / 48.0f) - 0.4f) + 1.6f * (Noise(x / 14.0f, z / 14.0f + 9.0f) - 0.5f) + 0.25f * Noise(x / 3.0f, z / 3.0f);

		// a round hill and a rock with steep sides
		const float hill = GetDistance(x, z, 40.0f, 48.0f) / 24.0f;
		height += 15.0f * std::exp(-hill * hill);

		const float rock = GetDistance(x, z, -38.0f, 30.0f) + 6.0f * Noise(x / 7.0f, z / 7.0f);
		height += 13.0f * (1.0f - Smooth(14.0f, 21.0f, rock));

		// the path is pressed into the ground
		height -= 0.25f * (1.0f - Smooth(1.5f, 3.5f, GetPathDistance(x, z)));

		return std::lerp(holeGround, height, Smooth(11.0f, 20.0f, GetDistance(x, z, holeX, holeZ)));
	}

	// how much the ground rises on one metre
	float GetGroundSteepness(float x, float z)
	{
		return std::hypot(GetGroundHeight(x + 0.5f, z) - GetGroundHeight(x - 0.5f, z), GetGroundHeight(x, z + 0.5f) - GetGroundHeight(x, z - 0.5f));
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

	bool HasArgument(std::string_view commandLine, std::string_view argument)
	{
		return (" " + std::string(commandLine) + " ").find(" " + std::string(argument) + " ") != std::string::npos;
	}
}

TerrainSampleApplication::TerrainSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_isMoving(HasArgument(commandLine, "-move")),
	m_isCycling(HasArgument(commandLine, "-cycle")),
	m_view(GetArgument(commandLine, "-view ")),
	m_dropsAtStart(HasArgument(commandLine, "-drop")),
	m_isCrackCheck(HasArgument(commandLine, "-crack"))
{
	m_isEditCheck = HasArgument(commandLine, "-edit");

	const std::string_view tiles = GetArgument(commandLine, "-tiles ");

	if (!tiles.empty())
	{
		const std::from_chars_result result = std::from_chars(tiles.data(), tiles.data() + tiles.size(), m_tilesPerSide);

		THROW_INTERNAL_ERROR_IF("\"-tiles\" needs a number from 2 to 8", result.ec != std::errc{} || m_tilesPerSide < 2 || m_tilesPerSide > 8);
	}

	TerrainSettings& settings = scene.GetTerrainSettings();
	settings.showLevels = HasArgument(commandLine, "-levels");
	settings.showWireframe = HasArgument(commandLine, "-wire");
	settings.castsShadows = !HasArgument(commandLine, "-no-terrain-shadows");
}

std::string TerrainSampleApplication::GetReportDetails()
{
	const TerrainStatistics& statistics = graphics.GetRenderer().GetTerrainStatistics();

	// the balls show that the colliders are where the ground is drawn
	unsigned int resting = 0;
	unsigned int below = 0;

	for (const Entity ball : m_balls)
	{
		const DirectX::XMFLOAT3 position = scene.GetRegistry().Get<TransformComponent>(ball).GetPosition();
		// as it is now, with what was changed
		const float ground = TerrainFoliage::Ground(scene).Get(position.x, position.z, {}).height;

		resting += std::abs(position.y - ground - ballRadius) < 0.2f;
		below += position.y < ground - ballRadius;
	}

	char text[256];
	std::snprintf(text, sizeof(text), "terrain tiles %u, nodes %u, draws %u, shadow nodes %u in %u views, tile textures last %.3f ms longest %.3f ms, upload of the last changes %.3f ms, balls %zu resting %u below %u",
		statistics.tiles, statistics.nodes, statistics.draws, statistics.shadowNodes, statistics.shadowViews,
		statistics.lastTileMilliseconds, statistics.longestTileMilliseconds, statistics.lastChangeMilliseconds, m_balls.size(), resting, below);

	return text;
}

void TerrainSampleApplication::InitializeScene()
{
	{
		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.toneMapping = ToneMapping::Neutral;
		postProcess.ambientOcclusion.enabled = true;
		postProcess.ambientOcclusion.radius = 1.0f;
	}

	{
		SceneEnvironment& environment = scene.GetEnvironment();
		environment.ambientSky = { 0.2f, 0.25f, 0.34f };
		environment.ambientGround = { 0.1f, 0.09f, 0.07f };
		environment.sky.mode = SkyMode::Gradient;
		environment.fog.enabled = true;
		environment.fog.density = 0.003f;
		environment.fog.startDistance = 60.0f;
		environment.fog.heightFalloff = 0.05f;

		if (m_isCrackCheck)
		{
			environment.fog.enabled = false;
			environment.sky.zenith = { 1.0f, 0.0f, 1.0f };
			environment.sky.horizon = { 1.0f, 0.0f, 1.0f };
			environment.sky.ground = { 1.0f, 0.0f, 1.0f };
			environment.sky.sunDiscSize = 0.0f;
			environment.sky.sunGlow = 0.0f;
		}
	}

	CreateTerrain();
	CreateObjects();
	CreateRoom();
	CreateGrass();
	CreateLights();
	SetCamera();

	if (m_dropsAtStart)
		for (unsigned int i = 0; i < 24; i++)
		{
			const float x = -14.0f + 3.0f * static_cast<float>(i % 6);
			const float z = -22.0f + 3.0f * static_cast<float>(i / 6);

			DropBall({ x, GetGroundHeight(x, z) + 2.0f + 0.3f * static_cast<float>(i % 5), z });
		}
}

std::shared_ptr<const TerrainTileData> TerrainSampleApplication::CreateTile(float cornerX, float cornerZ) const
{
	// textures of the samples which come with the engine
	const std::string folder = "Assets/Models/sponza/textures/";

	std::vector<TerrainLayer> layers(layerCount);
	layers[grassLayer] = { "Grass", folder + "sponza_ceiling_a_diff.png", folder + "sponza_ceiling_ddn.jpg", "", 4.0f, { 0.32f, 0.62f, 0.2f } };
	layers[rockLayer] = { "Rock", folder + "spnza_bricks_a_diff.png", folder + "spnza_bricks_a_ddn.png", "", 8.0f, { 0.75f, 0.75f, 0.8f } };
	layers[pathLayer] = { "Path", folder + "sponza_floor_a_diff.png", folder + "sponza_floor_ddn.jpg", "Assets/Models/glTF/ABeautifulGame/glTF/Chessboard_ORM.jpg", 4.0f, { 1.0f, 0.92f, 0.8f } };
	layers[dirtLayer] = { "Dirt", folder + "sponza_ceiling_a_diff.png", folder + "sponza_ceiling_ddn.jpg", "", 8.0f, { 0.6f, 0.4f, 0.22f } };

	TerrainTileData tile = TerrainTileData::Create(tileSize, tileSamples, lowestHeight, heightRange, std::move(layers));

	const float cellSize = tile.GetCellSize();

	for (std::uint32_t z = 0; z < tile.heightSamples; z++)
		for (std::uint32_t x = 0; x < tile.heightSamples; x++)
			tile.SetSampleHeight(x, z, GetGroundHeight(cornerX + static_cast<float>(x) * cellSize, cornerZ + static_cast<float>(z) * cellSize));

	const float texelSize = tileSize / static_cast<float>(tile.weightResolution);

	for (std::uint32_t z = 0; z < tile.weightResolution; z++)
		for (std::uint32_t x = 0; x < tile.weightResolution; x++)
		{
			const float worldX = cornerX + (static_cast<float>(x) + 0.5f) * texelSize;
			const float worldZ = cornerZ + (static_cast<float>(z) + 0.5f) * texelSize;

			const float path = 1.0f - Smooth(1.5f, 2.8f, GetPathDistance(worldX, worldZ) + Noise(worldX, worldZ) - 0.5f);
			const float rock = Smooth(0.7f, 1.2f, GetGroundSteepness(worldX, worldZ));
			const float dirt = Smooth(0.55f, 0.75f, Noise(worldX / 11.0f + 20.0f, worldZ / 11.0f)) + (1.0f - Smooth(6.0f, 9.0f, GetDistance(worldX, worldZ, holeX, holeZ)));

			float weights[layerCount] = {};
			weights[rockLayer] = rock;
			weights[pathLayer] = path * (1.0f - rock);
			weights[dirtLayer] = Saturate(dirt) * (1.0f - rock) * (1.0f - path);
			weights[grassLayer] = Saturate(1.0f - rock - weights[pathLayer] - weights[dirtLayer]);

			for (std::uint32_t layer = 0; layer < layerCount; layer++)
				tile.SetWeight(layer, x, z, static_cast<std::uint8_t>(Saturate(weights[layer]) * 255.0f + 0.5f));
		}

	tile.NormalizeWeights();

	for (std::uint32_t z = 0; z < tile.GetCellCount(); z++)
		for (std::uint32_t x = 0; x < tile.GetCellCount(); x++)
			if (GetDistance(cornerX + (static_cast<float>(x) + 0.5f) * cellSize, cornerZ + (static_cast<float>(z) + 0.5f) * cellSize, holeX, holeZ) < holeRadius)
				tile.SetHole(x, z, true);

	return std::make_shared<const TerrainTileData>(std::move(tile));
}

void TerrainSampleApplication::CreateTerrain()
{
	// around the origin
	const float start = -tileSize * static_cast<float>(m_tilesPerSide / 2);

	for (int z = 0; z < m_tilesPerSide; z++)
		for (int x = 0; x < m_tilesPerSide; x++)
		{
			const float cornerX = start + static_cast<float>(x) * tileSize;
			const float cornerZ = start + static_cast<float>(z) * tileSize;

			const std::shared_ptr<const TerrainTileData> tile = CreateTile(cornerX, cornerZ);

			m_tiles.push_back(tile);
			m_tileEntities.push_back({});
			AddTile(m_tiles.size() - 1);
		}
}

// the entity of a tile, which draws it and has its collider
void TerrainSampleApplication::AddTile(size_t index)
{
	const float start = -tileSize * static_cast<float>(m_tilesPerSide / 2);
	const size_t x = index % static_cast<size_t>(m_tilesPerSide);
	const size_t z = index / static_cast<size_t>(m_tilesPerSide);

	const Entity entity = scene.CreateEntity("Terrain " + std::to_string(x) + " " + std::to_string(z));

	scene.GetRegistry().Get<TransformComponent>(entity).SetPosition({ start + static_cast<float>(x) * tileSize, 0.0f, start + static_cast<float>(z) * tileSize });
	scene.AddTerrain(entity, m_tiles[index]);

	PhysicsBodyDescription description;
	description.shape = TerrainAssets::BuildShape(*m_tiles[index]);
	description.motionType = PhysicsMotionType::Static;

	scene.AddPhysicsBody(entity, *physics, description);

	m_tileEntities[index] = entity;
}

// removes or restores the tile in front of the default camera, whose textures go with it
void TerrainSampleApplication::ToggleTile()
{
	const size_t half = static_cast<size_t>(m_tilesPerSide / 2);
	const size_t index = half * static_cast<size_t>(m_tilesPerSide) + half;

	if (scene.IsAlive(m_tileEntities[index]))
		scene.DestroyEntity(m_tileEntities[index]);
	else
		AddTile(index);
}

void TerrainSampleApplication::CreateObjects()
{
	scene.AddMaterial("terrainWall", Material::CreateColored(graphics, { 0.62f, 0.58f, 0.5f }, 0.85f, 0.0f));
	scene.AddMaterial("terrainRoof", Material::CreateColored(graphics, { 0.45f, 0.1f, 0.06f }, 0.7f, 0.0f));
	scene.AddMaterial("terrainBrick", Material::CreateTextured(graphics, "Assets/Images/brickwall.jpg", 0.8f, 0.0f));
	scene.AddMaterial("terrainBall", Material::CreateColored(graphics, { 0.9f, 0.4f, 0.02f }, 0.35f, 0.1f));

	const auto place = [](float x, float z, float above) { return DirectX::XMFLOAT3{ x, GetGroundHeight(x, z) + above, z }; };

	// a house and a few things on the ground
	EntityFactory::CreateCube(graphics, scene, "terrainWall", { 7.0f, 4.0f, 6.0f }, place(-18.0f, 2.0f, 1.6f));
	EntityFactory::CreatePyramid(graphics, scene, "terrainRoof", { 8.0f, 3.0f, 7.0f }, place(-18.0f, 2.0f, 5.1f));
	EntityFactory::CreateCube(graphics, scene, "terrainBrick", { 2.0f, 2.0f, 2.0f }, place(6.0f, -6.0f, 0.8f));
	EntityFactory::CreateSphere(graphics, scene, "terrainWall", 2.5f, place(9.0f, 4.0f, 0.9f));

	for (unsigned int i = 0; i < 12; i++)
	{
		const float z = -40.0f + 9.0f * static_cast<float>(i);
		const float x = 7.0f * std::sin(z * 0.05f) + 1.5f;

		EntityFactory::CreateCube(graphics, scene, "terrainWall", { 0.35f, 2.4f, 0.35f }, place(x, z, 1.0f), EntityFactory::noRotation, "Post");
	}

	// a painted ring on the path, where four tiles meet
	{
		std::shared_ptr<DecalImage> image = std::make_shared<DecalImage>();
		image->width = 128;
		image->height = 128;
		image->pixels.resize(128 * 128);

		for (unsigned int y = 0; y < 128; y++)
			for (unsigned int x = 0; x < 128; x++)
			{
				const float radius = std::hypot((static_cast<float>(x) + 0.5f) / 64.0f - 1.0f, (static_cast<float>(y) + 0.5f) / 64.0f - 1.0f);
				const bool isPainted = (radius > 0.7f && radius < 0.95f) || radius < 0.25f;

				// RGBA, red in the lowest byte
				image->pixels[static_cast<size_t>(y) * 128 + x] = isPainted ? 0xFF20B0F0u : 0x0020B0F0u;
			}

		std::shared_ptr<DecalMaterial> material = std::make_shared<DecalMaterial>();
		material->albedo = std::move(image);

		const Entity entity = scene.CreateEntity("Ring");

		TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);
		transform.SetPosition(place(-1.5f, 0.0f, 0.0f));
		transform.SetEulerRotation({ DirectX::XM_PIDIV2, 0.0f, 0.0f });
		transform.SetScale({ 5.0f, 5.0f, 4.0f });

		scene.GetRegistry().Add<DecalComponent>(entity).material = std::move(material);
	}
}

// below the hole, whose ground is only seen from above
void TerrainSampleApplication::CreateRoom()
{
	constexpr float halfWidth = 6.0f;
	constexpr float floor = holeGround - roomDepth;
	constexpr float wallHeight = roomDepth - 0.1f;
	constexpr float wallY = floor + 0.5f * wallHeight;

	scene.AddMaterial("terrainRoom", Material::CreateColored(graphics, { 0.3f, 0.28f, 0.3f }, 0.9f, 0.0f));
	scene.AddMaterial("terrainTreasure", Material::CreateColored(graphics, { 1.0f, 0.65f, 0.08f }, 0.35f, 0.1f));

	EntityFactory::CreateCube(graphics, scene, "terrainRoom", { 2.0f * halfWidth, 0.5f, 2.0f * halfWidth }, { holeX, floor - 0.25f, holeZ }, EntityFactory::noRotation, "Room floor");

	for (const float side : { -1.0f, 1.0f })
	{
		EntityFactory::CreateCube(graphics, scene, "terrainRoom", { 0.5f, wallHeight, 2.0f * halfWidth }, { holeX + side * halfWidth, wallY, holeZ }, EntityFactory::noRotation, "Room wall");
		EntityFactory::CreateCube(graphics, scene, "terrainRoom", { 2.0f * halfWidth, wallHeight, 0.5f }, { holeX, wallY, holeZ + side * halfWidth }, EntityFactory::noRotation, "Room wall");
	}

	EntityFactory::CreatePyramid(graphics, scene, "terrainTreasure", { 3.0f, 3.0f, 3.0f }, { holeX, floor + 1.5f, holeZ }, EntityFactory::noRotation, "Treasure");

	EntityFactory::CreatePointLight(graphics, scene, { holeX + 2.0f, floor + 3.0f, holeZ - 2.0f }, { 5.0f, 3.0f, 1.5f });

	// balls land on it
	PhysicsBodyDescription description;
	description.motionType = PhysicsMotionType::Static;
	description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ halfWidth, 0.25f, halfWidth });

	const Entity entity = scene.CreateEntity("Room collider");

	scene.GetRegistry().Get<TransformComponent>(entity).SetPosition({ holeX, floor - 0.25f, holeZ });
	scene.AddPhysicsBody(entity, *physics, description);
}

// one field for each square of the ground, so that a change only needs new ones where it was
void TerrainSampleApplication::CreateGrass()
{
	for (const TerrainFoliage::Square square : TerrainFoliage::GetSquares({ -grassReach, -grassReach }, { grassReach, grassReach }, grassSquare))
	{
		const Entity entity = scene.CreateEntity("Grass " + std::to_string(square.x) + " " + std::to_string(square.z));

		FoliageComponent& foliage = scene.GetRegistry().Add<FoliageComponent>(entity);
		foliage.settings.fullDensityDistance = 20.0f;
		foliage.settings.endDistance = 60.0f;

		m_grass.emplace_back(square, entity);
	}

	ScatterGrass({ -grassReach, -grassReach }, { grassReach, grassReach });
}

void TerrainSampleApplication::ScatterGrass(DirectX::XMFLOAT2 areaMin, DirectX::XMFLOAT2 areaMax)
{
	const TerrainFoliage::Ground ground(scene);

	TerrainFoliage::Rules rules;
	rules.layers = { "Grass" };
	rules.allows = [](float x, float z) { return GetDistance(x, z, -18.0f, 2.0f) > 6.0f; };

	FoliageScatterSettings settings;
	settings.density = 4.0f;
	settings.minNormalY = 0.85f;

	FoliageKind grass;
	grass.vertices = Foliage::CreateGrassTuft(4, 0.35f, 0.035f, 0.09f);

	const std::vector<TerrainFoliage::Square> squares = TerrainFoliage::GetSquares(areaMin, areaMax, grassSquare);

	for (const auto& [square, entity] : m_grass)
	{
		if (std::ranges::find(squares, square) == squares.end())
			continue;

		FoliageField field = TerrainFoliage::ScatterSquare(ground, rules, settings, grassSquare, square, { grass });

		scene.GetRegistry().Get<FoliageComponent>(entity).field = field.instances.empty() ? nullptr : std::make_shared<const FoliageField>(std::move(field));
	}
}

std::optional<DirectX::XMFLOAT3> TerrainSampleApplication::FindTarget()
{
	const TransformComponent& camera = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera());
	const DirectX::XMFLOAT3 eye = camera.GetPosition();

	DirectX::XMFLOAT3 direction;
	DirectX::XMStoreFloat3(&direction, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), camera.GetQuaternionRotation()));

	const TerrainFoliage::Ground ground(scene);

	// along the ray until it is below the ground, then closer to where it crossed
	const auto isBelow = [&](float distance)
		{
			const float x = eye.x + direction.x * distance;
			const float z = eye.z + direction.z * distance;
			const FoliageSurface surface = ground.Get(x, z, {});

			// beside the tiles the height is 0
			return eye.y + direction.y * distance < surface.height;
		};

	constexpr float stride = 0.5f;

	for (float distance = stride; distance < 200.0f; distance += stride)
	{
		if (!isBelow(distance))
			continue;

		float low = distance - stride;
		float high = distance;

		for (int i = 0; i < 12; i++)
		{
			const float middle = 0.5f * (low + high);

			(isBelow(middle) ? high : low) = middle;
		}

		return DirectX::XMFLOAT3{ eye.x + direction.x * high, eye.y + direction.y * high, eye.z + direction.z * high };
	}

	return std::nullopt;
}

void TerrainSampleApplication::AddChangedGrass(const TerrainBrush& brush)
{
	m_changedGrass.push_back(brush);
}

void TerrainSampleApplication::EditWithKeys(float deltaTime)
{
	const bool isCaptured = window.input.IsKeyboardCaptured();
	const auto isHeld = [&](int key) { return !isCaptured && window.input.GetKey(key); };

	const bool raise = isHeld(KEY_R);
	const bool lower = isHeld(KEY_T);
	const bool flatten = isHeld(KEY_Y);
	const bool smooth = isHeld(KEY_U);
	const bool paint = isHeld(KEY_P);
	const bool cut = isHeld(KEY_H);
	const bool fill = isHeld(KEY_J);

	if (!(raise || lower || flatten || smooth || paint || cut || fill))
	{
		// grass once the brush is put down, not in every frame
		for (const TerrainBrush& brush : m_changedGrass)
			ScatterGrass({ brush.position.x - brush.radius, brush.position.y - brush.radius }, { brush.position.x + brush.radius, brush.position.y + brush.radius });

		m_changedGrass.clear();
		return;
	}

	const std::optional<DirectX::XMFLOAT3> target = FindTarget();

	if (!target)
		return;

	m_brush.position = { target->x, target->z };

	if (!isCaptured && window.input.GetKeyDown(KEY_Y))
		m_flattenHeight = target->y;

	const auto start = std::chrono::steady_clock::now();

	// metres per second at strength 1
	constexpr float raiseSpeed = 3.0f;
	const float blend = std::min(4.0f * m_strength * deltaTime, 1.0f);

	if (raise)
		TerrainEditing::Raise(scene, m_brush, raiseSpeed * m_strength * deltaTime);

	if (lower)
		TerrainEditing::Raise(scene, m_brush, -raiseSpeed * m_strength * deltaTime);

	if (flatten)
		TerrainEditing::Flatten(scene, m_brush, m_flattenHeight, blend);

	if (smooth)
		TerrainEditing::Smooth(scene, m_brush, std::min(4.0f * blend, 1.0f));

	if (paint)
		TerrainEditing::Paint(scene, m_brush, static_cast<std::uint32_t>(m_paintLayer), blend);

	if (cut || fill)
		TerrainEditing::SetHole(scene, m_brush, cut);

	m_brushMilliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();

	AddChangedGrass(m_brush);
}

// the same each time, in front of the default camera and across the edges of the four tiles
void TerrainSampleApplication::MakeFixedChanges(bool isSecond)
{
	const auto brush = [this](float x, float z, float radius, float softness = 0.6f)
		{
			const TerrainBrush result{ { x, z }, radius, softness };
			AddChangedGrass(result);

			return result;
		};

	const auto start = std::chrono::steady_clock::now();

	// the first changes give every tile its own copy, whose textures are all written. The second ones only write what
	// changed into those
	if (!isSecond)
	{
		// a hill over the edge of two tiles, and a pit
		TerrainEditing::Raise(scene, brush(0.0f, -17.0f, 7.0f), 3.5f);
		TerrainEditing::Raise(scene, brush(-15.0f, -22.0f, 6.0f), -2.5f);

		// a flat place over the corner of four tiles
		TerrainEditing::Flatten(scene, brush(0.0f, 0.0f, 9.0f, 0.3f), GetGroundHeight(0.0f, 0.0f) + 0.5f, 1.0f);
	}
	else
	{
		// a soft heap beside the flat place
		TerrainEditing::Raise(scene, brush(-12.0f, 6.0f, 5.0f, 1.0f), 2.5f);
		TerrainEditing::Smooth(scene, brush(-12.0f, 6.0f, 7.0f), 1.0f);

		TerrainEditing::Paint(scene, brush(9.0f, -20.0f, 6.0f), dirtLayer, 1.0f);
		TerrainEditing::Paint(scene, brush(-9.0f, -10.0f, 4.0f), pathLayer, 1.0f);

		// a new hole, and the old one partly closed
		TerrainEditing::SetHole(scene, brush(-6.0f, -27.0f, 2.5f), true);
		TerrainEditing::SetHole(scene, brush(holeX + 2.5f, holeZ, 2.5f), false);
	}

	m_brushMilliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void TerrainSampleApplication::CreateLights()
{
	// comes from behind the default camera, from the left
	EntityFactory::CreateDirectionalLight(scene, { 0.62f, 0.9f, 0.0f }, { 3.6f, 3.4f, 3.0f });

	// both shine on the ground near the house, for their shadow maps
	EntityFactory::CreateSpotLight(scene, { -30.0f, GetGroundHeight(-30.0f, -12.0f) + 9.0f, -12.0f }, { 0.65f, 0.75f, 0.0f }, { 70.0f, 18.0f, 14.0f });
	EntityFactory::CreatePointLight(graphics, scene, { -6.0f, GetGroundHeight(-6.0f, 10.0f) + 3.5f, 10.0f }, { 4.0f, 8.0f, 20.0f });
}

void TerrainSampleApplication::SetCamera()
{
	// place above the ground, pitch and yaw
	struct View
	{
		const char* name;
		float x, z, above, pitch, yaw;
	};

	const float width = tileSize * static_cast<float>(m_tilesPerSide);

	const View views[] = {
		{ "near", -12.0f, -38.0f, 12.0f, 0.27f, 0.2f },
		{ "far", -0.44f * width, -0.46f * width, 45.0f, 0.3f, 0.75f },
		{ "border", 5.0f, -24.0f, 5.0f, 0.24f, -0.14f },
		{ "hole", holeX - 5.0f, holeZ - 5.0f, 11.0f, 1.02f, 0.785f },
		{ "spot", -40.0f, -26.0f, 13.0f, 0.5f, 0.6f },
		{ "high", 0.0f, -20.0f, (std::min)(1.1f * width, 320.0f), 1.5f, 0.0f },
		{ "grazing", -30.0f, -60.0f, 2.0f, 0.03f, 0.35f } };

	const View* view = &views[0];

	for (const View& candidate : views)
		if (m_view == candidate.name)
			view = &candidate;

	THROW_INTERNAL_ERROR_IF("\"-view\" got an unknown name", !m_view.empty() && m_view != view->name);

	m_cameraPosition = { view->x, GetGroundHeight(view->x, view->z) + view->above, view->z };
	m_cameraYaw = view->yaw;
	m_camera = EntityFactory::CreateCamera(graphics, scene, m_cameraPosition, { view->pitch, view->yaw, 0.0f });
}

void TerrainSampleApplication::DropBall(DirectX::XMFLOAT3 position)
{
	if (m_balls.size() >= maxBalls)
	{
		scene.DestroyEntity(m_balls.front());
		m_balls.pop_front();
	}

	const Entity ball = EntityFactory::CreateSphere(graphics, scene, "terrainBall", 2.0f * ballRadius, position, EntityFactory::noRotation, "Ball " + std::to_string(++m_dropped));

	PhysicsBodyDescription description;
	description.shape = std::make_shared<PhysicsSphereShape>(ballRadius);
	description.motionType = PhysicsMotionType::Dynamic;

	scene.AddPhysicsBody(ball, *physics, description);

	m_balls.push_back(ball);
}

// forwards and back along the view, 40 metres in 20 seconds
void TerrainSampleApplication::MoveCamera(float deltaTime)
{
	m_time += deltaTime;

	const float distance = 20.0f * (1.0f - std::cos(m_time * DirectX::XM_2PI / 20.0f));

	scene.GetRegistry().Get<TransformComponent>(m_camera).SetPosition(
		{ m_cameraPosition.x + std::sin(m_cameraYaw) * distance, m_cameraPosition.y, m_cameraPosition.z + std::cos(m_cameraYaw) * distance });
}

void TerrainSampleApplication::OnUpdate(float deltaTime)
{
	if (m_isMoving)
		MoveCamera(deltaTime);

	// in front of the camera
	if (window.input.GetKeyDown(KEY_F) && !window.input.IsKeyboardCaptured())
	{
		const TransformComponent& camera = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera());
		const DirectX::XMFLOAT3 position = camera.GetPosition();

		DirectX::XMFLOAT3 target;
		DirectX::XMStoreFloat3(&target, DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&position),
			DirectX::XMVectorScale(DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), camera.GetQuaternionRotation()), 8.0f)));

		DropBall(target);
	}

	if (window.input.GetKeyDown(KEY_G) && !window.input.IsKeyboardCaptured())
		ToggleTile();

	m_frame++;

	// after the ground was drawn as it was made, so that the changes go the way of those at runtime
	if (m_isEditCheck && m_frame == 30)
		MakeFixedChanges(false);

	if (m_isEditCheck && m_frame == 60)
	{
		MakeFixedChanges(true);

		// and balls onto what was changed
		for (const float x : { -6.0f, -15.0f, 0.0f, 4.0f })
			DropBall({ x, 9.0f, x == -6.0f ? -27.0f : x == -15.0f ? -22.0f : -17.0f });
	}

	if (m_isCycling && m_frame % 20 == 0)
		ToggleTile();

	EditWithKeys(deltaTime);

	DrawPanel();
}

void TerrainSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(static_cast<float>(graphics.GetWidth()) - 370.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(360.0f, 460.0f), ImGuiCond_FirstUseEver);

	// where the keys change the ground
	{
		const ImVec2 middle(0.5f * static_cast<float>(graphics.GetWidth()), 0.5f * static_cast<float>(graphics.GetHeight()));

		ImGui::GetForegroundDrawList()->AddCircle(middle, 4.0f, IM_COL32(255, 255, 255, 200));
	}

	if (ImGui::Begin("Terrain sample"))
	{
		TerrainSettings& settings = scene.GetTerrainSettings();
		const TerrainStatistics& statistics = graphics.GetRenderer().GetTerrainStatistics();

		ImGui::Text("Tiles: %u", statistics.tiles);
		ImGui::Text("Nodes of the camera: %u in %u draws", statistics.nodes, statistics.draws);
		ImGui::Text("Shadow views drawn: %u with %u nodes", statistics.shadowViews, statistics.shadowNodes);
		ImGui::Text("Longest creation of a tile: %.3f ms", static_cast<double>(statistics.longestTileMilliseconds));

		ImGui::SliderFloat("level distance", &settings.levelDistance, TerrainLod::minLevelDistance, 12.0f, "%.1f nodes");
		ImGui::Checkbox("level colors", &settings.showLevels);
		ImGui::Checkbox("wireframe", &settings.showWireframe);
		ImGui::Checkbox("cast shadows", &settings.castsShadows);

		ImGui::Text("F drops a ball, %zu of %zu. G removes or restores a tile", m_balls.size(), maxBalls);

		ImGui::Separator();
		ImGui::Text("R raise, T lower, Y flatten, U smooth, P paint, H hole, J fill");
		ImGui::SliderFloat("radius", &m_brush.radius, 0.5f, 20.0f, "%.1f m");
		ImGui::SliderFloat("softness", &m_brush.softness, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("strength", &m_strength, 0.1f, 4.0f, "%.1f");
		ImGui::Combo("painted layer", &m_paintLayer, "grass\0rock\0path\0dirt\0");
		ImGui::Text("Last brush: %.3f ms, upload %.3f ms", static_cast<double>(m_brushMilliseconds), static_cast<double>(statistics.lastChangeMilliseconds));
	}

	ImGui::End();
}
