// materials, assets and imports of the editor, without ImGui and GPU
#include "EditorTestTools.h"

#include "EditorAssets.h"
#include "EditorMaterials.h"

#include "Assets/AssetLibrary.h"
#include "Scene/ComponentAccess.h"
#include "Scene/Material.h"
#include "Scene/MeshGeometry.h"
#include "Scene/ScenePicking.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/PrefabComponent.h"
#include "System/ContentPaths.h"

#include <DirectXTex.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <thread>

namespace
{
	using DirectX::XMFLOAT3;
	using EditorTest::World;
	using Materials = std::vector<std::string>;

	const std::string brick = "Assets/Images/brickwall.jpg";

	// an entity with a box for each material, side by side along X
	std::uint64_t MakeDressed(World& world, const std::string& name, const Materials& materials, XMFLOAT3 position = {})
	{
		const std::uint64_t id = world.Create(name, position);

		world.Frame([&]()
			{
				const Entity entity = world.Find(id);
				world.GetRegistry().Add<MaterialComponent>(entity).materials = materials;

				MeshSourceComponent& sources = world.GetRegistry().Add<MeshSourceComponent>(entity);

				for (size_t i = 0; i < materials.size(); i++)
				{
					// a small square which looks at -Z, the second one moved to the side
					const float x = static_cast<float>(i) * 2.0f;
					MeshGeometryDescription data;

					for (const XMFLOAT3 corner : { XMFLOAT3(x - 0.5f, -0.5f, 0.0f), XMFLOAT3(x - 0.5f, 0.5f, 0.0f), XMFLOAT3(x + 0.5f, 0.5f, 0.0f), XMFLOAT3(x + 0.5f, -0.5f, 0.0f) })
					{
						MeshVertex vertex;
						vertex.position = corner;
						vertex.normal = { 0.0f, 0.0f, -1.0f };
						data.vertices.push_back(vertex);
					}

					data.indices = { 0, 1, 2, 0, 2, 3 };

					MeshSource source;
					source.type = MeshSourceType::Generated;
					source.geometry = MeshGeometry::Create(std::move(data));
					sources.meshes.push_back(source);
				}
			});

		return id;
	}

	Materials Of(World& world, std::uint64_t id)
	{
		return world.GetRegistry().Get<MaterialComponent>(world.Find(id)).materials;
	}

	template<class T>
	T Get(World& world, const std::string& material, const char* path)
	{
		return *MaterialAccess::Get(world.app.scene, material, path)->Get<T>();
	}

	std::vector<std::string> Names(World& world)
	{
		std::vector<std::string> names;

		for (const MaterialAccess::Info& info : MaterialAccess::GetMaterials(world.app.scene))
			names.push_back(info.name);

		return names;
	}

	// a camera at -5 which looks along +Z
	ScreenView MakeView()
	{
		ScreenView view;
		view.size = { 800.0f, 600.0f };
		DirectX::XMStoreFloat4x4(&view.view, DirectX::XMMatrixTranslation(0.0f, 0.0f, 5.0f));
		DirectX::XMStoreFloat4x4(&view.projection, DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PIDIV2, 800.0f / 600.0f, 0.1f, 100.0f));

		return view;
	}

	AssetInfo Info(std::uint64_t id, const std::string& path, AssetType type, AssetSettings settings = {})
	{
		AssetInfo info;
		info.id = AssetId(id);
		info.path = path;
		info.type = type;
		info.settings = std::move(settings);

		return info;
	}

	std::vector<std::string> Run(EditorImport& import)
	{
		std::vector<std::string> lines;

		for (int i = 0; i < 2000 && import.IsRunning(); i++)
		{
			for (std::string& line : import.Poll())
				lines.push_back(std::move(line));

			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}

		return lines;
	}

	std::filesystem::path GetProgramFolder()
	{
		std::wstring path(32768, L'\0');
		path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));

		return std::filesystem::path(path).parent_path();
	}
}

