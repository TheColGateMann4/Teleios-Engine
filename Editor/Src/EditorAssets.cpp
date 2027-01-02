#include "EditorAssets.h"

#include "EditorMaterials.h"
#include "EditorViewport.h"

#include "Assets/AssetList.h"
#include "Scene/ComponentAccess.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneObjects.h"
#include "Scene/ScenePicking.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/NameComponent.h"
#include "Scene/Components/PrefabComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <DirectXTex.h>

#include <algorithm>
#include <format>
#include <map>
#include <set>
#include <unordered_set>

namespace
{
	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.generic_u8string();

		return std::string(text.begin(), text.end());
	}

	std::filesystem::path FromText(std::string_view text)
	{
		return std::filesystem::path(std::u8string(text.begin(), text.end()));
	}

	bool Contains(std::string_view text, std::string_view part)
	{
		return GetAssetPathKey(text).find(GetAssetPathKey(part)) != std::string::npos;
	}

	bool Names(const DynamicValue& value, const std::string& key, const std::unordered_set<std::uint64_t>& ids)
	{
		if (value.kind == ValueKind::String && !value.text.empty() && GetAssetPathKey(value.text) == key)
			return true;

		// references to assets and asset paths are objects with an id
		if (const DynamicValue* id = value.object.Find("id"); id != nullptr && ids.contains(id->integer))
			return true;

		return std::ranges::any_of(value.elements, [&](const DynamicValue& element) { return Names(element, key, ids); });
	}

	Entity MakeEntity(EditorContext& context, const char* name, DirectX::XMFLOAT3 position, std::string asset)
	{
		SceneObjects::Options options;
		options.position = position;
		options.asset = std::move(asset);

		SceneObjects::Result result = SceneObjects::Create(context.scene, name, context.load, options);
		context.issues.insert(context.issues.end(), result.issues.begin(), result.issues.end());

		return result.root;
	}

	std::wstring Wide(std::string_view text)
	{
		return FromText(text).wstring();
	}
}

std::vector<EditorAssets::Folder> EditorAssets::Group(std::span<const AssetInfo> assets, std::string_view search, std::optional<AssetType> type)
{
	std::map<std::string, std::map<std::pair<std::string, AssetType>, Entry>> folders;

	for (const AssetInfo& asset : assets)
	{
		if ((type && asset.type != *type) || (!search.empty() && !Contains(asset.path, search)))
			continue;

		const std::string path = NormalizeAssetPath(asset.path);
		const size_t slash = path.find_last_of('/');
		const std::string folder = slash == std::string::npos ? std::string() : path.substr(0, slash);

		Entry& entry = folders[folder][{ GetAssetPathKey(path), asset.type }];
		entry.path = path;
		entry.type = asset.type;
		entry.variants.push_back(&asset);
	}

	std::vector<Folder> result;

	for (auto& [path, entries] : folders)
	{
		Folder& folder = result.emplace_back();
		folder.path = path;

		for (auto& [key, entry] : entries)
			folder.entries.push_back(std::move(entry));
	}

	return result;
}

