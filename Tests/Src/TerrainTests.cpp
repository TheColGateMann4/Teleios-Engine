// tiles of terrain: data, queries, files, collider, import. None of it needs a GPU
#include "TestApplication.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetLibrary.h"
#include "Importer/AssetImport.h"
#include "Importer/TerrainImport.h"
#include "Importer/TextureProcessor.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/SceneFile.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainFile.h"
#include "Terrain/TerrainQueries.h"

#include <doctest/doctest.h>

#include <DirectXTex.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	namespace fs = std::filesystem;

	constexpr XMFLOAT4 noRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	constexpr XMFLOAT3 down = { 0.0f, -1.0f, 0.0f };
	constexpr float step = 0.02f;

	// tile whose samples have the heights of a function of the place in the world
	template<class Function>
	TerrainTileData MakeTile(float size, std::uint32_t samples, const Function& height, float originX = 0.0f, float originZ = 0.0f)
	{
		TerrainTileData tile = TerrainTileData::Create(size, samples, -10.0f, 40.0f, { TerrainLayer{ "Ground" } }, 16);

		for (std::uint32_t z = 0; z < samples; z++)
			for (std::uint32_t x = 0; x < samples; x++)
				tile.SetSampleHeight(x, z, height(originX + static_cast<float>(x) * tile.GetCellSize(), originZ + static_cast<float>(z) * tile.GetCellSize()));

		return tile;
	}

	float Flat(float, float)
	{
		return 0.0f;
	}

	// every sample on its own, the worst case for diagonals
	TerrainTileData MakeRoughTile(float size, std::uint32_t samples)
	{
		std::mt19937 random(7);
		std::uniform_real_distribution<float> height(0.0f, 4.0f);

		return MakeTile(size, samples, [&](float, float) { return height(random); });
	}

	std::unique_ptr<PhysicsBody> CreateTerrain(PhysicsWorld& world, const TerrainTileData& tile, XMFLOAT3 position = { 0.0f, 0.0f, 0.0f }, float friction = 0.6f)
	{
		PhysicsBodyDescription description;
		description.shape = TerrainAssets::BuildShape(tile);
		description.motionType = PhysicsMotionType::Static;
		description.position = position;
		description.friction = friction;

		return world.CreateBody(description);
	}

	std::unique_ptr<PhysicsBody> CreateDynamic(PhysicsWorld& world, std::shared_ptr<const PhysicsShape> shape, XMFLOAT3 position, float friction = 0.6f)
	{
		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.position = position;
		description.friction = friction;

		return world.CreateBody(description);
	}

	std::shared_ptr<PhysicsShape> Sphere(float radius = 0.5f)
	{
		return std::make_shared<PhysicsSphereShape>(radius);
	}

	std::shared_ptr<PhysicsShape> Box(float x = 0.5f, float y = 0.5f, float z = 0.5f)
	{
		return std::make_shared<PhysicsBoxShape>(XMFLOAT3{ x, y, z });
	}

	std::shared_ptr<PhysicsShape> Capsule()
	{
		return std::make_shared<PhysicsCapsuleShape>(0.4f, 1.8f);
	}

	struct TemporaryFolder
	{
		fs::path path;

		TemporaryFolder()
		{
			static unsigned int counter = 0;

			path = fs::temp_directory_path() /
				("TeleiosTerrain_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));

			fs::create_directories(path);
		}

		~TemporaryFolder()
		{
			std::error_code error;
			fs::remove_all(path, error);
		}
	};

	// a grey picture whose pixels are given by a function of column and row
	template<class Function>
	void WritePicture(const fs::path& path, size_t width, size_t height, const Function& value, DXGI_FORMAT format = DXGI_FORMAT_R16_UNORM)
	{
		const ComScope com;

		DirectX::ScratchImage image;
		REQUIRE(SUCCEEDED(image.Initialize2D(format, width, height, 1, 1)));

		const DirectX::Image& pixels = *image.GetImage(0, 0, 0);

		for (size_t y = 0; y < height; y++)
			for (size_t x = 0; x < width; x++)
				if (format == DXGI_FORMAT_R16_UNORM)
					reinterpret_cast<std::uint16_t*>(pixels.pixels + y * pixels.rowPitch)[x] = static_cast<std::uint16_t>(value(x, y));
				else
					pixels.pixels[y * pixels.rowPitch + x] = static_cast<std::uint8_t>(value(x, y));

		const DirectX::WICCodecs codec = path.extension() == ".tif" ? DirectX::WIC_CODEC_TIFF : DirectX::WIC_CODEC_PNG;

		REQUIRE(SUCCEEDED(DirectX::SaveToWICFile(pixels, DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(codec), path.c_str())));
	}
}