TEST_SUITE("EditorAssets")
{
	TEST_CASE("Materials are made, changed and renamed with undo to the same bytes")
	{
		World world;
		const std::string before = world.Save();

		std::string added;
		std::string copy;

		world.Frame([&]() { added = EditorMaterials::Add(*world.document); });
		CHECK(added == "Material");

		world.Frame([&]() { copy = EditorMaterials::Duplicate(*world.document, added); });
		CHECK(copy == "Material copy");

		const size_t steps = world.document->GetHistory().GetUndoCount();

		// a drag is one step
		for (const float roughness : { 0.2f, 0.4f, 0.9f })
			world.Frame([&]() { CHECK(EditorMaterials::Set(*world.document, added, "metalness.roughness", DynamicValue::Make(roughness), 7)); });

		CHECK(world.document->GetHistory().GetUndoCount() == steps + 1);
		CHECK(Get<float>(world, added, "metalness.roughness") == 0.9f);

		// what is refused makes no step
		world.Frame([&]() { CHECK_FALSE(EditorMaterials::Set(*world.document, added, "general.opacity", DynamicValue::Make(5.0f))); });
		CHECK(world.document->GetHistory().GetUndoCount() == steps + 1);
		CHECK(world.document->GetIssues().size() == 1);

		world.Frame([&]() { CHECK(EditorMaterials::Rename(*world.document, copy, "stone")); });
		CHECK((Names(world) == Materials{ "Material", "stone" }));

		const std::string changed = world.Save();

		world.Frame([&]() { while (world.document->Undo()) {} });
		CHECK(Names(world).empty());
		CHECK(world.Save() == before);

		world.Frame([&]() { while (world.document->Redo()) {} });
		CHECK(world.Save() == changed);
	}

	TEST_CASE("A used material goes with a replacement and comes back to its users")
	{
		World world;
		world.Frame([&]() { EditorMaterials::Add(*world.document); EditorMaterials::Add(*world.document); });

		const std::uint64_t first = MakeDressed(world, "first", { "Material", "Material 2" });
		const std::uint64_t second = MakeDressed(world, "second", { "Material 2" });
		const std::string before = world.Save();

		world.Frame([&]() { CHECK_FALSE(EditorMaterials::Remove(*world.document, "Material 2")); });
		CHECK(Names(world).size() == 2);

		world.Frame([&]() { CHECK(EditorMaterials::Remove(*world.document, "Material 2", "Material")); });
		CHECK((Of(world, first) == Materials{ "Material", "Material" }));
		CHECK((Of(world, second) == Materials{ "Material" }));
		CHECK((EditorMaterials::GetUserIds(*world.document, "Material") == std::vector<std::uint64_t>{ first, second }));

		world.Frame([&]() { CHECK(world.document->Undo()); });
		CHECK((Of(world, first) == Materials{ "Material", "Material 2" }));
		CHECK((Of(world, second) == Materials{ "Material 2" }));
		CHECK(world.Save() == before);

		world.Frame([&]() { CHECK(world.document->Redo()); });
		CHECK((Names(world) == Materials{ "Material" }));
	}

	TEST_CASE("Materials are given to one mesh or to all, and textures make or change one")
	{
		World world;
		world.Frame([&]() { EditorMaterials::Add(*world.document); EditorMaterials::Add(*world.document); });

		const std::uint64_t first = MakeDressed(world, "first", { "Material", "Material" });
		const std::uint64_t second = MakeDressed(world, "second", { "Material" });

		world.Frame([&]() { CHECK(EditorMaterials::Assign(*world.document, { first, second }, 1, "Material 2")); });
		CHECK((Of(world, first) == Materials{ "Material", "Material 2" }));
		CHECK((Of(world, second) == Materials{ "Material" }));

		world.Frame([&]() { CHECK(EditorMaterials::Assign(*world.document, { first, second }, std::nullopt, "Material 2")); });
		CHECK((Of(world, second) == Materials{ "Material 2" }));

		const std::string before = world.Save();

		// shared with the first one, so a new one is made
		world.Frame([&]() { CHECK(EditorMaterials::ApplyTexture(*world.document, { second }, 0, brick)); });
		CHECK((Of(world, second) == Materials{ "brickwall" }));
		CHECK(Get<std::string>(world, "brickwall", "color.albedoMap") == brick);

		// now its own, whose map is set
		const size_t count = Names(world).size();
		world.Frame([&]() { CHECK(EditorMaterials::ApplyTexture(*world.document, { second }, 0, "Assets/Images/brickwall_normal.jpg")); });
		CHECK(Names(world).size() == count);
		CHECK(Get<std::string>(world, "brickwall", "color.albedoMap") == "Assets/Images/brickwall_normal.jpg");

		world.Frame([&]() { world.document->Undo(); world.document->Undo(); });
		CHECK((Of(world, second) == Materials{ "Material 2" }));
		CHECK(world.Save() == before);
	}

	TEST_CASE("Materials of skinned meshes only go where they fit")
	{
		World world;
		world.Frame([&]()
			{
				EditorMaterials::Add(*world.document);
				world.app.scene.AddMaterialData("skin", Material::DescribeColored({ 1.0f, 1.0f, 1.0f }, 0.5f, 0.0f));
			});

		MaterialData skin = *world.app.scene.FindMaterialData("skin");
		skin.isSkinned = true;
		skin.properties.roughness = 0.25f;
		world.app.scene.AddMaterialData("skinned", skin);

		const std::uint64_t first = MakeDressed(world, "first", { "skinned" });
		const std::uint64_t second = MakeDressed(world, "second", { "skinned" });
		const std::uint64_t plain = MakeDressed(world, "plain", { "Material" });

		world.Frame([&]() { CHECK_FALSE(EditorMaterials::Assign(*world.document, { first }, 0, "Material")); });
		CHECK((Of(world, first) == Materials{ "skinned" }));
		CHECK(world.document->GetIssues().size() == 1);

		// those which it fits get it, the others keep theirs
		world.Frame([&]() { CHECK(EditorMaterials::Assign(*world.document, { first, plain }, std::nullopt, "skin")); });
		CHECK((Of(world, first) == Materials{ "skinned" }));
		CHECK((Of(world, plain) == Materials{ "skin" }));

		// a texture makes one of each kind, the skinned one as a copy of what is there
		world.Frame([&]() { CHECK(EditorMaterials::ApplyTexture(*world.document, { first, plain }, std::nullopt, brick)); });

		const std::string made = Of(world, first).front();
		CHECK(made != "skinned");
		CHECK(Of(world, plain).front() != made);
		CHECK(world.app.scene.FindMaterialData(made)->isSkinned);
		CHECK(world.app.scene.FindMaterialData(made)->properties.roughness == 0.25f);
		CHECK_FALSE(world.app.scene.FindMaterialData(Of(world, plain).front())->isSkinned);
		CHECK((Of(world, second) == Materials{ "skinned" }));
	}

	TEST_CASE("Where an instance of a prefab comes from can't be edited")
	{
		World world;
		const std::uint64_t id = world.Create("instance");
		world.Frame([&]() { world.GetRegistry().Add<PrefabComponent>(world.Find(id)).prefab.path = "Assets/Prefabs/a.prefab"; });

		const std::vector<ComponentAccess::Component> components = ComponentAccess::GetComponents(world.app.scene, world.Find(id));
		const auto origin = std::ranges::find(components, "PrefabComponent", &ComponentAccess::Component::name);

		REQUIRE(origin != components.end());
		CHECK_FALSE(origin->isEditable);
		CHECK_FALSE(origin->isRemovable);
	}

	TEST_CASE("A drop on the view gives the material to the mesh under the point, one on the tree to all")
	{
		World world;
		world.Frame([&]() { EditorMaterials::Add(*world.document); EditorMaterials::Add(*world.document); });

		const std::uint64_t id = MakeDressed(world, "boxes", { "Material", "Material" });
		ScenePicker picker;
		const ScreenView view = MakeView();

		// the second square is two to the side, at depth 5 with 90 degrees from top to bottom
		const DirectX::XMFLOAT2 point = { 400.0f + 2.0f / 5.0f * 300.0f, 300.0f };
		const EditorAssets::Payload payload = EditorAssets::MakeMaterialPayload("Material 2");

		const std::vector<PickHit> hits = picker.Pick(world.app.scene, view, point);
		REQUIRE_FALSE(hits.empty());
		CHECK(hits.front().mesh == 1);

		world.Frame([&]() { CHECK(EditorAssets::DropOnView(*world.document, picker, view, point, payload, {})); });
		CHECK((Of(world, id) == Materials{ "Material", "Material 2" }));

		world.Frame([&]() { CHECK_FALSE(EditorAssets::DropOnView(*world.document, picker, view, { 5.0f, 5.0f }, payload, {})); });

		world.Frame([&]() { CHECK(EditorAssets::DropOnEntity(*world.document, id, payload)); });
		CHECK((Of(world, id) == Materials{ "Material 2", "Material 2" }));

		// a model is made by the program
		std::string made;
		world.Frame([&]()
			{
				CHECK(EditorAssets::DropOnView(*world.document, picker, view, point, EditorAssets::MakeAssetPayload("Assets/a.gltf", AssetType::Model),
					[&](const std::string& entry, DirectX::XMFLOAT2, std::string asset) { made = entry + " " + asset; }));
			});
		CHECK(made == "Model Assets/a.gltf");
	}

	TEST_CASE("A dropped sound makes a source which plays the clip")
	{
		World world;
		const std::string clip = "Assets/Audio/Clap.wav";

		world.Frame([&]() { CHECK(EditorAssets::CreateSound(*world.document, { 1.0f, 2.0f, 3.0f }, clip)); });

		REQUIRE(world.document->GetSelectedEntities().size() == 1);
		CHECK(world.document->GetIssues().empty());

		const std::vector<std::uint64_t> users = EditorAssets::FindUsers(*world.document, "assets/audio/clap.wav", AssetType::Audio, {});
		CHECK(users == world.document->GetSelection());

		world.Frame([&]() { CHECK(world.document->Undo()); });
		CHECK(EditorAssets::FindUsers(*world.document, clip, AssetType::Audio, {}).empty());
	}

	TEST_CASE("Assets are listed by folder, with one entry for a file of several settings")
	{
		const std::vector<AssetInfo> assets = { Info(1, "Assets/Images/b.png", AssetType::Texture),
			Info(2, "Assets/Images/a.png", AssetType::Texture), Info(3, "Assets/Images/a.png", AssetType::Texture, { { "usage", "data" } }),
			Info(4, "Assets/Audio/c.wav", AssetType::Audio) };

		const std::vector<EditorAssets::Folder> all = EditorAssets::Group(assets, "", std::nullopt);
		REQUIRE(all.size() == 2);
		CHECK(all[0].path == "Assets/Audio");
		REQUIRE(all[1].entries.size() == 2);
		CHECK(all[1].entries[0].path == "Assets/Images/a.png");
		CHECK(all[1].entries[0].variants.size() == 2);

		CHECK(EditorAssets::Group(assets, "B.PNG", std::nullopt).size() == 1);
		CHECK(EditorAssets::Group(assets, "", AssetType::Audio).size() == 1);
		CHECK(EditorAssets::Group(assets, "a.png", AssetType::Audio).empty());

		CHECK(EditorMaterials::GetMapSettings("color.albedoMap").empty());
		CHECK((EditorMaterials::GetMapSettings("normal.map") == AssetSettings{ { "usage", "data" } }));
		CHECK(EditorMaterials::GetLabel("Assets/Models/Duck.gltf@duck#skinned") == "Duck / duck");
		CHECK(EditorMaterials::GetFieldLabel("color.albedoMap", "albedoMap") == "Color map");
		CHECK(EditorMaterials::GetFieldLabel("shader.parameters.speed", "speed") == "speed");
	}

	TEST_CASE("A texture is used by the objects whose materials name it")
	{
		World world;
		world.Frame([&]() { EditorMaterials::Add(*world.document); });

		const std::uint64_t id = MakeDressed(world, "wall", { "Material" });
		world.Frame([&]() { EditorMaterials::Set(*world.document, "Material", "color.albedoMap", DynamicValue::Make(brick)); });

		CHECK((EditorAssets::FindUsers(*world.document, brick, AssetType::Texture, {}) == std::vector<std::uint64_t>{ id }));
		CHECK(EditorAssets::FindUsers(*world.document, "Assets/Images/other.png", AssetType::Texture, {}).empty());
	}

	TEST_CASE("A small picture is made of a compressed texture")
	{
		DirectX::ScratchImage image;
		REQUIRE(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 256, 128, 1, 1)));

		for (size_t i = 0; i < image.GetPixelsSize(); i += 4)
		{
			image.GetPixels()[i] = 200;
			image.GetPixels()[i + 1] = 100;
			image.GetPixels()[i + 2] = 50;
			image.GetPixels()[i + 3] = 10;
		}

		DirectX::ScratchImage compressed;
		REQUIRE(SUCCEEDED(DirectX::Compress(image.GetImages(), 1, image.GetMetadata(), DXGI_FORMAT_BC3_UNORM_SRGB,
			DirectX::TEX_COMPRESS_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, compressed)));

		DirectX::Blob blob;
		REQUIRE(SUCCEEDED(DirectX::SaveToDDSMemory(compressed.GetImages(), compressed.GetImageCount(), compressed.GetMetadata(),
			DirectX::DDS_FLAGS_NONE, blob)));

		TextureContent texture;
		const std::byte* bytes = static_cast<const std::byte*>(static_cast<const void*>(blob.GetBufferPointer()));
		texture.dds.assign(bytes, bytes + blob.GetBufferSize());

		const EditorAssets::Picture picture = EditorAssets::MakePicture(texture, 64);

		CHECK(picture.width == 64);
		CHECK(picture.height == 32);
		REQUIRE(picture.pixels.size() == 64 * 32 * 4);
		CHECK(std::abs(picture.pixels[0] - 200) <= 8);
		CHECK(std::abs(picture.pixels[1] - 100) <= 8);
		CHECK(picture.pixels[3] == 255);

		CHECK(EditorAssets::MakePicture(TextureContent{}, 64).pixels.empty());
	}

	TEST_CASE("Arguments are quoted as programs read them")
	{
		CHECK((MakeCommandLine({ "a.exe", { L"add", L"x y", L"z\\", L"q\"r", L"" } }) == L"a.exe add \"x y\" z\\ \"q\\\"r\" \"\""));
		CHECK((MakeCommandLine({ "C:\\a b\\c.exe", { L"d e\\" } }) == L"\"C:\\a b\\c.exe\" \"d e\\\\\""));
	}

	TEST_CASE("New files of a project are found, imported and taken without a restart")
	{
		EditorTest::Folder project;
		const std::filesystem::path content = project.path / "Build" / "Content";

		project.Write("Assets/My Sounds/beep.wav", "");

		// one second of silence
		{
			std::string wave("RIFF\x24\x08\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\x40\x1f\0\0\x80\x3e\0\0\x02\0\x10\0data\0\x08\0\0", 44);
			wave.append(2048, '\0');
			project.Write("Assets/My Sounds/beep.wav", wave);
		}

		project.Write("Assets/notes.txt", "not an asset");

		const Materials files = EditorAssets::FindNewFiles(project.path);
		CHECK((files == Materials{ "Assets/My Sounds/beep.wav" }));

		EditorImport import;
		import.Start(EditorAssets::MakeImport(GetProgramFolder() / "AssetImporter.exe", project.path, content, files));

		const std::vector<std::string> lines = Run(import);
		CHECK_FALSE(import.IsRunning());
		CHECK_FALSE(import.HasFailed());
		CHECK(std::ranges::any_of(lines, [](const std::string& line) { return line.find("1 imported") != std::string::npos; }));
		CHECK(EditorAssets::FindNewFiles(project.path).empty());

		// the library of the program is opened again, what referred to the old one still can
		const std::string previous = ContentPaths::GetContentFolder();
		const AssetLibrary& old = AssetLibrary::GetShared();

		const std::u8string folder = content.u8string();
		ContentPaths::SetContentFolder(std::string(folder.begin(), folder.end()));
		AssetLibrary::ReopenShared();

		CHECK(AssetLibrary::GetShared().Find("Assets/My Sounds/beep.wav", AssetType::Audio).IsValid());
		CHECK_FALSE(old.Find("Assets/My Sounds/beep.wav", AssetType::Audio).IsValid());

		ContentPaths::SetContentFolder(previous);
		AssetLibrary::ReopenShared();

		// a program which fails or isn't there is told
		import.Start({ { GetProgramFolder() / "AssetImporter.exe", { L"add", L"missing.png", L"--root", project.path.wstring() } } });
		CHECK_FALSE(Run(import).empty());
		CHECK(import.HasFailed());

		import.Start({ { GetProgramFolder() / "NoSuchProgram.exe", {} } });
		CHECK_FALSE(Run(import).empty());
		CHECK(import.HasFailed());
	}

	TEST_CASE("An object is written as a prefab into the project")
	{
		World world;
		EditorTest::Folder project;
		const std::uint64_t id = world.Create("Post: 1");

		std::string first;
		std::string second;
		world.Frame([&]() { first = EditorAssets::WritePrefab(*world.document, world.Find(id), project.path); });
		world.Frame([&]() { second = EditorAssets::WritePrefab(*world.document, world.Find(id), project.path); });

		CHECK(first == "Assets/Prefabs/Post_ 1.prefab");
		CHECK(second == "Assets/Prefabs/Post_ 1 2.prefab");
		CHECK(std::filesystem::file_size(project.path / first) > 0);
		CHECK(world.document->GetIssues().empty());
	}
}