std::vector<std::uint64_t> EditorAssets::FindUsers(const EditorDocument& document, std::string_view path, AssetType type,
	std::span<const AssetInfo> assets)
{
	const Scene& scene = document.GetScene();
	const Registry& registry = scene.GetRegistry();
	const std::string key = GetAssetPathKey(path);

	std::unordered_set<std::uint64_t> ids;

	for (const AssetInfo& asset : assets)
		if (asset.type == type && GetAssetPathKey(asset.path) == key)
			ids.insert(asset.id.GetValue());

	std::set<std::uint64_t> users;

	// textures are mostly named by materials
	if (type == AssetType::Texture)
		for (const MaterialAccess::Info& material : MaterialAccess::GetMaterials(scene))
		{
			const std::optional<MaterialData> data = scene.FindMaterialData(material.name);

			if (!data)
				continue;

			const MaterialProperties::MaterialProperties& properties = data->properties;
			bool isNamed = false;

			for (const std::string* map : { &properties.albedoMapPath, &properties.normalMapPath, &properties.specularMetalnessMapPath,
				&properties.glosinessRoughnessMapPath, &properties.ambientMapPath })
				isNamed = isNamed || (!map->empty() && GetAssetPathKey(data->filePath + *map) == key);

			for (const MaterialProperties::SurfaceTexturePath& texture : properties.surface.textures)
				isNamed = isNamed || GetAssetPathKey(texture.path) == key;

			if (isNamed)
				for (const std::uint64_t id : EditorMaterials::GetUserIds(document, material.name))
					users.insert(id);
		}

	registry.ForEach<IdComponent>([&](Entity entity, const IdComponent& id)
		{
			if (!document.IsListed(entity) || users.contains(id.id))
				return;

			bool isNamed = false;

			if (const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity); sources != nullptr && type == AssetType::Model)
				isNamed = std::ranges::any_of(sources->meshes, [&](const MeshSource& source)
					{
						return source.type == MeshSourceType::ModelMesh && GetAssetPathKey(source.path) == key;
					});

			if (const PrefabComponent* prefab = registry.TryGet<PrefabComponent>(entity); prefab != nullptr && type == AssetType::Prefab)
				isNamed = GetAssetPathKey(prefab->prefab.path) == key || ids.contains(prefab->prefab.id);

			// what components hold: clips, textures of decals, and what games name
			if (!isNamed && type != AssetType::Prefab)
				for (const ComponentAccess::Component& component : ComponentAccess::GetComponents(scene, entity))
				{
					if (!component.isEditable || component.name == "MaterialList")
						continue;

					for (const ComponentAccess::Field& field : ComponentAccess::GetFields(scene, entity, component.name))
						if (Names(field.value, key, ids))
						{
							isNamed = true;
							break;
						}

					if (isNamed)
						break;
				}

			if (isNamed)
				users.insert(id.id);
		});

	return { users.begin(), users.end() };
}

EditorAssets::Payload EditorAssets::MakeMaterialPayload(std::string_view name)
{
	Payload payload;
	payload.isMaterial = true;
	name.copy(payload.name, sizeof(payload.name) - 1);

	return payload;
}

EditorAssets::Payload EditorAssets::MakeAssetPayload(std::string_view path, AssetType type)
{
	Payload payload = MakeMaterialPayload(path);
	payload.isMaterial = false;
	payload.type = type;

	return payload;
}

bool EditorAssets::DropOnView(EditorDocument& document, ScenePicker& picker, const ScreenView& view, DirectX::XMFLOAT2 point,
	const Payload& payload, const Create& create)
{
	// the camera has no matrices before the first update of the scene
	if (view.projection._11 == 0.0f)
		return false;

	const auto isPickable = [&document](Entity entity) { return document.IsListed(entity); };

	if (payload.isMaterial || payload.type == AssetType::Texture)
	{
		PickOptions options;
		options.markerRadius = 0.0f;
		options.isPickable = isPickable;

		const std::vector<PickHit> hits = picker.Pick(document.GetScene(), view, point, options);

		if (hits.empty())
			return false;

		const std::vector<std::uint64_t> ids = { document.GetScene().GetRegistry().Get<IdComponent>(hits.front().entity).id };

		return payload.isMaterial ? EditorMaterials::Assign(document, ids, hits.front().mesh, payload.name)
			: EditorMaterials::ApplyTexture(document, ids, hits.front().mesh, payload.name);
	}

	if (payload.type == AssetType::Model || payload.type == AssetType::Prefab)
	{
		create(payload.type == AssetType::Model ? "Model" : "Prefab", point, payload.name);

		return true;
	}

	if (payload.type == AssetType::Audio)
	{
		DirectX::XMFLOAT3 position = FindSurface(picker, document.GetScene(), view, point, isPickable);
		position.y += 1.0f;

		return CreateSound(document, position, payload.name);
	}

	return false;
}

