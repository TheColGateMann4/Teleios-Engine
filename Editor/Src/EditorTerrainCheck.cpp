// the terrain part of "Editor.exe -check": a landscape is made with the brushes and made up mouse input, its pictures are
// compared where it changed, and undo and redo give the same bytes and pictures
#include "EditorCheck.h"

#include "EditorApplication.h"
#include "EditorObjects.h"
#include "EditorTerrain.h"

#include "Scene/PaintedFoliageSystem.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/PaintedFoliageComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainQueries.h"

#include <DirectXTex.h>
#include <imgui.h>

#include <chrono>
#include <cstring>
#include <format>

namespace
{
	constexpr int framesOfStroke = 20;

	size_t CountChanged(const std::filesystem::path& first, const std::filesystem::path& second)
	{
		DirectX::ScratchImage images[2];
		const std::filesystem::path* paths[2] = { &first, &second };

		for (size_t i = 0; i < 2; i++)
			if (FAILED(DirectX::LoadFromWICFile(paths[i]->c_str(), DirectX::WIC_FLAGS_FORCE_RGB, nullptr, images[i])))
				return SIZE_MAX;

		const DirectX::Image& left = *images[0].GetImage(0, 0, 0);
		const DirectX::Image& right = *images[1].GetImage(0, 0, 0);

		if (left.width != right.width || left.height != right.height || left.format != right.format)
			return SIZE_MAX;

		size_t count = 0;

		for (size_t y = 0; y < left.height; y++)
			for (size_t x = 0; x < left.width; x++)
				if (std::memcmp(left.pixels + y * left.rowPitch + x * 4, right.pixels + y * right.rowPitch + x * 4, 4) != 0)
					count++;

		return count;
	}
}

