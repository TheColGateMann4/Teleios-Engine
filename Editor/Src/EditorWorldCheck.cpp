// the part of the check about large worlds: a small world in the folder of the check, made, edited and loaded as a game
// does. Or only a look at a world which was opened, with the times of opening a region
#include "EditorCheck.h"

#include "EditorApplication.h"
#include "EditorRegions.h"

#include "Assets/AssetLibrary.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/WorldStreaming.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <imgui.h>

#include <chrono>
#include <cmath>
#include <format>

using Clock = std::chrono::steady_clock;

struct EditorWorldCheckState
{
	std::filesystem::path root;
	Clock::time_point start;
	Clock::time_point last;
	double longest = 0.0; // milliseconds between two frames
	unsigned int frames = 0;
	std::vector<std::byte> alone; // bytes of the open region without neighbours
	std::uint64_t moved = 0;
};

namespace
{
	constexpr float size = 64.0f;
	constexpr WorldRegionCoordinates middle = { 1, 1 };

	float GetHeight(float x, float z)
	{
		return 2.5f * std::sin(x * 0.07f) * std::cos(z * 0.06f);
	}

	// ground which fits its neighbours, and a few boxes of a colour of the region
	void WriteRegion(const std::filesystem::path& path, WorldRegionCoordinates region, float raised)
	{
		Scene scene;
		SceneEnvironment environment;
		PostProcessSettings postProcess;
		EditorDocument::SetNewSceneLook(environment, postProcess);
		scene.GetEnvironment() = environment;
		scene.GetPostProcess() = postProcess;

		const float left = size * static_cast<float>(region.x);
		const float low = size * static_cast<float>(region.z);

		TerrainTileData tile = TerrainTileData::Create(size, 65, -10.0f, 30.0f);

		for (std::uint32_t z = 0; z < tile.heightSamples; z++)
			for (std::uint32_t x = 0; x < tile.heightSamples; x++)
				// a bump which is nothing at the ends, so that only the edges along Z don't fit
				tile.SetSampleHeight(x, z, GetHeight(left + static_cast<float>(x), low + static_cast<float>(z))
					+ raised * std::sin(DirectX::XM_PI * static_cast<float>(z) / size));

		const Entity ground = scene.CreateEntity("Ground");
		scene.GetRegistry().Get<TransformComponent>(ground).SetPosition({ left, 0.0f, low });
		scene.AddTerrain(ground, std::make_shared<TerrainTileData>(std::move(tile)));

		const float red = 0.15f + 0.3f * static_cast<float>(region.x);
		const float blue = 0.15f + 0.3f * static_cast<float>(region.z);
		const std::string material = std::format("region{}{}", region.x, region.z);
		scene.AddMaterialData(material, Material::DescribeColored({ red, 0.25f, blue }, 0.7f, 0.0f));

		for (int i = 0; i < 4; i++)
		{
			const float x = left + 14.0f + 12.0f * static_cast<float>(i);
			const float z = low + 20.0f + 8.0f * static_cast<float>(i % 2);

			EntityFactory::CreatePrimitive(scene, material, { .type = PrimitiveType::Box, .halfExtents = { 2.0f, 2.0f + static_cast<float>(i), 2.0f } },
				{ x, GetHeight(x, z) + raised + 2.0f + static_cast<float>(i), z }, EntityFactory::noRotation, "Box");
		}

		std::filesystem::create_directories(path.parent_path());
		SceneFile::SaveToFile(scene, path);
	}

	double Milliseconds(Clock::duration duration)
	{
		return std::chrono::duration<double, std::milli>(duration).count();
	}
}