bool EditorAssets::DropOnEntity(EditorDocument& document, std::uint64_t id, const Payload& payload)
{
	if (!payload.isMaterial && payload.type != AssetType::Texture)
		return false;

	const Entity entity = document.Find(id);

	if (entity.IsNull())
		return false;

	const std::vector<std::uint64_t> ids = EditorMaterials::GetDressed(document, entity);

	if (ids.empty())
		return false;

	return payload.isMaterial ? EditorMaterials::Assign(document, ids, std::nullopt, payload.name)
		: EditorMaterials::ApplyTexture(document, ids, std::nullopt, payload.name);
}

bool EditorAssets::CreateSound(EditorDocument& document, DirectX::XMFLOAT3 position, const std::string& clip)
{
	return document.Create([position, clip](EditorContext& context)
		{
			const Entity sound = MakeEntity(context, "Sound", position, {});

			if (sound.IsNull())
				return std::vector<Entity>();

			const std::vector<std::string> issues = ComponentAccess::Set(context.scene, sound, "AudioSource", "clip", DynamicValue::Make(clip), context.load);
			context.issues.insert(context.issues.end(), issues.begin(), issues.end());

			return std::vector<Entity>{ sound };
		});
}

std::string EditorAssets::WritePrefab(EditorDocument& document, Entity entity, const std::filesystem::path& root)
{
	Scene& scene = document.GetScene();

	if (root.empty() || !document.IsListed(entity))
		return {};

	// without the number which tells entities of one name apart
	const NameComponent* component = scene.GetRegistry().TryGet<NameComponent>(entity);
	std::string name = component != nullptr && !component->name.empty() ? component->name : "Prefab";

	for (char& character : name)
		if (std::string_view("<>:\"/\\|?*@").find(character) != std::string_view::npos || static_cast<unsigned char>(character) < 32)
			character = '_';

	try
	{
		scene.MoveBodiesToEntities();

		const std::filesystem::path folder = root / "Assets" / "Prefabs";
		std::filesystem::create_directories(folder);

		std::filesystem::path file = folder / FromText(name + ".prefab");

		for (int number = 2; std::filesystem::exists(file); number++)
			file = folder / FromText(std::format("{} {}.prefab", name, number));

		PrefabCreateResult result = Prefab::CreateFromEntity(scene, entity, document.GetContext().assets);

		for (const std::string& issue : result.issues)
			document.Report("Not in the prefab: " + issue);

		result.prefab->SaveToFile(file, document.GetContext().assets);

		return ToText(file.lexically_relative(root));
	}
	catch (const ErrorHandler::Exception& exception)
	{
		document.Report(std::format("The prefab could not be written: {}", exception.what()));
	}
	catch (const std::exception& exception)
	{
		document.Report(std::format("The prefab could not be written: {}", exception.what()));
	}

	return {};
}

std::vector<std::string> EditorAssets::FindNewFiles(const std::filesystem::path& root)
{
	// those which AssetImport::Add takes. Terrain tiles and buffers of models come with what names them
	static const std::unordered_set<std::string> extensions = { ".gltf", ".obj", ".fbx", ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tif",
		".tiff", ".tga", ".hdr", ".dds", ".wav", ".flac", ".mp3", ".ogg", ".data", ".scene", ".prefab", ".terrain" };

	std::unordered_set<std::string> listed;

	try
	{
		const std::filesystem::path list = root / "Assets" / "AssetList.txt";

		if (std::filesystem::exists(list))
		{
			const AssetList assets = AssetList::Load(list);

			for (const AssetListEntry& entry : assets.GetEntries())
				listed.insert(GetAssetPathKey(entry.path));
		}
	}
	catch (const ErrorHandler::Exception&)
	{
		return {}; // the import tells what is wrong with the list
	}

	std::vector<std::string> files;
	std::error_code error;

	for (std::filesystem::recursive_directory_iterator entry(root / "Assets", std::filesystem::directory_options::skip_permission_denied, error), end;
		!error && entry != end; entry.increment(error))
	{
		if (!entry->is_regular_file(error) || !extensions.contains(GetAssetPathKey(ToText(entry->path().extension()))))
			continue;

		std::string path = ToText(entry->path().lexically_relative(root));

		if (!listed.contains(GetAssetPathKey(path)))
			files.push_back(std::move(path));
	}

	std::ranges::sort(files);

	return files;
}

