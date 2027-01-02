// the part of "Editor.exe -check" for materials, assets and imports
#include "EditorCheck.h"

#include "EditorApplication.h"
#include "EditorAssetCheck.h"
#include "EditorMaterials.h"
#include "EditorObjects.h"

#include "Assets/AssetLibrary.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Imgui/ImguiLayer.h"
#include "Scene/ComponentAccess.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/PrefabComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "System/ContentPaths.h"

#include <DirectXTex.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>

namespace
{
	constexpr const char* brickPath = "Assets/Images/brickwall.jpg";
	constexpr const char* duckPath = "Assets/Models/glTF/Duck/glTF/Duck.gltf";
	constexpr const char* manPath = "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf";
	constexpr unsigned int longestImport = 100; // steps

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	// one second of silence
	void WriteSound(const std::filesystem::path& path)
	{
		std::string wave("RIFF\x24\x08\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\x40\x1f\0\0\x80\x3e\0\0\x02\0\x10\0data\0\x08\0\0", 44);
		wave.append(2048, '\0');

		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << wave;
	}

	// the share of the pixels of an area which differ between two pictures, nothing if they can't be compared
	std::optional<double> GetDifference(const std::filesystem::path& first, const std::filesystem::path& second, const EditorAssetCheckState::Area& area)
	{
		DirectX::ScratchImage images[2];
		const std::filesystem::path* paths[2] = { &first, &second };

		for (size_t i = 0; i < 2; i++)
			if (FAILED(DirectX::LoadFromWICFile(paths[i]->c_str(), DirectX::WIC_FLAGS_FORCE_RGB, nullptr, images[i])))
				return std::nullopt;

		const DirectX::Image& left = *images[0].GetImage(0, 0, 0);
		const DirectX::Image& right = *images[1].GetImage(0, 0, 0);

		if (left.width != right.width || left.height != right.height || area[2] <= area[0] || area[3] <= area[1]
			|| area[2] > static_cast<int>(left.width) || area[3] > static_cast<int>(left.height))
			return std::nullopt;

		size_t count = 0;

		for (int y = area[1]; y < area[3]; y++)
			for (int x = area[0]; x < area[2]; x++)
			{
				const std::uint8_t* a = left.pixels + static_cast<size_t>(y) * left.rowPitch + static_cast<size_t>(x) * 4;
				const std::uint8_t* b = right.pixels + static_cast<size_t>(y) * right.rowPitch + static_cast<size_t>(x) * 4;

				if (std::abs(a[0] - b[0]) > 4 || std::abs(a[1] - b[1]) > 4 || std::abs(a[2] - b[2]) > 4)
					count++;
			}

		return static_cast<double>(count) / (static_cast<double>(area[2] - area[0]) * static_cast<double>(area[3] - area[1]));
	}
}