void EditorCheck::CheckTerrain()
{
	struct State
	{
		std::vector<std::byte> flat;
		std::vector<std::byte> made;
		size_t steps = 0;
		std::uint64_t box = 0;
		std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	};

	const std::shared_ptr<State> state = std::make_shared<State>();

	const auto document = [this]() -> EditorDocument& { return *m_application.m_document; };
	const auto tool = [this]() -> EditorTerrainTool& { return m_application.m_terrain.tool; };

	const auto look = [this](DirectX::XMFLOAT3 position, float pitch, float yaw)
		{
			Do([this, position, pitch, yaw]() { m_application.SetCameraPose({ position, pitch, yaw }); });
			Wait(3);
		};

	const auto showInterface = [this](bool isShown)
		{
			Do([this, isShown]()
				{
					ImguiLayer& imgui = m_application.graphics.GetRenderer().GetImguiLayer();

					if (imgui.IsVisible() != isShown)
						imgui.ToggleVisibility(isShown);
				});
		};

	// made up input for the brush which is chosen, from one point of the ground to another, one dab or two a frame
	const auto stroke = [this, tool, document](TerrainTool which, float radius, DirectX::XMFLOAT3 from, DirectX::XMFLOAT3 to, bool isInverted = false,
		int frames = framesOfStroke)
		{
			for (int i = 0; i <= frames + 1; i++)
				Do([=, this]()
					{
						tool().tool = which;
						tool().brush.radius = radius;

						const float part = static_cast<float>((std::min)(i, frames)) / static_cast<float>(frames);
						const ScreenView view = m_application.GetScreenView();
						const std::optional<DirectX::XMFLOAT3> point = ScenePicking::ToScreen(view, { from.x + (to.x - from.x) * part,
							from.y + (to.y - from.y) * part, from.z + (to.z - from.z) * part });

						if (!point)
							return Expect(false, "the point of a stroke is before the camera");

						BrushInput input;
						input.point = { point->x, point->y };
						input.isPressed = i == 0;
						input.isDown = i <= frames;
						input.isInverted = isInverted;
						input.deltaTime = 1.0f / 30.0f;
						tool().Update(document(), view, input);
					});
		};

	const auto compare = [this](const char* first, const char* second, size_t atLeast, const char* what)
		{
			Do([=, this]()
				{
					const size_t changed = CountChanged(m_pictures / first, m_pictures / second);

					Expect(changed != SIZE_MAX && changed >= atLeast, std::format("{} changed {} pixels", what, changed));
				});
		};

	// still plants, so that pictures can be compared
	const auto calmWind = [this]()
		{
			m_application.scene.GetRegistry().ForEach<PaintedFoliageComponent>([](Entity, PaintedFoliageComponent& component)
				{
					component.settings.windStrength = 0.0f;
				});
		};

	const DirectX::XMFLOAT3 overview = { 0.0f, 48.0f, -82.0f };

	Do([this, document]()
		{
			m_application.m_terrain.Reset();
			document().ClearIssues();
			document().New();
			m_application.graphics.GetRenderer().GetImguiLayer().SetPostedInput(true);
		});
	showInterface(true);
	Wait(3);

	// the dialog of the Create menu
	look(overview, 0.52f, 0.0f);
	Do([this]() { m_application.m_terrain.AskForTerrain({ 0.0f, 0.0f, 0.0f }); });
	Picture("terrain-dialog.png");
	Click("Create terrain", "Create");
	Wait(5);
	Do([this, state, document]()
		{
			Expect(EditorTerrain::GetTiles(document()).size() == 1, "the dialog made a tile of terrain");
			Expect(document().Undo(), "undo of the terrain");

			EditorTerrainOptions options;
			options.size = 64.0f;
			options.tilesX = 2;
			options.tilesZ = 2;
			Expect(EditorTerrain::Create(document(), options, { 0.0f, 0.0f, 0.0f }), "made 2 by 2 tiles");
			document().ClearSelection();
			state->steps = document().GetHistory().GetUndoCount();
		});
	Do([this]() { m_application.graphics.GetRenderer().GetImguiLayer().SetPostedInput(false); });
	showInterface(false);
	Wait(5);
	Do([this, state]() { state->flat = Save("terrain-flat.scene"); });
	Picture("terrain-flat.png");

	// hills over the edges of the tiles, a valley and a plateau
	Do([tool]()
		{
			tool().brush.strength = 1.0f;
			tool().brush.softness = 0.9f;
		});
	stroke(TerrainTool::Raise, 30.0f, { -36.0f, 0.0f, 26.0f }, { -6.0f, 0.0f, 34.0f }, false, 40);
	stroke(TerrainTool::Raise, 18.0f, { -24.0f, 0.0f, 26.0f }, { -24.0f, 0.0f, 26.0f }, false, 20);
	stroke(TerrainTool::Raise, 22.0f, { 34.0f, 0.0f, 28.0f }, { 30.0f, 0.0f, 12.0f }, false, 24);
	stroke(TerrainTool::Raise, 14.0f, { 18.0f, 0.0f, -14.0f }, { 24.0f, 0.0f, -20.0f }, true, 8);
	stroke(TerrainTool::Smooth, 20.0f, { -34.0f, 0.0f, 26.0f }, { 34.0f, 0.0f, 28.0f });
	Picture("terrain-sculpted.png");
	compare("terrain-flat.png", "terrain-sculpted.png", 20000, "sculpting");

	// rock on the steep parts by a rule, a path and a shore of sand by the brush
	Do([this, document]()
		{
			EditorFillRule rule;
			rule.minSlope = 24.0f;
			rule.blend = 6.0f;

			const std::uint64_t tile = m_application.scene.GetRegistry().Get<IdComponent>(EditorTerrain::GetTiles(document()).front()).id;
			Expect(EditorTerrain::FillLayer(document(), tile, 2, rule), "filled the rock by its slope");
		});
	Do([tool]()
		{
			tool().brush.softness = 0.5f;
			tool().brush.layer = 1;
		});
	stroke(TerrainTool::Paint, 3.0f, { -30.0f, 0.0f, -30.0f }, { -6.0f, 0.0f, -8.0f });
	stroke(TerrainTool::Paint, 3.0f, { -6.0f, 0.0f, -8.0f }, { 14.0f, 0.0f, -2.0f });
	Do([tool]() { tool().brush.layer = 3; });
	stroke(TerrainTool::Paint, 11.0f, { 18.0f, 0.0f, -14.0f }, { 24.0f, 0.0f, -20.0f });
	Picture("terrain-painted.png");
	compare("terrain-sculpted.png", "terrain-painted.png", 5000, "painting");

	// a hole with a cellar below it
	Do([this, document]()
		{
			const auto box = [&](DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 scale)
				{
					Expect(EditorObjects::Create(document(), "Box", position), "created a part of the cellar");

					EditorTransform transform;
					transform.id = document().GetSelection().front();
					transform.position = position;
					transform.scale = scale;
					document().SetTransforms({ transform });
				};

			box({ -20.0f, -4.0f, -14.0f }, { 10.0f, 0.4f, 10.0f });
			box({ -20.0f, -2.2f, -10.6f }, { 7.0f, 3.6f, 0.4f });
			box({ -23.4f, -2.2f, -14.0f }, { 0.4f, 3.6f, 7.0f });
			Expect(EditorObjects::Create(document(), "Point light", { -19.0f, -2.0f, -14.0f }), "created a light in the cellar");
			document().ClearSelection();
		});
	look({ -20.0f, 16.0f, -32.0f }, 0.75f, 0.0f);
	Picture("hole-before.png");
	stroke(TerrainTool::Hole, 3.2f, { -20.0f, 0.0f, -14.0f }, { -20.0f, 0.0f, -14.0f }, false, 2);
	Picture("hole.png");
	compare("hole-before.png", "hole.png", 3000, "the hole");

	// an object which stands on the ground goes up with it
	Do([this, state, document, tool]()
		{
			Expect(EditorObjects::Create(document(), "Box", { 8.0f, 0.5f, -24.0f }), "created a box on the ground");
			state->box = document().GetSelection().front();
			document().ClearSelection();
			tool().brush.movesObjects = true;
		});
	Wait(3);
	look({ 8.0f, 14.0f, -46.0f }, 0.5f, 0.0f);
	stroke(TerrainTool::Raise, 9.0f, { 8.0f, 0.0f, -24.0f }, { 8.0f, 0.0f, -24.0f }, false, 8);
	Do([this, state, document, tool]()
		{
			const float y = m_application.scene.GetRegistry().Get<TransformComponent>(document().Find(state->box)).GetPosition().y;

			Expect(y > 1.5f, std::format("the box went up with the ground to {:.2f}", y));
			tool().brush.movesObjects = false;
		});
	Picture("terrain-follow.png");

	// plants: grass on the meadow, pines on the hills, flowers beside the path
	look(overview, 0.52f, 0.0f);
	Picture("plants-before.png");
	Do([this, document, tool, calmWind]()
		{
			std::string kind;
			Expect(EditorTerrain::AddKind(document(), EditorTerrain::MakeGrassKind()), "added grass");
			Expect(EditorTerrain::AddKind(document(), EditorTerrain::MakeFlowerKind()), "added flowers");

			FoliagePaintKind pine = EditorTerrain::MakePineKind();
			pine.density = 0.12f;
			Expect(EditorTerrain::AddKind(document(), std::move(pine)), "added pines");
			calmWind();
			tool().brush.kind = "Grass";
			tool().brush.softness = 0.5f;
		});
	stroke(TerrainTool::Foliage, 20.0f, { -30.0f, 0.0f, -26.0f }, { 2.0f, 0.0f, -28.0f });
	Do([tool]() { tool().brush.kind = "Flowers"; });
	stroke(TerrainTool::Foliage, 7.0f, { -8.0f, 0.0f, -14.0f }, { 4.0f, 0.0f, -10.0f }, false, 8);
	Do([tool]() { tool().brush.kind = "Pine"; });
	stroke(TerrainTool::Foliage, 16.0f, { -48.0f, 0.0f, 6.0f }, { -10.0f, 0.0f, 10.0f });
	stroke(TerrainTool::Foliage, 14.0f, { 44.0f, 0.0f, -4.0f }, { 48.0f, 0.0f, 30.0f });
	Do(calmWind);
	Wait(5);
	Picture("terrain-plants.png");
	compare("plants-before.png", "terrain-plants.png", 10000, "planting");

	// erasing takes some away
	Do([tool]() { tool().brush.kind = "Grass"; });
	stroke(TerrainTool::Foliage, 7.0f, { -16.0f, 0.0f, -28.0f }, { -10.0f, 0.0f, -28.0f }, true);
	Picture("plants-erased.png");
	compare("terrain-plants.png", "plants-erased.png", 1000, "erasing");

	// all undone and done again, with the same bytes and the same picture
	Do([this, state, document]()
		{
			state->made = Save("terrain-made.scene");

			size_t undone = 0;

			while (document().GetHistory().GetUndoCount() > state->steps && document().Undo())
				undone++;

			Expect(Save("terrain-undone.scene") == state->flat, std::format("the same bytes after {} undos", undone));
		});
	Wait(20);
	Picture("terrain-undone.png");
	Do([this]()
		{
			const size_t changed = CountChanged(m_pictures / "terrain-flat.png", m_pictures / "terrain-undone.png");

			Expect(changed == 0, std::format("after the undos {} pixels differ from the flat terrain", changed));
		});
	Do([this, state, document, calmWind]()
		{
			while (document().Redo())
			{}

			// the redone components have the wind of new ones
			calmWind();
			Expect(Save("terrain-redone.scene") == state->made, "redo gives the same bytes again");
		});
	Do([this, state, document]()
		{
			Expect(document().Open(m_folder / "terrain-made.scene") && document().GetIssues().empty(), "opened the landscape again");
			Expect(Save("terrain-again.scene") == state->made, "it saves the same bytes");
		});
	Do(calmWind);

	// the panel with a ring of the brush on a hill
	showInterface(true);
	look({ -2.0f, 24.0f, -40.0f }, 0.45f, 0.0f);
	Do([this, document, tool]()
		{
			tool().tool = TerrainTool::Raise;
			tool().brush.radius = 9.0f;
			tool().brush.kind = "Grass";
			m_application.m_terrain.Show();

			const ScreenView view = m_application.GetScreenView();

			BrushInput input;
			input.point = { view.size.x * 0.45f, view.size.y * 0.42f };
			tool().Update(document(), view, input);
			Expect(tool().GetHit().has_value(), "the brush is on the ground under the mouse");
		});
	Picture("terrain-panel.png");

	// what the inspector shows of a tile
	Do([this, document, tool]()
		{
			tool().tool = TerrainTool::None;
			document().Select(m_application.scene.GetRegistry().Get<IdComponent>(EditorTerrain::GetTiles(document()).front()).id);
			ImGui::SetWindowFocus(EditorInspectorPanel::name);
		});
	Picture("terrain-inspector.png");

	// the landscape alone
	showInterface(false);
	Do([document]() { document().ClearSelection(); });
	look({ -6.0f, 23.0f, -50.0f }, 0.38f, 0.05f);
	Wait(20);
	Picture("terrain-landscape.png");
	Do([this, state]()
		{
			Print(std::format("terrain part took {:.1f} s", std::chrono::duration<double>(std::chrono::steady_clock::now() - state->start).count()));
		});
	showInterface(true);
}