void EditorCheck::CheckWorld()
{
	m_worldCheck = std::make_shared<EditorWorldCheckState>();
	const std::shared_ptr<EditorWorldCheckState> state = m_worldCheck;
	state->root = m_folder / "game";

	EditorWorldWorkspace& world = *m_application.m_world;

	// without the camera moving by itself, and with the window as it is at the start
	const auto setUi = [this](bool isVisible)
		{
			ImguiLayer& imgui = m_application.graphics.GetRenderer().GetImguiLayer();

			if (imgui.IsVisible() != isVisible)
				imgui.ToggleVisibility(isVisible);
		};

	const auto serialize = [this]() { return m_application.m_document->Serialize().data; };

	// measures until all neighbours are there
	const auto waitForNeighbours = [this, state](size_t count)
		{
			Do([state]()
				{
					state->last = Clock::now();
					state->longest = 0.0;
					state->frames = 0;
				});

			m_actions.push_back([this, state, count]()
				{
					const Clock::time_point now = Clock::now();

					// the first one includes the load of the open region itself
					if (state->frames++ > 1)
						state->longest = (std::max)(state->longest, Milliseconds(now - state->last));

					state->last = now;

					const EditorNeighbours& neighbours = m_application.m_world->GetNeighbours();

					return (neighbours.GetShownCount() == count && !neighbours.IsBusy()) || state->frames > 3000;
				});
		};

	const auto topView = [this]()
		{
			const float at = size * 1.5f;

			m_application.SetCameraPose({ { at, 230.0f, at - 1.0f }, 1.565f, 0.0f });
		};

	Do([this, state, &world, setUi]()
		{
			setUi(true);
			m_application.NewScene();

			const std::filesystem::path file = state->root / "Assets" / "Worlds" / "island.data";

			m_application.NewWorld(file);
			Expect(world.GetWorld().IsOpen() && world.GetWorld().GetRoot() == state->root, "made a world");
			Expect(world.GetWorld().SetRegionSize(size), "set the size of its regions");

			// eight regions with ground, and the ninth made by the editor
			for (int z = 0; z < 3; z++)
				for (int x = 0; x < 3; x++)
				{
					const std::filesystem::path path = world.GetWorld().MakeScenePath({ x, z });
					WriteRegion(path, { x, z }, x == 2 && z == 1 ? 1.5f : 0.0f);
					Expect(world.GetWorld().AddRegion({ x, z }, path), "added a region");
				}

			Expect(world.NewRegion({ 3, 1 }), "made a new region");
			Expect(world.Save(), "saved the world");

			state->start = Clock::now();
			world.OpenRegion(middle);
		});

	Wait(2);
	waitForNeighbours(8);

	Do([this, state, &world]()
		{
			Print(std::format("opened a region with 8 neighbours in {:.0f} ms, longest frame {:.1f} ms",
				Milliseconds(Clock::now() - state->start), state->longest));

			Expect(world.GetNeighbours().GetShownCount() == 8, "the neighbours are shown");
			Expect(world.GetOpenRegion() == middle, "the map knows the open region");
		});

	Do([setUi, topView]() { setUi(false); topView(); });
	Wait(20);
	Picture("world-top.png");

	Do([&world]() { world.showsNeighbours = false; });
	Wait(20);

	Do([state, serialize]() { state->alone = serialize(); });
	Picture("world-alone.png");

	Do([&world]() { world.showsNeighbours = true; });
	Wait(2);
	waitForNeighbours(8);

	Do([this, state, serialize]()
		{
			Expect(serialize() == state->alone, "the region saves the same bytes with and without neighbours");
		});

	Wait(20);
	Picture("world-again.png");

	Do([this]()
		{
			size_t lit = 0;
			const std::optional<size_t> hidden = CountPictureDifferences(m_pictures / "world-top.png", m_pictures / "world-alone.png", &lit);
			const std::optional<size_t> again = CountPictureDifferences(m_pictures / "world-top.png", m_pictures / "world-again.png");

			Print(std::format("pixels: {} lit without neighbours, {} differ with them, {} after they came back",
				lit, hidden.value_or(0), again.value_or(0)));
			Expect(hidden && *hidden > 20000, "the neighbours are seen in the picture");
			Expect(again && *again < 2000, "and they come back as they were");
		});

	Do([this, setUi]()
		{
			setUi(true);
			m_application.SetCameraPose({ { size * 2.0f - 20.0f, 30.0f, size - 10.0f }, 0.5f, 0.35f });
		});

	Wait(30);
	Picture("world-ui.png");

	Do([this, &world]()
		{
			Expect(!world.GetSeams().empty(), "the edge to the raised neighbour is found");
			world.TakeSeams();
		});

	Wait(20);

	Do([this, &world]()
		{
			Expect(world.GetSeams().empty(), "the heights of the neighbour were taken over");
		});

	Picture("world-seam.png");

	Do([this]() { Expect(m_application.m_document->Undo(), "undo of the heights"); });
	Wait(20);

	Do([this, state]()
		{
			// a box in the region to the east, where it doesn't belong
			Expect(m_application.m_document->Create([](EditorContext& context)
				{
					const float x = size * 2.0f + 8.0f;
					const float z = size + 44.0f;

					return std::vector<Entity>{ EntityFactory::CreatePrimitive(*context.load.graphics, context.scene, "region11",
						{ .type = PrimitiveType::Box, .halfExtents = { 3.0f, 3.0f, 3.0f } }, { x, GetHeight(x, z) + 5.0f, z }, EntityFactory::noRotation, "Stray") };
				}), "made an object outside of the region");

			state->moved = m_application.m_document->GetSelection().front();
		});

	Wait(20);

	// the tree, which marks it
	Do([]() { ImGui::SetWindowFocus("Scene"); });
	Wait(5);

	Do([this, &world, state]()
		{
			Expect(world.GetOutside().size() == 1 && world.IsOutside(state->moved), "it is told to be outside");
		});

	Picture("world-outside.png");
	Do([&world]() { world.AskToMove(); });
	Picture("world-move.png");
	PressKey(VK_ESCAPE);
	Wait(5);

	Do([this, &world, state]()
		{
			Expect(world.MoveSelected(), "moved it into the file of that region");
			Expect(m_application.m_document->Find(state->moved).IsNull() && !m_application.m_document->IsModified(), "and saved both");
		});

	Wait(40);

	Do([this, state, &world]()
		{
			Expect(world.Save(), "saved the world");
			m_application.m_assetTools->Import(state->root, {});
		});

	Wait(2);
	m_actions.push_back([this]() { return !m_application.m_assetTools->IsImporting(); });
	Wait(5);

	Do([this, state, &world]()
		{
			const std::filesystem::path content = state->root / "Build" / "Content";

			Expect(world.GetWorld().FindUnimported(content).empty(), "imported what the world has");

			// as a game does
			try
			{
				const AssetLibrary library(content);
				Scene scene;
				SceneLoadContext context;
				context.physics = m_application.physics.get();
				context.assets = &library;

				WorldStreaming streaming(world.GetWorld().GetDescription(), m_application.jobs, scene, context);
				const DirectX::XMFLOAT3 point = { size * 1.5f, 0.0f, size * 1.5f };
				streaming.SetPoints(std::span(&point, 1));
				streaming.LoadNow();

				const WorldStreamingCounts counts = streaming.GetCounts();
				const std::vector<Entity> east = streaming.GetEntities({ 2, 1 });

				Expect(counts.loaded == 10 && counts.failed == 0, std::format("a game loads {} regions of the saved world", counts.loaded));
				Expect(std::ranges::any_of(east, [&](Entity entity) { return scene.GetDisplayName(entity) == "Stray"; }),
					"with the moved object in its new one");
			}
			catch (const ErrorHandler::Exception& exception)
			{
				Expect(false, exception.what());
			}

			// the issue of the content folder without the sky of the engine is to be expected
			world.Close();
			m_application.NewScene();
		});

	Wait(5);
	Do([this]() { Finish(); });
}

