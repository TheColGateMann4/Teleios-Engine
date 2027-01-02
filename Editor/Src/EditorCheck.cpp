#include "EditorCheck.h"

#include "EditorApplication.h"
#include "EditorInspection.h"
#include "EditorObjects.h"

#include "Scene/ComponentAccess.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "System/Log.h"

#include <DirectXTex.h>

#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>

namespace
{
	constexpr const char* modelPath = "Assets/Models/glTF/DamagedHelmet/glTF/DamagedHelmet.gltf";
	constexpr unsigned int framesBetweenSteps = 20;

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}
}

// pixels which differ between two pictures of one size, nothing if they can't be compared
std::optional<size_t> CountPictureDifferences(const std::filesystem::path& first, const std::filesystem::path& second, size_t* litPixels)
{
	DirectX::ScratchImage images[2];
	const std::filesystem::path* paths[2] = { &first, &second };

	for (size_t i = 0; i < 2; i++)
		if (FAILED(DirectX::LoadFromWICFile(paths[i]->c_str(), DirectX::WIC_FLAGS_FORCE_RGB, nullptr, images[i])))
			return std::nullopt;

	const DirectX::Image& left = *images[0].GetImage(0, 0, 0);
	const DirectX::Image& right = *images[1].GetImage(0, 0, 0);

	if (left.width != right.width || left.height != right.height || left.format != right.format)
		return std::nullopt;

	size_t count = 0;
	size_t lit = 0;

	for (size_t y = 0; y < left.height; y++)
	{
		const std::uint8_t* a = left.pixels + y * left.rowPitch;
		const std::uint8_t* b = right.pixels + y * right.rowPitch;

		for (size_t x = 0; x < left.width; x++)
		{
			if (std::memcmp(a + x * 4, b + x * 4, 4) != 0)
				count++;

			if (a[x * 4] > 16 || a[x * 4 + 1] > 16 || a[x * 4 + 2] > 16)
				lit++;
		}
	}

	if (litPixels != nullptr)
		*litPixels = lit;

	return count;
}

EditorCheck::EditorCheck(EditorApplication& application, std::filesystem::path pictures, bool hasScene)
	:
	m_application(application),
	m_pictures(std::move(pictures)),
	m_hasScene(hasScene)
{
	wchar_t temporary[MAX_PATH + 1] = {};
	GetTempPathW(MAX_PATH, temporary);

	m_folder = std::filesystem::path(temporary) / std::format("TeleiosEditorCheck-{}", GetCurrentProcessId());
	std::filesystem::create_directories(m_folder);

	if (m_pictures.empty())
		m_pictures = m_folder;

	std::filesystem::create_directories(m_pictures);
}

void EditorCheck::Print(const std::string& text) const
{
	Log::Write(LogLevel::Info, "check", text);
	std::printf("check: %s\n", text.c_str());
	std::fflush(stdout);
}

void EditorCheck::Expect(bool isRight, const std::string& what)
{
	if (!isRight)
		m_failed++;

	Print(std::format("{}: {}", isRight ? "ok" : "FAILED", what));
}

std::vector<std::byte> EditorCheck::Save(const char* name)
{
	const std::filesystem::path path = m_folder / name;
	std::vector<std::byte> data;

	if (m_application.m_document->SaveAs(path))
	{
		data.resize(std::filesystem::file_size(path));

		std::ifstream file(path, std::ios::binary);
		file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
	}

	Expect(!data.empty(), std::format("saved {} with {} bytes", name, data.size()));

	return data;
}