TEST_SUITE("Terrain")
{
	TEST_CASE("A new tile is flat, whole and of its first layer")
	{
		const TerrainTileData tile = TerrainTileData::Create(1024.0f, 257, 5.0f, 100.0f);

		CHECK(tile.heights.size() == 257 * 257);
		CHECK(tile.weights.size() == 256 * 256);
		CHECK(tile.holes.size() == 256 * 256 / 8);
		CHECK(tile.GetCellSize() == 4.0f);
		CHECK(tile.GetSampleHeight(100, 200) == 5.0f);
		CHECK(tile.GetWeight(0, 0, 0) == 255);
		CHECK_FALSE(tile.IsHoleCell(3, 4));
	}

	TEST_CASE("Values out of their limits are refused")
	{
		CHECK_THROWS(TerrainTileData::Create(0.5f, 257, 0.0f, 1.0f));
		CHECK_THROWS(TerrainTileData::Create(std::numeric_limits<float>::quiet_NaN(), 257, 0.0f, 1.0f));
		CHECK_THROWS(TerrainTileData::Create(100.0f, 256, 0.0f, 1.0f));
		CHECK_THROWS(TerrainTileData::Create(100.0f, 8193, 0.0f, 1.0f));
		CHECK_THROWS(TerrainTileData::Create(100.0f, 5, 0.0f, 0.0f));
		CHECK_THROWS(TerrainTileData::Create(100.0f, 5, 0.0f, 1.0f, {}));
		CHECK_THROWS(TerrainTileData::Create(100.0f, 5, 0.0f, 1.0f, std::vector<TerrainLayer>(9)));
		CHECK_THROWS(TerrainTileData::Create(100.0f, 5, 0.0f, 1.0f, { TerrainLayer{} }, 0));

		TerrainTileData tile = TerrainTileData::Create(100.0f, 5, 0.0f, 1.0f);
		tile.heights.pop_back();
		CHECK_THROWS(tile.Validate());
		CHECK_THROWS(TerrainFile::Write(tile));
		CHECK_THROWS(TerrainAssets::BuildShape(tile));
	}

	TEST_CASE("A tile survives a round trip, its weights are normalized")
	{
		TerrainLayer rock{ "Rock", "Assets/rock.png", "Assets/rock_n.png", "Assets/rock_orm.png", 2.5f, { 0.5f, 0.6f, 0.7f } };

		TerrainTileData tile = TerrainTileData::Create(64.0f, 17, -3.0f, 12.0f, { TerrainLayer{ "Grass" }, rock, TerrainLayer{ "Sand" } }, 4);

		for (size_t i = 0; i < tile.heights.size(); i++)
			tile.heights[i] = static_cast<std::uint16_t>(i * 397);

		tile.SetHole(3, 5, true);
		tile.SetHole(15, 15, true);

		tile.SetWeight(0, 0, 0, 0); // nothing
		tile.SetWeight(0, 1, 0, 10);
		tile.SetWeight(1, 1, 0, 10);
		tile.SetWeight(2, 1, 0, 10);
		tile.SetWeight(0, 2, 0, 0);
		tile.SetWeight(1, 2, 0, 3);

		const TerrainTileData read = TerrainFile::Read(TerrainFile::Write(tile));

		CHECK(read.size == tile.size);
		CHECK(read.heightSamples == 17);
		CHECK(read.lowestHeight == -3.0f);
		CHECK(read.heightRange == 12.0f);
		CHECK(read.weightResolution == 4);
		CHECK(read.heights == tile.heights);
		CHECK(read.holes == tile.holes);
		REQUIRE(read.layers.size() == 3);
		CHECK(read.layers[1].name == "Rock");
		CHECK(read.layers[1].normalTexture == "Assets/rock_n.png");
		CHECK(read.layers[1].ormTexture == rock.ormTexture);
		CHECK(read.layers[1].repeatSize == 2.5f);
		CHECK(read.layers[1].tint.z == 0.7f);

		CHECK(read.GetWeight(0, 0, 0) == 255);
		CHECK(read.GetWeight(1, 2, 0) == 255);

		for (std::uint32_t z = 0; z < 4; z++)
			for (std::uint32_t x = 0; x < 4; x++)
				CHECK(read.GetWeight(0, x, z) + read.GetWeight(1, x, z) + read.GetWeight(2, x, z) == 255);

		CHECK(read.GetWeight(0, 1, 0) == 85);
		CHECK(read.GetWeight(2, 1, 0) == 85);
	}

	TEST_CASE("Damaged tiles are refused")
	{
		const std::vector<std::byte> content = TerrainFile::Write(TerrainTileData::Create(64.0f, 17, 0.0f, 1.0f, { TerrainLayer{ "Ground" } }, 8));

		for (size_t size = 0; size < content.size(); size += 7)
			CHECK_THROWS(TerrainFile::Read(std::span(content).first(size)));

		std::vector<std::byte> longer = content;
		longer.push_back(std::byte{});
		CHECK_THROWS(TerrainFile::Read(longer));

		// any changed byte either throws or gives a tile which can be used
		for (size_t i = 0; i < content.size(); i++)
		{
			std::vector<std::byte> changed = content;
			changed[i] ^= std::byte{ 0xFF };

			try
			{
				TerrainFile::Read(changed).Validate();
			}
			catch (const ErrorHandler::Exception&)
			{
			}
		}

		const TemporaryFolder folder;
		const fs::path path = folder.path / "tile.terrain";
		TerrainFile::Save(path, TerrainTileData::Create(64.0f, 17, 0.0f, 1.0f));
		CHECK(TerrainFile::ReadSource(path).heightSamples == 17);

		{
			std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
			file.seekp(-3, std::ios::end);
			file.put('x');
		}

		CHECK_THROWS(TerrainFile::ReadSource(path));
	}

	TEST_CASE("Edges can be copied to neighbours and compared")
	{
		TerrainTileData first = MakeRoughTile(32.0f, 17);

		for (const TerrainEdge edge : { TerrainEdge::LowX, TerrainEdge::HighX, TerrainEdge::LowZ, TerrainEdge::HighZ })
		{
			TerrainTileData second = MakeTile(32.0f, 17, Flat);
			CHECK(TerrainEdges::GetEdgeDifference(first, edge, second) > 0.5f);

			TerrainEdges::CopyEdge(first, edge, second);
			CHECK(TerrainEdges::GetEdgeDifference(first, edge, second) == 0.0f);
		}

		TerrainTileData second = MakeTile(32.0f, 17, Flat);
		TerrainEdges::CopyEdge(first, TerrainEdge::HighX, second);

		for (std::uint32_t z = 0; z < 17; z++)
			CHECK(second.GetSampleHeight(0, z) == first.GetSampleHeight(16, z));

		// another range
		TerrainTileData wider = TerrainTileData::Create(32.0f, 17, -100.0f, 200.0f, { TerrainLayer{} }, 16);
		TerrainEdges::CopyEdge(first, TerrainEdge::HighZ, wider);
		CHECK(TerrainEdges::GetEdgeDifference(first, TerrainEdge::HighZ, wider) <= 200.0f / 65535.0f);

		TerrainTileData narrow = TerrainTileData::Create(32.0f, 17, 100.0f, 1.0f, { TerrainLayer{} }, 16);
		const std::vector<std::uint16_t> before = narrow.heights;
		CHECK_THROWS(TerrainEdges::CopyEdge(first, TerrainEdge::HighX, narrow));
		CHECK(narrow.heights == before);

		TerrainTileData other = MakeTile(32.0f, 33, Flat);
		CHECK_THROWS(TerrainEdges::CopyEdge(first, TerrainEdge::HighX, other));
	}

	TEST_CASE("Queries follow the triangles, holes and layers")
	{
		TerrainTileData tile = TerrainTileData::Create(8.0f, 3, 0.0f, 65535.0f, { TerrainLayer{ "A" }, TerrainLayer{ "B" } }, 2);

		// only the corner (1, 0) of the first cell is raised
		tile.SetSampleHeight(1, 0, 4.0f);

		// below the diagonal, which goes from (0, 0) to (4, 4), the corner counts, above it not
		CHECK(*TerrainQueries::GetHeight(tile, 3.0f, 1.0f) == doctest::Approx(2.0f));
		CHECK(*TerrainQueries::GetHeight(tile, 1.0f, 3.0f) == doctest::Approx(0.0f));
		CHECK(*TerrainQueries::GetHeight(tile, 2.0f, 2.0f) == doctest::Approx(0.0f));
		CHECK(*TerrainQueries::GetHeight(tile, 4.0f, 0.0f) == doctest::Approx(4.0f));
		CHECK(*TerrainQueries::GetHeight(tile, 8.0f, 8.0f) == doctest::Approx(0.0f));

		const XMFLOAT3 flat = *TerrainQueries::GetNormal(tile, 1.0f, 3.0f);
		CHECK(flat.y == doctest::Approx(1.0f));

		// the triangle (0,0,0) (4,4,0) (4,0,4)
		const XMFLOAT3 slope = *TerrainQueries::GetNormal(tile, 3.0f, 1.0f);
		CHECK(slope.x == doctest::Approx(-std::sqrt(1.0f / 3.0f)));
		CHECK(slope.y == doctest::Approx(std::sqrt(1.0f / 3.0f)));
		CHECK(slope.z == doctest::Approx(std::sqrt(1.0f / 3.0f)));

		CHECK_FALSE(TerrainQueries::GetHeight(tile, -0.01f, 1.0f));
		CHECK_FALSE(TerrainQueries::GetHeight(tile, 1.0f, 8.01f));
		CHECK_FALSE(TerrainQueries::GetNormal(tile, std::numeric_limits<float>::quiet_NaN(), 1.0f));

		tile.SetHole(1, 0, true);
		CHECK(TerrainQueries::IsHole(tile, 5.0f, 1.0f));
		CHECK_FALSE(TerrainQueries::IsHole(tile, 3.0f, 1.0f));
		CHECK_FALSE(TerrainQueries::IsHole(tile, 5.0f, 5.0f));
		CHECK_FALSE(TerrainQueries::IsHole(tile, 9.0f, 1.0f));

		tile.SetWeight(0, 1, 0, 100);
		tile.SetWeight(1, 1, 0, 155);
		CHECK(*TerrainQueries::GetStrongestLayer(tile, 6.0f, 1.0f) == 1);
		CHECK(*TerrainQueries::GetStrongestLayer(tile, 1.0f, 1.0f) == 0);
		CHECK_FALSE(TerrainQueries::GetStrongestLayer(tile, 1.0f, -1.0f));
	}

	TEST_CASE("Rays hit the collider where the queries say")
	{
		TerrainTileData tile = MakeRoughTile(32.0f, 33);

		std::mt19937 random(11);
		std::uniform_int_distribution<std::uint32_t> cell(0, 31);

		for (int i = 0; i < 80; i++)
			tile.SetHole(cell(random), cell(random), true);

		const XMFLOAT3 origin = { 100.0f, 7.0f, -50.0f };
		const auto world = PhysicsWorld::Create();
		const auto body = CreateTerrain(*world, tile, origin);

		std::uniform_real_distribution<float> place(0.001f, 31.999f);
		int holes = 0, wrong = 0;
		float largestError = 0.0f;

		for (int i = 0; i < 4000; i++)
		{
			const float x = place(random), z = place(random);

			// right on the border of a hole either answer is right
			const auto isNearBorder = [](float value) { return std::fabs(value - std::round(value)) < 0.002f; };

			if (isNearBorder(x) || isNearBorder(z))
				continue;

			const auto hit = world->Raycast({ origin.x + x, origin.y + 100.0f, origin.z + z }, down, 200.0f);

			if (TerrainQueries::IsHole(tile, x, z))
			{
				holes++;
				wrong += hit.has_value();
				continue;
			}

			if (!hit || hit->body != body.get())
			{
				wrong++;
				continue;
			}

			largestError = std::max(largestError, std::fabs(hit->point.y - origin.y - *TerrainQueries::GetHeight(tile, x, z)));

			const XMFLOAT3 normal = *TerrainQueries::GetNormal(tile, x, z);
			wrong += normal.x * hit->normal.x + normal.y * hit->normal.y + normal.z * hit->normal.z < 0.999f;
		}

		CHECK(holes > 100);
		CHECK(wrong == 0);
		CHECK(largestError < 0.002f);

		// from below there is nothing
		CHECK_FALSE(world->Raycast({ origin.x + 16.5f, origin.y - 20.0f, origin.z + 16.25f }, { 0.0f, 1.0f, 0.0f }, 100.0f));
	}

	TEST_CASE("Casts, overlaps and penetrations find a height field")
	{
		TerrainTileData tile = MakeTile(32.0f, 17, Flat);
		tile.SetHole(8, 8, true);

		const auto world = PhysicsWorld::Create();
		const auto body = CreateTerrain(*world, tile);

		const auto sphere = world->SphereCast({ 5.0f, 5.0f, 5.0f }, 0.5f, down, 10.0f);
		REQUIRE(sphere);
		CHECK(sphere->body == body.get());
		CHECK(sphere->distance == doctest::Approx(4.5f).epsilon(0.001));
		CHECK(sphere->normal.y == doctest::Approx(1.0f));

		for (const auto& shape : { Box(), Capsule() })
		{
			const auto hit = world->ShapeCast(*shape, { 5.0f, 5.0f, 5.0f }, noRotation, down, 10.0f);
			REQUIRE(hit);
			CHECK(hit->distance == doctest::Approx(shape->GetType() == PhysicsShapeType::Box ? 4.5f : 4.1f).epsilon(0.002));
			CHECK(hit->normal.y == doctest::Approx(1.0f));
			CHECK(world->ShapeCastAll(*shape, { 5.0f, 5.0f, 5.0f }, noRotation, down, 10.0f).size() == 1);

			CHECK(world->OverlapShape(*shape, { 5.0f, 0.3f, 5.0f }, noRotation).size() == 1);
			CHECK(world->OverlapShape(*shape, { 5.0f, 3.0f, 5.0f }, noRotation).empty());

			const float height = shape->GetType() == PhysicsShapeType::Box ? 0.4f : 0.8f;
			const auto penetrations = world->GetPenetrations(*shape, { 5.0f, height, 5.0f }, noRotation);
			REQUIRE(penetrations.size() == 1);
			CHECK(penetrations.front().body == body.get());
			CHECK(penetrations.front().direction.y == doctest::Approx(1.0f).epsilon(0.01));
			CHECK(penetrations.front().depth == doctest::Approx(0.1f).epsilon(0.02));
		}

		CHECK(world->OverlapSphere({ 5.0f, 0.2f, 5.0f }, 0.5f).size() == 1);
		CHECK(world->OverlapBox({ 5.0f, 0.2f, 5.0f }, { 0.5f, 0.5f, 0.5f }, noRotation).size() == 1);
		CHECK(world->RaycastAll({ 5.0f, 5.0f, 5.0f }, down, 10.0f).size() == 1);

		// in the middle of the hole, which is 2 m wide
		CHECK_FALSE(world->SphereCast({ 17.0f, 5.0f, 17.0f }, 0.5f, down, 10.0f));
		CHECK(world->OverlapSphere({ 17.0f, 0.0f, 17.0f }, 0.5f).empty());

		PhysicsQueryFilter filter;
		filter.ignoredBody = body.get();
		CHECK_FALSE(world->Raycast({ 5.0f, 5.0f, 5.0f }, down, 10.0f, filter));
	}

	TEST_CASE("Height fields are refused for moving bodies, triggers and queries")
	{
		const TerrainTileData tile = MakeTile(16.0f, 5, Flat);
		const auto shape = TerrainAssets::BuildShape(tile);
		const auto world = PhysicsWorld::Create();

		PhysicsCompoundPart part;
		part.shape = shape;
		const auto compound = std::make_shared<PhysicsCompoundShape>(std::vector{ part });

		for (const std::shared_ptr<const PhysicsShape>& used : { std::shared_ptr<const PhysicsShape>(shape), std::shared_ptr<const PhysicsShape>(compound) })
		{
			PhysicsBodyDescription description;
			description.shape = used;
			CHECK_THROWS(world->CreateBody(description));

			description.motionType = PhysicsMotionType::Static;
			description.isTrigger = true;
			CHECK_THROWS(world->CreateBody(description));

			CHECK_THROWS(world->OverlapShape(*used, { 0.0f, 0.0f, 0.0f }, noRotation));
			CHECK_THROWS(world->ShapeCast(*used, { 0.0f, 5.0f, 0.0f }, noRotation, down, 10.0f));

			description.isTrigger = false;
			CHECK(world->CreateBody(description));
		}

		std::vector<std::uint16_t> heights(9);
		CHECK_THROWS(PhysicsHeightFieldShape(3, 0.0f, 0.0f, 1.0f, heights));
		CHECK_THROWS(PhysicsHeightFieldShape(4, 1.0f, 0.0f, 1.0f, heights));
		CHECK_THROWS(PhysicsHeightFieldShape(3, 1.0f, 0.0f, 1.0f, heights, std::vector<std::uint8_t>(3)));
	}

	TEST_CASE("A kinematic height field carries a body")
	{
		const auto world = PhysicsWorld::Create();

		PhysicsBodyDescription description;
		description.shape = TerrainAssets::BuildShape(MakeTile(16.0f, 9, Flat));
		description.motionType = PhysicsMotionType::Kinematic;
		const auto platform = world->CreateBody(description);

		const auto box = CreateDynamic(*world, Box(), { 8.0f, 0.5f, 8.0f });

		for (int i = 1; i <= 100; i++)
		{
			platform->SetKinematicTarget({ 0.0f, 0.02f * static_cast<float>(i), 0.0f }, noRotation);
			world->Update(step);
		}

		CHECK(box->GetPose().position.y == doctest::Approx(2.5f).epsilon(0.02));
	}

	TEST_CASE("Bodies rest on a height field and report their contacts")
	{
		// rises 1 m every 4 m along x
		const TerrainTileData tile = MakeTile(32.0f, 17, [](float x, float) { return x * 0.25f; });

		const auto world = PhysicsWorld::Create();
		const auto terrain = CreateTerrain(*world, tile, { 0.0f, 0.0f, 0.0f }, 1.0f);

		std::vector<XMFLOAT3> normals;
		world->SetContactHandler([&](const PhysicsContactEvent& event)
			{
				if (event.hasBegun)
					normals.push_back(event.normal);
			});

		PhysicsBodyDescription description;
		description.shape = Box();
		description.position = { 8.0f, 2.8f, 8.0f };
		description.friction = 1.0f;
		description.reportsContacts = true;
		const auto box = world->CreateBody(description);

		for (int i = 0; i < 150; i++)
			world->Update(step);

		// friction holds it on the slope
		CHECK(box->GetPose().position.x == doctest::Approx(8.0f).epsilon(0.03));
		CHECK(box->GetPose().position.y == doctest::Approx(2.0f + 0.5f * std::sqrt(1.0f + 0.25f * 0.25f)).epsilon(0.05));
		REQUIRE_FALSE(normals.empty());
		CHECK(std::fabs(normals.front().y) > 0.9f);

		// without friction of both it slides down
		terrain->SetPose({ 0.0f, 0.0f, 40.0f }, noRotation);
		const auto smooth = CreateTerrain(*world, tile, { 0.0f, 0.0f, 0.0f }, 0.0f);
		const auto slider = CreateDynamic(*world, Box(), { 24.0f, 6.7f, 16.0f }, 0.0f);

		for (int i = 0; i < 100; i++)
			world->Update(step);

		CHECK(slider->GetPose().position.x < 23.0f);
	}

	TEST_CASE("Bodies fall through holes and stay beside them")
	{
		TerrainTileData tile = MakeTile(32.0f, 17, Flat);

		for (std::uint32_t z = 6; z < 10; z++)
			for (std::uint32_t x = 6; x < 10; x++)
				tile.SetHole(x, z, true);

		const auto world = PhysicsWorld::Create();
		const auto terrain = CreateTerrain(*world, tile);

		std::vector<std::unique_ptr<PhysicsBody>> falling, resting;

		for (const auto& shape : { Sphere(), Box(), Capsule() })
		{
			falling.push_back(CreateDynamic(*world, shape, { 16.0f, 2.0f, 16.0f + 2.0f * static_cast<float>(falling.size()) - 2.0f }));
			resting.push_back(CreateDynamic(*world, shape, { 6.0f, 2.0f, 6.0f + 2.0f * static_cast<float>(resting.size()) }));
		}

		for (int i = 0; i < 100; i++)
			world->Update(step);

		for (const auto& body : falling)
			CHECK(body->GetPose().position.y < -5.0f);

		for (const auto& body : resting)
			CHECK(body->GetPose().position.y > 0.3f);
	}

	TEST_CASE("A box which hangs over the edge of a tile or into a hole stays on it")
	{
		TerrainTileData tile = MakeTile(16.0f, 9, Flat);
		tile.SetHole(4, 4, true); // from 8 to 10

		const auto world = PhysicsWorld::Create();
		const auto terrain = CreateTerrain(*world, tile);

		// most of each box is over the ground
		const auto atEdge = CreateDynamic(*world, Box(), { 15.7f, 0.55f, 4.0f });
		const auto atHole = CreateDynamic(*world, Box(), { 7.7f, 0.55f, 9.0f });

		for (int i = 0; i < 150; i++)
			world->Update(step);

		CHECK(atEdge->GetPose().position.y == doctest::Approx(0.5f).epsilon(0.02));
		CHECK(atHole->GetPose().position.y == doctest::Approx(0.5f).epsilon(0.02));
	}

	TEST_CASE("Bodies cross the border of two tiles without being caught")
	{
		for (const bool hilly : { false, true })
		{
			CAPTURE(hilly);

			const auto height = [hilly](float x, float) { return hilly ? 0.3f * std::sin((x - 32.0f) * 0.15f) : 0.0f; };

			const TerrainTileData first = MakeTile(32.0f, 33, height);
			const TerrainTileData second = MakeTile(32.0f, 33, height, 32.0f);
			CHECK(TerrainEdges::GetEdgeDifference(first, TerrainEdge::HighX, second) == 0.0f);

			const auto world = PhysicsWorld::Create();
			const auto left = CreateTerrain(*world, first, { 0.0f, 0.0f, 0.0f }, 0.0f);
			const auto right = CreateTerrain(*world, second, { 32.0f, 0.0f, 0.0f }, 0.0f);

			const auto sphere = CreateDynamic(*world, Sphere(), { 26.0f, height(26.0f, 0.0f) + 0.5f, 6.25f }, 0.0f);
			const auto box = CreateDynamic(*world, Box(), { 26.0f, height(26.0f, 0.0f) + 0.5f, 12.25f }, 0.0f);

			// turned by 30 degrees, so that a corner leads
			PhysicsBodyDescription turned;
			turned.shape = Box();
			turned.position = { 26.0f, height(26.0f, 0.0f) + 0.5f, 18.25f };
			turned.rotation = { 0.0f, std::sin(0.2618f), 0.0f, std::cos(0.2618f) };
			turned.friction = 0.0f;
			const auto corner = world->CreateBody(turned);

			PhysicsBodyDescription description;
			description.shape = Capsule();
			description.position = { 26.0f, height(26.0f, 0.0f) + 0.9f, 24.25f };
			description.friction = 0.0f;
			description.lockedAxes.angularX = description.lockedAxes.angularY = description.lockedAxes.angularZ = true;
			const auto walker = world->CreateBody(description);

			for (int i = 0; i < 20; i++)
				world->Update(step);

			constexpr float speed = 5.0f;

			for (PhysicsBody* body : { sphere.get(), box.get(), corner.get() })
				body->SetLinearVelocity({ speed, 0.0f, 0.0f });

			const PhysicsBody* bodies[] = { sphere.get(), box.get(), corner.get(), walker.get() };
			const float restHeights[] = { 0.5f, 0.5f, 0.5f, 0.9f };
			float farthest[4] = {}, lowestSpeed[4] = { speed, speed, speed, speed };

			for (int i = 0; i < 120; i++)
			{
				walker->SetLinearVelocity({ speed, walker->GetLinearVelocity().y, 0.0f });
				world->Update(step);

				for (int body = 0; body < 4; body++)
				{
					const XMFLOAT3 position = bodies[body]->GetPose().position;
					farthest[body] = std::max(farthest[body], std::fabs(position.y - height(position.x, position.z) - restHeights[body]));
					lowestSpeed[body] = std::min(lowestSpeed[body], bodies[body]->GetLinearVelocity().x);
				}
			}

			for (int body = 0; body < 4; body++)
			{
				CAPTURE(body);
				CHECK(bodies[body]->GetPose().position.x > 36.0f);

				// uphill gravity takes about 1 m/s
				CHECK(farthest[body] < (hilly ? 0.02f : 0.005f));
				CHECK(lowestSpeed[body] > (hilly ? 3.9f : 4.99f));
			}
		}
	}

	TEST_CASE("A box slides along the border of two tiles and over the corner of four")
	{
		const auto world = PhysicsWorld::Create();
		const TerrainTileData tile = MakeTile(16.0f, 17, Flat);
		std::vector<std::unique_ptr<PhysicsBody>> tiles;

		for (const float x : { -16.0f, 0.0f })
			for (const float z : { -16.0f, 0.0f })
				tiles.push_back(CreateTerrain(*world, tile, { x, 0.0f, z }, 0.0f));

		const auto along = CreateDynamic(*world, Box(), { 0.0f, 0.5f, -12.0f }, 0.0f);
		const auto diagonal = CreateDynamic(*world, Box(), { -6.0f, 0.5f, -6.0f }, 0.0f);
		const auto ball = CreateDynamic(*world, Sphere(), { -6.0f, 0.5f, 6.0f }, 0.0f);

		for (int i = 0; i < 10; i++)
			world->Update(step);

		along->SetLinearVelocity({ 0.0f, 0.0f, 3.0f });
		diagonal->SetLinearVelocity({ 4.0f, 0.0f, 4.0f });
		ball->SetLinearVelocity({ 4.0f, 0.0f, -4.0f });

		float farthest = 0.0f;

		for (int i = 0; i < 125; i++)
		{
			world->Update(step);

			for (const PhysicsBody* body : { along.get(), diagonal.get(), ball.get() })
				farthest = std::max(farthest, std::fabs(body->GetPose().position.y - 0.5f));
		}

		CHECK(farthest < 0.005f);
		CHECK(along->GetLinearVelocity().z > 2.99f);
		CHECK(diagonal->GetLinearVelocity().x > 3.99f);
		CHECK(ball->GetLinearVelocity().x > 3.99f);
	}

	TEST_CASE("A scene file leaves out height fields and says so")
	{
		TestApplication application;
		const auto shape = TerrainAssets::BuildShape(MakeTile(16.0f, 5, Flat));

		PhysicsCompoundPart part;
		part.shape = shape;

		for (const std::shared_ptr<const PhysicsShape>& used : { std::shared_ptr<const PhysicsShape>(shape),
			std::shared_ptr<const PhysicsShape>(std::make_shared<PhysicsCompoundShape>(std::vector{ part })) })
		{
			PhysicsBodyDescription description;
			description.shape = used;
			description.motionType = PhysicsMotionType::Static;
			application.scene.AddPhysicsBody(application.scene.CreateEntity("Ground"), *application.physics, description);
		}

		PhysicsBodyDescription box;
		box.shape = Box();
		application.scene.AddPhysicsBody(application.scene.CreateEntity("Box"), *application.physics, box);

		const SceneSaveResult saved = SceneFile::Save(application.scene);
		CHECK(saved.issues.size() == 2);

		for (const std::string& issue : saved.issues)
			CHECK(issue.find("height field") != std::string::npos);

		TestApplication loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data, { nullptr, loaded.physics.get() });

		CHECK(result.issues.empty());
		REQUIRE(result.entities.size() == 3);

		int bodies = 0;

		for (const Entity entity : result.entities)
			bodies += loaded.scene.GetRegistry().Has<PhysicsComponent>(entity);

		CHECK(bodies == 1);
	}

	TEST_CASE("Tiles of a picture keep its values and fit together")
	{
		const TemporaryFolder folder;

		TerrainImport::Options options;
		options.size = 64.0f;
		options.heightSamples = 17;
		options.tilesX = 2;
		options.tilesZ = 2;
		options.heightRange = 50.0f;
		options.weightResolution = 8;

		const auto value = [](size_t x, size_t y) { return (x * 977 + y * 1913) % 65536; };

		for (const char* name : { "map.png", "map.tif", "map.raw" })
		{
			CAPTURE(name);
			const fs::path picture = folder.path / name;

			if (picture.extension() == ".raw")
			{
				std::ofstream file(picture, std::ios::binary);

				for (size_t y = 0; y < 33; y++)
					for (size_t x = 0; x < 33; x++)
					{
						const std::uint16_t pixel = static_cast<std::uint16_t>(value(x, y));
						file.put(static_cast<char>(pixel & 0xFF));
						file.put(static_cast<char>(pixel >> 8));
					}
			}
			else
				WritePicture(picture, 33, 33, value);

			const std::vector<TerrainTileData> tiles = TerrainImport::MakeTiles(picture, options);
			REQUIRE(tiles.size() == 4);

			size_t wrong = 0;

			for (size_t i = 0; i < 4; i++)
				for (size_t z = 0; z < 17; z++)
					for (size_t x = 0; x < 17; x++)
						// the top row of the picture is at the highest z
						wrong += tiles[i].heights[z * 17 + x] != value(i % 2 * 16 + x, 32 - (i / 2 * 16 + z));

			CHECK(wrong == 0);
			CHECK(TerrainEdges::GetEdgeDifference(tiles[0], TerrainEdge::HighX, tiles[1]) == 0.0f);
			CHECK(TerrainEdges::GetEdgeDifference(tiles[0], TerrainEdge::HighZ, tiles[2]) == 0.0f);
		}

		// resampled: a slope stays one
		const fs::path slope = folder.path / "slope.png";
		WritePicture(slope, 100, 7, [](size_t x, size_t) { return x * 600; });

		const std::vector<TerrainTileData> tiles = TerrainImport::MakeTiles(slope, options);
		CHECK(tiles[0].heights[0] == 0);
		CHECK(tiles[1].heights[16] == 99 * 600);
		CHECK(std::abs(static_cast<int>(tiles[0].heights[16]) - 99 * 300) <= 1);
		CHECK(tiles[0].heights[16] == tiles[1].heights[0]);
		CHECK(tiles[0].heights[8 * 17 + 5] == tiles[2].heights[3 * 17 + 5]);

		const std::vector<fs::path> files = TerrainImport::WriteTiles(slope, folder.path / "out", options);
		REQUIRE(files.size() == 4);
		CHECK(files[1].filename() == "slope_1_0.terrain");
		CHECK(TerrainFile::ReadSource(files[3]).heights == tiles[3].heights);
	}

	TEST_CASE("Pictures which can't be used are refused")
	{
		const TemporaryFolder folder;
		TerrainImport::Options options;
		options.heightSamples = 17;

		const fs::path eightBit = folder.path / "low.png";
		WritePicture(eightBit, 17, 17, [](size_t x, size_t) { return x; }, DXGI_FORMAT_R8_UNORM);
		CHECK_THROWS(TerrainImport::MakeTiles(eightBit, options));

		const fs::path raw = folder.path / "odd.raw";
		std::ofstream(raw, std::ios::binary) << "123456";
		CHECK_THROWS(TerrainImport::MakeTiles(raw, options));

		options.rawWidth = 3;
		CHECK_THROWS(TerrainImport::MakeTiles(raw, options)); // 1 row

		CHECK_THROWS(TerrainImport::MakeTiles(folder.path / "missing.png", {}));
		CHECK_THROWS(TerrainImport::GetOptions({ { "sizes", "2" } }));
		CHECK_THROWS(TerrainImport::GetOptions({ { "size", "2m" } }));
		CHECK_THROWS(TerrainImport::GetOptions({ { "samples", "-1" } }));

		const TerrainImport::Options parsed = TerrainImport::GetOptions({ { "size", "512" }, { "tilesx", "3" }, { "lowest", "-5.5" } });
		CHECK(parsed.size == 512.0f);
		CHECK(parsed.tilesX == 3);
		CHECK(parsed.lowestHeight == -5.5f);
	}

	TEST_CASE("Tiles are imported and shared")
	{
		const TemporaryFolder folder;

		AssetImport::Options options;
		options.root = folder.path;
		options.contentFolder = folder.path / "Content";

		const TerrainTileData tile = MakeRoughTile(32.0f, 17);
		const fs::path source = folder.path / "Assets" / "tile.terrain";
		TerrainFile::Save(source, tile);

		CHECK(AssetImport::Add(options, source));
		CHECK_THROWS(AssetImport::Add(options, source, { { "usage", "data" } }));

		AssetImport::Result result = AssetImport::Import(options);
		CHECK(result.errors.empty());
		CHECK(result.imported == 1);

		{
			const AssetLibrary library(options.contentFolder);
			const AssetId id = library.Require("Assets/tile.terrain", AssetType::Terrain);

			const auto first = TerrainAssets::GetShared(library, id);
			CHECK(first->heights == tile.heights);
			CHECK(TerrainAssets::GetShared(library, id) == first);

			const auto shape = TerrainAssets::GetSharedShape(library, id);
			CHECK(shape->GetHeights() == tile.heights);
			CHECK(TerrainAssets::GetSharedShape(library, id) == shape);
		}

		// a source which is damaged is refused, the older import stays
		{
			std::fstream file(source, std::ios::binary | std::ios::in | std::ios::out);
			file.seekp(-3, std::ios::end);
			file.put('x');
		}

		fs::last_write_time(source, fs::last_write_time(source) + std::chrono::seconds(5));

		result = AssetImport::Import(options);
		CHECK(result.errors.size() == 1);

		// right container around a content which is not one
		const std::vector<std::byte> content = TerrainFile::Write(tile);
		AssetFile::Write(source, AssetType::Terrain, TerrainFile::version, std::span(content).first(content.size() - 1));

		result = AssetImport::Import(options);
		CHECK(result.errors.size() == 1);
	}
}