bool EditorCheck::UpdateAssets(unsigned int step)
{
	if (!m_assets)
		m_assets = std::make_shared<EditorAssetCheckState>();

	EditorAssetCheckState& state = *m_assets;
	EditorDocument& document = *m_application.m_document;
	Scene& scene = m_application.scene;
	EditorAssetTools& tools = *m_application.m_assetTools;

	// the point of the window where a point of the world is seen
	const auto seen = [&](DirectX::XMFLOAT3 position)
		{
			const std::optional<DirectX::XMFLOAT3> point = ScenePicking::ToScreen(m_application.GetScreenView(), position);

			return point ? DirectX::XMFLOAT2(point->x, point->y) : m_application.GetMiddle();
		};

	// what the meshes of an entity and of those below it cover in the window
	const auto getArea = [&](std::uint64_t id)
		{
			const ScreenView view = m_application.GetScreenView();
			const int width = static_cast<int>(m_application.graphics.GetWidth());
			const int height = static_cast<int>(m_application.graphics.GetHeight());

			EditorAssetCheckState::Area area = { width, height, 0, 0 };
			std::vector<Entity> open = { document.Find(id) };

			for (size_t i = 0; i < open.size() && !open[i].IsNull(); i++)
			{
				const std::vector<Entity>& children = scene.GetRegistry().Get<HierarchyComponent>(open[i]).children;
				open.insert(open.end(), children.begin(), children.end());

				const MeshComponent* mesh = scene.GetRegistry().TryGet<MeshComponent>(open[i]);

				if (mesh == nullptr || !mesh->initialized || mesh->sceneIndex >= scene.GetWorldBounds().size())
					continue;

				const BoundingBox& box = scene.GetWorldBounds()[mesh->sceneIndex];

				for (unsigned int corner = 0; corner < 8; corner++)
				{
					const std::optional<DirectX::XMFLOAT3> point = ScenePicking::ToScreen(view, { corner & 1 ? box.max.x : box.min.x,
						corner & 2 ? box.max.y : box.min.y, corner & 4 ? box.max.z : box.min.z });

					if (!point)
						continue;

					area[0] = (std::min)(area[0], static_cast<int>(std::floor(point->x)));
					area[1] = (std::min)(area[1], static_cast<int>(std::floor(point->y)));
					area[2] = (std::max)(area[2], static_cast<int>(std::ceil(point->x)));
					area[3] = (std::max)(area[3], static_cast<int>(std::ceil(point->y)));
				}
			}

			return EditorAssetCheckState::Area{ std::clamp(area[0], 0, width), std::clamp(area[1], 0, height),
				std::clamp(area[2], 0, width), std::clamp(area[3], 0, height) };
		};

	// that two pictures differ in at least that share of an area, or hardly at all
	const auto expectDifferent = [&](const char* first, const char* second, const EditorAssetCheckState::Area& area, double share, const char* what)
		{
			const std::optional<double> difference = GetDifference(m_pictures / first, m_pictures / second, area);
			Expect(difference && *difference >= share, std::format("{}: {:.1f} % of its pixels differ", what, difference.value_or(-0.01) * 100.0));
		};

	const auto expectSame = [&](const char* first, const char* second, const EditorAssetCheckState::Area& area, const char* what)
		{
			const std::optional<double> difference = GetDifference(m_pictures / first, m_pictures / second, area);
			Expect(difference && *difference <= 0.01, std::format("{}: {:.1f} % of its pixels differ", what, difference.value_or(-0.01) * 100.0));
		};

	const auto materialOf = [&](std::uint64_t id)
		{
			for (const std::uint64_t dressed : EditorMaterials::GetDressed(document, document.Find(id)))
			{
				const std::vector<std::string>& materials = scene.GetRegistry().Get<MaterialComponent>(document.Find(dressed)).materials;

				if (!materials.empty())
					return materials.front();
			}

			return std::string();
		};

	const auto showInterface = [&](bool isShown)
		{
			ImguiLayer& imgui = m_application.graphics.GetRenderer().GetImguiLayer();

			if (imgui.IsVisible() != isShown)
				imgui.ToggleVisibility(isShown);
		};

	const auto useContent = [&](const std::string& folder)
		{
			ContentPaths::SetContentFolder(folder);
			AssetLibrary::ReopenShared();
		};

	const auto undoTo = [&](size_t steps)
		{
			while (document.GetHistory().GetUndoCount() > steps && document.Undo())
			{}
		};

	const auto expectNoIssues = [&](const char* what)
		{
			Expect(document.GetIssues().empty(), what);

			for (const std::string& issue : document.GetIssues())
				Print("issue: " + issue);

			document.ClearIssues();
		};

	// true once the import ended, the step is repeated until then
	const auto isImported = [&]()
		{
			if (tools.IsImporting() && ++state.waited < longestImport)
			{
				m_step--;
				return false;
			}

			state.waited = 0;
			Expect(!tools.IsImporting() && !tools.HasImportFailed(), "the import ended without errors");

			return true;
		};

	const EditorAssets::Payload brick = EditorAssets::MakeAssetPayload(brickPath, AssetType::Texture);

	switch (step)
	{
		case 0:
		{
			document.ClearIssues();
			document.New();

			Expect(EditorObjects::Create(document, "Box", { 0.0f, -0.5f, 0.0f }), "created a floor");
			state.floor = document.GetSelection().front();

			EditorTransform transform;
			transform.id = state.floor;
			transform.scale = DirectX::XMFLOAT3{ 12.0f, 1.0f, 12.0f };
			document.SetTransforms({ transform });

			// beside the middle, where models are dropped
			Expect(EditorObjects::Create(document, "Box", { -2.5f, 0.75f, 0.0f }), "created a box");
			state.box = document.GetSelection().front();
			transform.id = state.box;
			transform.scale = DirectX::XMFLOAT3{ 1.5f, 1.5f, 1.5f };
			document.SetTransforms({ transform });
			break;
		}

		case 1:
			state.boxArea = getArea(state.box);
			showInterface(false);
			document.Select(state.box);
			Expect(document.Delete(), "took the box away");
			break;

		case 2:
			TakePicture("box-none.png");
			break;

		case 3:
			document.Undo();
			document.ClearSelection();
			state.saved = Save("materials-before.scene");
			state.steps = document.GetHistory().GetUndoCount();
			break;

		case 4:
			TakePicture("box-plain.png");
			break;

		case 5:
		{
			expectDifferent("box-plain.png", "box-none.png", state.boxArea, 0.5, "the box is drawn");

			const std::string material = EditorMaterials::Add(document);
			Expect(!material.empty(), "added a material");

			EditorMaterials::Set(document, material, "color.albedo", DynamicValue::Make(DirectX::XMFLOAT3{ 0.9f, 0.05f, 0.05f }));

			for (const float roughness : { 0.8f, 0.3f })
				EditorMaterials::Set(document, material, "metalness.roughness", DynamicValue::Make(roughness), 99);

			Expect(document.GetHistory().GetUndoCount() == state.steps + 3, "the drag of a slider is one step");
			Expect(tools.Drop(seen({ -2.5f, 0.75f, 0.0f }), EditorAssets::MakeMaterialPayload(material)), "a material was dropped on the box");
			Expect(materialOf(state.box) == material, "the box has it");
			break;
		}

		case 6:
			TakePicture("box-red.png");
			break;

		case 7:
			undoTo(state.steps);
			break;

		case 8:
			TakePicture("box-undone.png");
			break;

		case 9:
			expectDifferent("box-red.png", "box-plain.png", state.boxArea, 0.5, "the material changed the box");
			expectSame("box-undone.png", "box-plain.png", state.boxArea, "the undo gave the same box again");
			Expect(Save("materials-undone.scene") == state.saved, "the scene saves the same bytes after the materials were undone");

			Expect(tools.Drop(seen({ -2.5f, 0.75f, 0.0f }), brick), "a texture was dropped on the box");
			Expect(materialOf(state.box) == "brickwall", "which made a material with it");
			break;

		case 10:
			TakePicture("box-brick.png");
			break;

		case 11:
			expectDifferent("box-brick.png", "box-none.png", state.boxArea, 0.5, "the box with the dropped texture is drawn");
			expectDifferent("box-brick.png", "box-plain.png", state.boxArea, 0.5, "and shows it");
			document.Undo();
			break;

		case 12:
			TakePicture("box-brick-undone.png");
			break;

		case 13:
			document.Redo();
			break;

		case 14:
			TakePicture("box-brick-redone.png");
			break;

		case 15:
		{
			expectSame("box-brick-undone.png", "box-plain.png", state.boxArea, "undo of the texture");
			expectSame("box-brick-redone.png", "box-brick.png", state.boxArea, "redo of the texture");

			// a copy which was never drawn, given in the frame in which it is made
			const std::string copy = EditorMaterials::Duplicate(document, "brickwall");
			Expect(EditorMaterials::Assign(document, { state.box }, 0, copy), "gave the box a copy of the material");
			break;
		}

		case 16:
			TakePicture("box-copy.png");
			break;

		case 17:
		{
			expectSame("box-copy.png", "box-brick.png", state.boxArea, "the box with the copy looks the same");
			undoTo(state.steps);

			// as the list of the inspector gives a material which nothing had so far
			const std::string fresh = EditorMaterials::Add(document);
			EditorMaterials::Set(document, fresh, "color.albedo", DynamicValue::Make(DirectX::XMFLOAT3{ 1.0f, 1.0f, 1.0f }));
			EditorMaterials::Set(document, fresh, "color.albedoMap", DynamicValue::Make(std::string(brickPath)));
			Expect(EditorMaterials::Assign(document, { state.box }, 0, fresh), "gave the box a new textured material");
			break;
		}

		case 18:
			TakePicture("box-fresh.png");
			break;

		case 19:
			expectSame("box-fresh.png", "box-brick.png", state.boxArea, "the box with the new material looks the same");
			undoTo(state.steps);
			expectNoIssues("giving materials had no issues");
			break;

		case 20:
			TakePicture("models-none.png");
			break;

		case 21:
			Expect(tools.Drop(seen({ 0.3f, 0.0f, 0.0f }), EditorAssets::MakeAssetPayload(duckPath, AssetType::Model)), "a model was dropped on the floor");
			break;

		case 22:
			Expect(document.GetSelection().size() == 1, "the model is selected");
			state.duck = document.GetSelection().front();
			Expect(tools.Drop(seen({ 2.8f, 0.0f, 0.0f }), EditorAssets::MakeAssetPayload(manPath, AssetType::Model)), "a skinned model was dropped");
			break;

		case 23:
			Expect(document.GetSelection().size() == 1, "the skinned model is selected");
			state.man = document.GetSelection().front();
			break;

		case 24:
			state.duckArea = getArea(state.duck);
			state.manArea = getArea(state.man);
			document.ClearSelection();
			TakePicture("models.png");
			break;

		case 25:
		{
			expectDifferent("models.png", "models-none.png", state.duckArea, 0.2, "the dropped model is drawn");
			expectDifferent("models.png", "models-none.png", state.manArea, 0.1, "the dropped skinned model is drawn");

			// several textures in one frame: on a basic shape, a model and a skinned one
			state.steps = document.GetHistory().GetUndoCount();
			Expect(tools.Drop(seen({ -2.5f, 0.75f, 0.0f }), brick), "a texture was dropped on the box");
			Expect(EditorAssets::DropOnEntity(document, state.duck, brick), "a texture was dropped on the model");
			Expect(EditorAssets::DropOnEntity(document, state.man, brick), "a texture was dropped on the skinned model");
			Expect(materialOf(state.man) != materialOf(state.duck), "the skinned one got a material of its own");
			expectNoIssues("the textures had no issues");
			break;
		}

		case 26:
			TakePicture("textured.png");
			break;

		case 27:
			expectDifferent("textured.png", "models-none.png", state.boxArea, 0.5, "the box is drawn");
			expectDifferent("textured.png", "models.png", state.boxArea, 0.5, "and textured");
			expectDifferent("textured.png", "models-none.png", state.duckArea, 0.2, "the textured model is drawn");
			expectDifferent("textured.png", "models.png", state.duckArea, 0.2, "and textured");
			expectDifferent("textured.png", "models-none.png", state.manArea, 0.1, "the textured skinned model is drawn");
			expectDifferent("textured.png", "models.png", state.manArea, 0.1, "and textured");
			undoTo(state.steps);
			break;

		case 28:
			TakePicture("textured-undone.png");
			break;

		case 29:
			while (document.Redo())
			{}
			break;

		case 30:
			TakePicture("textured-redone.png");
			break;

		case 31:
			expectSame("textured-undone.png", "models.png", state.boxArea, "undo of the textures, box");
			expectSame("textured-undone.png", "models.png", state.duckArea, "undo of the textures, model");
			expectSame("textured-redone.png", "textured.png", state.boxArea, "redo of the textures, box");
			expectSame("textured-redone.png", "textured.png", state.duckArea, "redo of the textures, model");
			expectSame("textured-undone.png", "models.png", state.manArea, "undo of the textures, skinned model");
			expectSame("textured-redone.png", "textured.png", state.manArea, "redo of the textures, skinned model");
			expectNoIssues("undo and redo had no issues");

			showInterface(true);
			document.Select(state.box);
			break;

		// not in the frame in which the windows come back, which takes the tabs they had
		case 32:
			tools.ShowMaterial(materialOf(state.box));
			break;

		case 33:
			TakePicture("materials-panel.png");
			break;

		// one at a time, since focusing two docked windows in one frame only shows the last
		case 34:
			tools.ShowAsset(brickPath, AssetType::Texture);
			break;

		// thumbnails are made a few in each frame
		case 35:
			TakePicture("assets-panel.png");
			Expect(tools.IsOverScene(m_application.GetMiddle()), "the middle of the window is the scene");
			Expect(!tools.IsOverScene({ static_cast<float>(m_application.graphics.GetWidth()) - 20.0f, m_application.GetMiddle().y }),
				"the right side is a panel, where a drop does not reach the scene");
			break;

		case 36:
		{
			// a folder of a game with a new file, as someone copied it there
			state.project = m_folder / "project";
			WriteSound(state.project / "Assets" / "Sounds" / "silence.wav");

			const std::vector<std::string> files = EditorAssets::FindNewFiles(state.project);
			Expect(files.size() == 1, "the new file of the project is found");

			m_application.m_project = {};
			m_application.m_project.root = state.project;
			state.content = ContentPaths::GetContentFolder();
			break;
		}

		case 37:
			TakePicture("new-files.png");
			tools.Import(state.project, EditorAssets::FindNewFiles(state.project));
			break;

		case 38:
			if (!isImported())
				break;

			// its content has no sky, so the editor says that it keeps its own
			document.ClearIssues();
			useContent(ToText(state.project / "Build" / "Content"));
			Expect(AssetLibrary::GetShared().Find("Assets/Sounds/silence.wav", AssetType::Audio).IsValid(), "the library has the new file without a restart");
			useContent(state.content);

			document.Select(state.floor);
			state.prefab = tools.MakePrefab();
			Expect(!state.prefab.empty() && std::filesystem::exists(state.project / state.prefab), "a prefab was written");
			break;

		case 39:
		{
			if (!isImported())
				break;

			document.ClearIssues();
			useContent(ToText(state.project / "Build" / "Content"));

			showInterface(false);
			document.ClearSelection();
			break;
		}

		case 40:
			TakePicture("prefab-none.png");
			break;

		case 41:
			Expect(tools.Drop(seen({ 0.0f, 0.0f, -2.5f }), EditorAssets::MakeAssetPayload(state.prefab, AssetType::Prefab)), "the prefab was dropped");
			break;

		case 42:
		{
			const std::vector<Entity> selected = document.GetSelectedEntities();
			Expect(selected.size() == 1 && scene.GetRegistry().Has<PrefabComponent>(selected.front()), "the instance says where it comes from");

			const std::vector<ComponentAccess::Component> components = selected.empty() ? std::vector<ComponentAccess::Component>()
				: ComponentAccess::GetComponents(scene, selected.front());
			const auto origin = std::ranges::find(components, "PrefabComponent", &ComponentAccess::Component::name);
			Expect(origin != components.end() && !origin->isEditable, "where it comes from can't be edited");

			expectNoIssues("the prefab had no issues");
			break;
		}

		case 43:
			TakePicture("prefab.png");
			break;

		case 44:
		{
			const std::vector<Entity> selected = document.GetSelectedEntities();

			if (!selected.empty())
				expectDifferent("prefab.png", "prefab-none.png", getArea(document.GetSelection().front()), 0.2, "the instance of the prefab is drawn");

			showInterface(true);
			useContent(state.content);
			break;
		}

		case 45:
			TakePicture("prefab-panel.png");
			break;

		case 46:
			return false;

		default:
			break;
	}

	return true;
}