void EditorCheck::Update()
{
	if (!m_actions.empty())
	{
		if (m_actions.front()())
			m_actions.pop_front();

		return;
	}

	// what was changed is drawn, and models are loaded
	if (++m_waitedFrames < framesBetweenSteps)
		return;

	m_waitedFrames = 0;

	// a world which was opened is only looked at, its scenes are not changed
	if (m_application.m_world->GetWorld().IsOpen() && m_worldCheck == nullptr)
	{
		CheckOpenWorld();
		return;
	}

	switch (m_step++)
	{
		case 0:
			if (!m_hasScene)
				MakeScene();
			else
				Expect(!m_application.m_document->GetPath().empty(), "opened the scene");
			break;

		case 1:
			Edit();
			break;

		case 2:
			CompareBytes();

			// pictures of the scene alone
			m_application.m_document->ClearSelection();
			m_application.graphics.GetRenderer().GetImguiLayer().ToggleVisibility(false);
			break;

		case 3:
			TakePicture("before.png");
			break;

		case 4:
			Delete();
			break;

		case 5:
			TakePicture("deleted.png");
			break;

		case 6:
			Expect(m_application.m_document->Undo(), "undo of the delete");
			break;

		case 7:
			TakePicture("restored.png");
			break;

		case 8:
			ComparePictures();
			Expect(Save("after.scene") == m_saved, "the scene saves the same bytes after delete and undo");
			ShowInterface();
			break;

		case 9:
			TakePicture("interface.png");
			break;

		case 10:
			if (m_hasScene)
				Finish();
			else
				BuildMap();
			break;

		case 11:
			if (!m_hasScene)
				CheckMap();
			break;

		case 12:
			if (!m_hasScene)
				ShowHandles(GizmoMode::Move);
			break;

		case 13:
			if (!m_hasScene)
				TakePicture("handles-move.png");
			break;

		case 14:
			if (!m_hasScene)
			{
				DragHandle(GizmoHandle::X);
				ShowHandles(GizmoMode::Rotate);
			}
			break;

		case 15:
			if (!m_hasScene)
				TakePicture("handles-rotate.png");
			break;

		case 16:
			if (!m_hasScene)
			{
				DragHandle(GizmoHandle::Y);
				ShowHandles(GizmoMode::Scale);
			}
			break;

		case 17:
			if (!m_hasScene)
				TakePicture("handles-scale.png");
			break;

		case 18:
			if (!m_hasScene)
			{
				DragHandle(GizmoHandle::Y);
				MakeMarks();
			}
			break;

		case 19:
			if (!m_hasScene)
				TakePicture("marks.png");
			break;

		case 20:
			if (!m_hasScene)
				ShowMenu();
			break;

		case 21:
			if (!m_hasScene)
			{
				TakePicture("menu.png");
				ShowPicker();
			}
			break;

		case 22:
			if (!m_hasScene)
				TakePicture("picker.png");
			break;

		case 23:
			if (!m_hasScene)
			{
				OperateMenus();
				ShowPanels();
			}
			break;

		case 24:
			if (!m_hasScene)
				CheckTerrain();
			break;

		default:
			if (m_hasScene || m_worldCheck != nullptr)
				Finish();
			else if (!UpdateAssets(m_step - 26))
				CheckWorld();

			break;
	}
}

void EditorCheck::ShowMenu()
{
	m_application.m_showsAllShapes = false;
	m_application.m_document->Select(m_dragged);
	m_application.m_menuPoint = m_application.GetMiddle();
}

void EditorCheck::ShowPicker()
{
	m_application.m_choice = { "Model", AssetType::Model, m_application.GetMiddle() };
	m_application.m_isChoiceNew = true;
}