void EditorCheck::CheckOpenWorld()
{
	m_worldCheck = std::make_shared<EditorWorldCheckState>();
	const std::shared_ptr<EditorWorldCheckState> state = m_worldCheck;

	EditorWorldWorkspace& world = *m_application.m_world;

	Do([this, state, &world]()
		{
			// the region with the most around it
			const WorldDescription& description = world.GetWorld().GetDescription();
			WorldRegionCoordinates best = {};
			size_t most = 0;

			for (const WorldRegionDescription& region : description.regions)
			{
				size_t count = 1;

				for (const WorldRegionDescription& other : description.regions)
					count += std::abs(other.x - region.x) <= 1 && std::abs(other.z - region.z) <= 1;

				if (count > most)
				{
					most = count;
					best = { region.x, region.z };
				}
			}

			Expect(most > 0, "the world has regions");
			state->start = Clock::now();
			state->last = state->start;
			world.OpenRegion(best);
		});

	Wait(2);

	m_actions.push_back([this, state, &world]()
		{
			const Clock::time_point now = Clock::now();

			if (state->frames++ > 1)
				state->longest = (std::max)(state->longest, Milliseconds(now - state->last));

			state->last = now;

			return (world.GetOpenRegion() && !world.GetNeighbours().IsBusy()) || state->frames > 3000;
		});

	Do([this, state, &world]()
		{
			Print(std::format("opened a region with {} neighbours in {:.0f} ms, longest frame after it {:.1f} ms",
				world.GetNeighbours().GetShownCount(), Milliseconds(state->last - state->start), state->longest));
			Print(std::format("{} objects outside, {} edges which don't fit", world.GetOutside().size(), world.GetSeams().size()));

			for (const std::string& issue : m_application.m_document->GetIssues())
				Print("issue: " + issue);
		});

	Wait(60);
	Picture("sample-ui.png");

	Do([this, &world]()
		{
			const EditorRegions::Square square = EditorRegions::GetSquare(world.GetWorld().GetDescription(), *world.GetOpenRegion());
			const float extent = square.high.x - square.low.x;
			const DirectX::XMFLOAT2 at = square.GetMiddle();

			m_application.graphics.GetRenderer().GetImguiLayer().ToggleVisibility(false);
			m_application.SetCameraPose({ { at.x, extent * 3.2f, at.y - 1.0f }, 1.565f, 0.0f });
		});

	Wait(30);
	Picture("sample-top.png");
	Wait(2);
	Do([this]() { Finish(); });
}