std::vector<EditorImport::Command> EditorAssets::MakeImport(const std::filesystem::path& importer, const std::filesystem::path& root,
	const std::filesystem::path& content, std::span<const std::string> addedFiles, const AssetSettings& settings)
{
	const std::vector<std::wstring> folders = { L"--root", root.wstring(), L"--content", content.wstring() };

	std::vector<EditorImport::Command> commands;

	for (const std::string& file : addedFiles)
	{
		std::vector<std::wstring> arguments = { L"add", Wide(file) };

		for (const auto& [name, value] : settings)
			arguments.push_back(Wide(name + '=' + value));

		arguments.insert(arguments.end(), folders.begin(), folders.end());
		commands.push_back({ importer, std::move(arguments) });
	}

	std::vector<std::wstring> arguments = { L"import" };
	arguments.insert(arguments.end(), folders.begin(), folders.end());
	commands.push_back({ importer, std::move(arguments) });

	return commands;
}

EditorAssets::Picture EditorAssets::MakePicture(const TextureContent& texture, unsigned int size)
{
	DirectX::ScratchImage loaded;

	if (size == 0 || FAILED(DirectX::LoadFromDDSMemory(reinterpret_cast<const std::byte*>(texture.dds.data()), texture.dds.size(),
		DirectX::DDS_FLAGS_NONE, nullptr, loaded)))
		return {};

	// the smallest mip which is still as large as the picture
	const DirectX::TexMetadata& data = loaded.GetMetadata();
	size_t mip = 0;

	while (mip + 1 < data.mipLevels && (std::max)(data.width >> (mip + 1), data.height >> (mip + 1)) >= size)
		mip++;

	const DirectX::Image* image = loaded.GetImage(mip, 0, 0);

	if (image == nullptr)
		return {};

	// the values stay as they are stored, which is how ImGui draws them
	const bool isSRGB = DirectX::IsSRGB(image->format);
	const DXGI_FORMAT format = isSRGB ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;

	DirectX::ScratchImage decompressed;
	DirectX::ScratchImage converted;
	DirectX::ScratchImage resized;

	if (DirectX::IsCompressed(image->format))
	{
		if (FAILED(DirectX::Decompress(*image, DXGI_FORMAT_UNKNOWN, decompressed)))
			return {};

		image = decompressed.GetImage(0, 0, 0);
	}

	if (image->format != format)
	{
		if (FAILED(DirectX::Convert(*image, format, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, converted)))
			return {};

		image = converted.GetImage(0, 0, 0);
	}

	const size_t largest = (std::max)(image->width, image->height);

	if (largest > size)
	{
		const size_t width = (std::max)(image->width * size / largest, size_t(1));
		const size_t height = (std::max)(image->height * size / largest, size_t(1));

		if (FAILED(DirectX::Resize(*image, width, height, DirectX::TEX_FILTER_TRIANGLE | DirectX::TEX_FILTER_FORCE_NON_WIC, resized)))
			return {};

		image = resized.GetImage(0, 0, 0);
	}

	Picture picture;
	picture.width = static_cast<unsigned int>(image->width);
	picture.height = static_cast<unsigned int>(image->height);
	picture.pixels.resize(image->width * image->height * 4);

	for (size_t y = 0; y < image->height; y++)
		std::memcpy(picture.pixels.data() + y * image->width * 4, image->pixels + y * image->rowPitch, image->width * 4);

	// pictures without alpha, and data whose alpha means something else, would be seen through
	for (size_t i = 3; i < picture.pixels.size(); i += 4)
		picture.pixels[i] = 255;

	return picture;
}