void EditorCheck::Finish()
{
	std::error_code error;

	// the files of a failed check are kept to compare them
	if (m_failed != 0)
		Print("files in " + ToText(m_folder));
	else if (m_pictures != m_folder)
		std::filesystem::remove_all(m_folder, error);

	Print(m_failed == 0 ? "PASSED" : std::format("FAILED, {} checks", m_failed));
	Print("pictures in " + ToText(m_pictures));

	m_application.RequestExit(m_failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
}

void EditorCheck::BuildMap()
{
	EditorDocument& document = *m_application.m_document;
	Scene& scene = m_application.scene;

	m_application.m_showsAllShapes = false;
	document.ClearIssues();
	document.New();

	// made as the menu does it, and stood on the floor once the scene has the meshes
	const auto create = [&](const char* name, DirectX::XMFLOAT3 point, const std::string& asset = {})
		{
			Expect(EditorObjects::Create(document, name, point, asset), std::format("created a {}", name));

			return document.GetSelection().empty() ? 0 : document.GetSelection().front();
		};

	const auto scale = [&](std::uint64_t id, DirectX::XMFLOAT3 value)
		{
			EditorTransform transform;
			transform.id = id;
			transform.scale = value;
			document.SetTransforms({ transform });
		};

	const std::uint64_t floor = create("Box", { 0.0f, -0.5f, 0.0f });
	scale(floor, { 16.0f, 1.0f, 16.0f });
	document.AddComponent("PhysicsBody");

	const std::uint64_t wall = create("Box", { -4.5f, 1.0f, 2.0f });
	scale(wall, { 0.5f, 2.0f, 6.0f });
	document.AddComponent("PhysicsBody");

	create("Model", { 1.8f, 1.2f, 1.0f }, modelPath);
	create("Point light", { -1.5f, 0.0f, -1.0f });

	create("Trigger box", { 3.5f, 0.0f, -0.5f });
	document.AddComponent("Endpoints");
	document.SetCount("Endpoints", "endpoints", 1);
	document.SetField("Endpoints", "endpoints[0].name", DynamicValue::Make(std::string("goal")));

	document.Rename(create("Empty", { -2.5f, 0.0f, -2.0f }), "Spawn point");

	m_dragged = create("Box", { 0.0f, 0.0f, 0.0f });

	// a material of a game whose surface shader the editor doesn't have
	{
		MaterialData material;
		material.properties.albedo = { 0.1f, 0.4f, 0.8f };
		material.properties.roughness = 0.5f;
		material.properties.surface.shader = "EditorCheckUnknown";
		material.properties.surface.parameters.push_back({ "speed", { 2.0f, 0.0f, 0.0f, 0.0f } });
		scene.AddMaterialData("painted", material);
		scene.AddMaterial("painted", Material::CreateColored(m_application.graphics, material.properties.albedo, 0.5f, 0.0f));

		if (const Entity entity = document.Find(wall); !entity.IsNull())
			if (MaterialComponent* component = scene.GetRegistry().TryGet<MaterialComponent>(entity))
				component->materials.assign(component->materials.size(), "painted");
	}

	Expect(document.GetIssues().empty(), "the map was built without issues");

	for (const std::string& issue : document.GetIssues())
		Print("issue: " + issue);
}

void EditorCheck::CheckMap()
{
	EditorDocument& document = *m_application.m_document;
	Scene& scene = m_application.scene;

	// the menu settles what it makes, here it is the box of the handles which is looked at
	const std::uint64_t ids[] = { m_dragged };
	Expect(EditorObjects::Settle(document, ids, 0.0f), "the new box has its mesh");

	if (const Entity box = document.Find(m_dragged); !box.IsNull())
	{
		const float height = scene.GetRegistry().Get<TransformComponent>(box).GetPosition().y;
		Expect(std::fabs(height - 0.5f) < 0.01f, std::format("the box stands on the floor, its middle is at {:.3f}", height));
	}

	const std::vector<std::byte> saved = Save("map.scene");

	Expect(document.Open(m_folder / "map.scene"), "opened the map");
	Expect(document.GetSaveLosses().empty(), "nothing of it would be lost");

	for (const std::string& loss : document.GetSaveLosses())
		Print("lost: " + loss);

	const auto material = scene.GetMaterialData().find("painted");
	Expect(material != scene.GetMaterialData().end() && material->second.properties.surface.shader == "EditorCheckUnknown",
		"the material keeps its surface shader");
	Expect(Save("map-again.scene") == saved, "the map saves the same bytes after it was opened");
}

void EditorCheck::ShowHandles(GizmoMode mode)
{
	EditorDocument& document = *m_application.m_document;

	m_application.m_gizmo.mode = mode;
	document.Select(m_dragged);
}

void EditorCheck::DragHandle(GizmoHandle handle)
{
	EditorDocument& document = *m_application.m_document;
	Scene& scene = m_application.scene;

	const ScreenView view = m_application.GetScreenView();
	const std::vector<GizmoShape> shapes = m_application.m_gizmo.GetShapes(document, view);

	// a point where the mouse would grab the handle
	std::optional<DirectX::XMFLOAT2> point;

	for (const GizmoShape& shape : shapes)
		for (size_t i = 1; i < shape.points.size() && !point; i++)
			if (shape.handle == handle)
			{
				const DirectX::XMFLOAT2 middle = { (shape.points[i - 1].x + shape.points[i].x) * 0.5f, (shape.points[i - 1].y + shape.points[i].y) * 0.5f };

				if (EditorGizmo::Hit(shapes, middle) == handle)
					point = middle;
			}

	Expect(point.has_value(), "the handle can be grabbed");

	if (!point)
		return;

	const auto read = [&]()
		{
			const TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(document.Find(m_dragged));

			std::vector<float> values(10);
			const DirectX::XMFLOAT3 position = transform.GetPosition();
			const DirectX::XMFLOAT3 size = transform.GetScale();
			DirectX::XMFLOAT4 rotation;
			DirectX::XMStoreFloat4(&rotation, transform.GetQuaternionRotation());

			return std::vector<float>{ position.x, position.y, position.z, rotation.x, rotation.y, rotation.z, rotation.w, size.x, size.y, size.z };
		};

	const std::vector<float> before = read();
	const size_t steps = document.GetHistory().GetUndoCount();

	GizmoInput input;
	input.point = *point;
	input.isPressed = true;
	input.isDown = true;
	m_application.UseMouse(input, false);

	input.isPressed = false;
	input.point = { point->x + 40.0f, point->y - 40.0f };
	m_application.UseMouse(input, false);

	input.point = { point->x + 60.0f, point->y - 60.0f };
	m_application.UseMouse(input, false);

	input.isDown = false;
	m_application.UseMouse(input, false);

	Expect(read() != before, "the drag changed the transform");
	Expect(document.GetHistory().GetUndoCount() == steps + 1, "the drag is one step");
}

void EditorCheck::MakeMarks()
{
	EditorDocument& document = *m_application.m_document;

	const std::pair<const char*, DirectX::XMFLOAT3> objects[] = { { "Camera", { -3.0f, 0.0f, 0.0f } }, { "Spot light", { -1.0f, 0.0f, 3.0f } },
		{ "Sound", { 1.0f, 0.0f, -2.5f } }, { "Reverb volume", { 5.0f, 0.0f, 3.0f } }, { "Decal", { -0.8f, 0.0f, -2.0f } },
		{ "Particle effect", { 3.0f, 0.0f, 3.0f } }, { "Water", { 3.0f, 0.0f, -3.0f } } };

	for (const auto& [name, point] : objects)
		Expect(EditorObjects::Create(document, name, point), std::format("created a {}", name));

	document.ClearSelection();
	m_application.m_showsAllShapes = true;
}

void EditorCheck::MakeScene()
{
	EditorDocument& document = *m_application.m_document;
	Scene& scene = m_application.scene;
	Graphics& graphics = m_application.graphics;

	document.New();

	scene.AddMaterial("editorCheckFloor", Material::CreateColored(graphics, { 0.35f, 0.36f, 0.38f }, 0.8f, 0.0f));
	scene.AddMaterial("editorCheckCube", Material::CreateColored(graphics, { 0.55f, 0.12f, 0.08f }, 0.6f, 0.0f));

	EntityFactory::CreateCube(graphics, scene, "editorCheckFloor", { 14.0f, 0.4f, 14.0f }, { 0.0f, -0.2f, 0.0f }, EntityFactory::noRotation, "Floor");
	EntityFactory::CreateCube(graphics, scene, "editorCheckCube", { 1.2f, 1.2f, 1.2f }, { -2.4f, 0.6f, 0.0f }, EntityFactory::noRotation, "Cube");

	const Entity helmet = scene.AddModelFromFile(graphics, modelPath, 1.0f);
	scene.GetRegistry().Get<TransformComponent>(helmet).SetPosition({ 0.3f, 1.1f, -1.0f });

	EntityFactory::CreatePointLight(graphics, scene, { -1.0f, 2.6f, -2.0f }, { 1.0f, 0.55f, 0.25f });

	// a ring painted on the floor
	{
		DecalImage image;
		image.width = 64;
		image.height = 64;

		for (int y = 0; y < 64; y++)
			for (int x = 0; x < 64; x++)
			{
				const float distance = std::hypot(x - 31.5f, y - 31.5f);
				image.pixels.push_back(distance > 20.0f && distance < 30.0f ? 0xFF20D0F0u : 0x00000000u);
			}

		DecalMaterial material;
		material.albedo = std::make_shared<const DecalImage>(std::move(image));

		const Entity decal = scene.CreateEntity("Decal");
		TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(decal);
		transform.SetPosition({ 2.4f, 0.0f, 0.0f });
		transform.SetEulerRotation({ DirectX::XM_PIDIV2, 0.0f, 0.0f });
		transform.SetScale({ 2.4f, 2.4f, 1.0f });
		scene.GetRegistry().Add<DecalComponent>(decal).material = std::make_shared<const DecalMaterial>(std::move(material));
	}

	// through a file, as a scene of a game comes
	Expect(document.SaveAs(m_folder / "test.scene"), "saved the scene of the check");
	Expect(document.Open(m_folder / "test.scene"), "opened it again");
}

void EditorCheck::Edit()
{
	EditorDocument& document = *m_application.m_document;
	const Registry& registry = m_application.scene.GetRegistry();

	m_saved = Save("before.scene");

	std::vector<std::uint64_t> roots;

	for (const Entity entity : m_application.scene.GetRootEntities())
		if (document.IsListed(entity))
			roots.push_back(registry.Get<IdComponent>(entity).id);

	Print(std::format("{} roots, {} issues so far", roots.size(), document.GetIssues().size()));

	if (roots.empty())
		return;

	const size_t issues = document.GetIssues().size();
	size_t steps = 0;

	const auto count = [&](bool isDone, const char* what)
		{
			if (isDone)
				steps++;
			else
				Print(std::format("not done: {}", what));
		};

	count(document.Rename(roots.front(), "Renamed by the check"), "rename");

	// without a body, which could not get a parent
	std::optional<std::uint64_t> child;

	for (size_t i = 1; i < roots.size() && !child; i++)
		if (!registry.Has<PhysicsComponent>(document.Find(roots[i])))
			child = roots[i];

	if (child)
		count(document.Reparent({ *child }, roots.front()), "reparent");

	for (const std::uint64_t id : roots)
	{
		document.Select(id);
		count(document.SetChannels("Transform", "position", { 0.5f, 1.5f, 0.25f }, 0b010), "move");

		const Entity entity = document.Find(id);

		if (registry.Has<PointLightComponent>(entity))
		{
			count(document.SetField("PointLight", "color", DynamicValue::Make(DirectX::XMFLOAT3{ 0.2f, 1.0f, 0.3f })), "color of a light");
			break;
		}
	}

	document.Select(roots.back());
	count(document.AddComponent("NavigationAgent"), "add a component");
	count(document.RemoveComponent("NavigationAgent"), "remove it");
	count(document.AddComponent("NavigationAgent"), "add it again");

	// what the inspector shows of several at once
	document.SetSelection(roots);
	Expect(!InspectSelection(document).empty(), "the selection has fields to show");

	Expect(document.IsModified(), std::format("{} steps were done and the scene counts as changed", steps));

	const std::vector<std::byte> edited = Save("edited.scene");
	Expect(edited != m_saved, "the edits are in the file");

	while (document.Undo())
	{}

	Expect(Save("undone.scene") == m_saved, "the scene saves the same bytes after undo");

	while (document.Redo())
	{}

	Expect(Save("redone.scene") == edited, "redo gives the edited bytes again");

	while (document.Undo())
	{}

	Expect(document.GetIssues().size() == issues, "the edits had no issues");

	for (size_t i = issues; i < document.GetIssues().size(); i++)
		Print("issue: " + document.GetIssues()[i]);
}

void EditorCheck::CompareBytes()
{
	Expect(Save("undone-again.scene") == m_saved, "the scene saves the same bytes after all was undone");
}

void EditorCheck::TakePicture(const char* name)
{
	m_application.graphics.RequestScreenshot(m_pictures / name);
}

void EditorCheck::Delete()
{
	EditorDocument& document = *m_application.m_document;
	const Registry& registry = m_application.scene.GetRegistry();

	// one of each kind which is there: a model, a basic shape, a light and a decal
	std::optional<std::uint64_t> model, primitive, light, decal;

	registry.ForEach<IdComponent>([&](Entity entity, const IdComponent& id)
		{
			if (!document.IsListed(entity))
				return;

			const bool isRoot = registry.Get<HierarchyComponent>(entity).parent.IsNull();

			if (isRoot && registry.Has<ModelComponent>(entity))
				model = id.id;
			else if (const MeshSourceComponent* source = registry.TryGet<MeshSourceComponent>(entity); source != nullptr
				&& !source->meshes.empty() && source->meshes.front().type == MeshSourceType::Primitive && !registry.Has<ModelComponent>(entity))
				primitive = id.id; // the oldest one comes last
			else if (registry.Has<PointLightComponent>(entity) || registry.Has<SpotLightComponent>(entity))
				light = id.id;
			else if (registry.Has<DecalComponent>(entity))
				decal = id.id;
		});

	// the floor stays, so that the rest has something to stand on
	if (primitive && !m_hasScene)
		registry.ForEach<IdComponent>([&](Entity entity, const IdComponent& id)
			{
				if (document.IsListed(entity) && m_application.scene.GetDisplayName(entity) == "Cube")
					primitive = id.id;
			});

	std::vector<std::uint64_t> ids;

	for (const std::optional<std::uint64_t>& id : { model, primitive, light, decal })
		if (id)
			ids.push_back(*id);

	Print(std::format("deleting: model {}, primitive {}, light {}, decal {}", model.has_value(), primitive.has_value(), light.has_value(), decal.has_value()));

	document.SetSelection(ids);

	for (const std::string& loss : document.DescribeDeleteLosses())
		Print("lost by the delete: " + loss);

	Expect(!ids.empty() && document.Delete(), std::format("deleted {} entities", ids.size()));
}

void EditorCheck::ComparePictures()
{
	size_t lit = 0;
	const std::optional<size_t> restored = CountPictureDifferences(m_pictures / "before.png", m_pictures / "restored.png", &lit);
	const std::optional<size_t> deleted = CountPictureDifferences(m_pictures / "before.png", m_pictures / "deleted.png");

	Expect(lit > 1000, std::format("the picture is not black, {} lit pixels", lit));
	Expect(deleted && *deleted > 0, std::format("the delete changed {} pixels", deleted.value_or(0)));
	Expect(restored && *restored == 0, std::format("after the undo {} pixels differ from before", restored.value_or(SIZE_MAX)));
}

void EditorCheck::ShowInterface()
{
	EditorDocument& document = *m_application.m_document;
	const Registry& registry = m_application.scene.GetRegistry();

	m_application.graphics.GetRenderer().GetImguiLayer().ToggleVisibility(true);

	// a light if there is one, else the last root
	std::optional<std::uint64_t> selected;

	for (const Entity entity : m_application.scene.GetRootEntities())
		if (document.IsListed(entity) && !selected.has_value())
		{
			if (registry.Has<PointLightComponent>(entity))
				selected = registry.Get<IdComponent>(entity).id;
		}

	if (selected)
	{
		document.Select(*selected);
		m_application.m_treePanel.ScrollTo(document, *selected);
	}
}
