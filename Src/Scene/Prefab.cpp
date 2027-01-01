#include "Prefab.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetLibrary.h"
#include "Macros/ErrorMacros.h"

#include "AssetPreparation.h"
#include "Scene.h"
#include "SceneContent.h"
#include "SceneFile.h"

#include "Components/AnimatorComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PrefabComponent.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

namespace
{
	using Cache = std::map<std::pair<const AssetLibrary*, std::uint64_t>, std::weak_ptr<Prefab>>;

	Cache& GetCache()
	{
		static Cache cache;

		return cache;
	}
}

Prefab::Prefab(std::vector<std::byte> data)
	:
	m_data(std::move(data)),
	m_content(std::make_unique<SceneContent>(m_data))
{
	THROW_INTERNAL_ERROR_IF("The content is no prefab: it has settings of a scene", m_content->HasSettings());
	THROW_INTERNAL_ERROR_IF("A prefab needs exactly one entity without a parent", m_content->GetRootCount() != 1);
}

Prefab::~Prefab() = default;

std::shared_ptr<Prefab> Prefab::FromData(std::vector<std::byte> data)
{
	return std::shared_ptr<Prefab>(new Prefab(std::move(data)));
}

PrefabCreateResult Prefab::CreateFromEntity(const Scene& scene, Entity root, const AssetLibrary* library)
{
	THROW_INTERNAL_ERROR_IF("A prefab can only be made from a living entity", !scene.IsAlive(root));

	SceneSaveResult saved = SceneFile::Write(scene, root, library);

	return { FromData(std::move(saved.data)), std::move(saved.issues) };
}

std::shared_ptr<Prefab> Prefab::GetShared(std::string_view path, const AssetLibrary* library)
{
	const AssetLibrary& used = library != nullptr ? *library : AssetLibrary::GetShared();

	return GetShared(used.Require(path, AssetType::Prefab), &used);
}

std::shared_ptr<Prefab> Prefab::GetShared(AssetId id, const AssetLibrary* library)
{
	const AssetLibrary& used = library != nullptr ? *library : AssetLibrary::GetShared();

	Cache& cache = GetCache();
	std::erase_if(cache, [](const auto& entry) { return entry.second.expired(); });

	if (const auto found = cache.find({ &used, id.GetValue() }); found != cache.end())
		if (std::shared_ptr<Prefab> prefab = found->second.lock())
			return prefab;

	return Share(Read(id, used), used);
}

std::shared_ptr<Prefab> Prefab::Read(AssetId id, const AssetLibrary& library)
{
	std::shared_ptr<Prefab> prefab = FromData(library.Load(id, AssetType::Prefab, SceneFile::version));
	prefab->m_asset = { id.GetValue(), library.GetInfo(id)->path };

	return prefab;
}

std::shared_ptr<Prefab> Prefab::Share(std::shared_ptr<Prefab> prefab, const AssetLibrary& library)
{
	std::weak_ptr<Prefab>& cached = GetCache()[{ &library, prefab->m_asset.id }];

	if (std::shared_ptr<Prefab> existing = cached.lock())
		return existing;

	cached = prefab;

	return prefab;
}

SceneContent& Prefab::GetContent()
{
	return *m_content;
}

std::shared_ptr<Prefab> Prefab::LoadFromFile(const std::filesystem::path& path, const AssetLibrary* library)
{
	std::shared_ptr<Prefab> prefab = FromData(AssetFile::Read(path, AssetType::Prefab, SceneFile::version));
	prefab->SetAssetPath(path, library);

	return prefab;
}

void Prefab::SaveToFile(const std::filesystem::path& path, const AssetLibrary* library)
{
	AssetFile::Write(path, AssetType::Prefab, SceneFile::version, m_data);

	if (m_asset.id == 0)
		SetAssetPath(path, library);
}

void Prefab::SetAssetPath(const std::filesystem::path& path, const AssetLibrary* library)
{
	AssetPath asset = AssetPaths::Make(AssetPaths::GetLibrary(library), path.generic_string(), AssetType::Prefab);

	if (asset.id != 0)
		m_asset = std::move(asset);
}

const std::vector<std::byte>& Prefab::GetData() const
{
	return m_data;
}

const AssetPath& Prefab::GetAsset() const
{
	return m_asset;
}

PrefabInstance Prefab::Instantiate(Scene& scene, const SceneLoadContext& context, const PrefabPlacement& placement)
{
	THROW_INTERNAL_ERROR_IF("The parent of a prefab instance isn't alive", !placement.parent.IsNull() && !scene.IsAlive(placement.parent));

	PrefabPlacement checked = placement;

	if (checked.position)
	{
		const DirectX::XMFLOAT3& position = *checked.position;

		THROW_INTERNAL_ERROR_IF("The position of a prefab instance is not finite",
			!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z));
	}

	if (checked.rotation)
	{
		const DirectX::XMVECTOR rotation = DirectX::XMLoadFloat4(&*checked.rotation);
		const float length = DirectX::XMVectorGetX(DirectX::XMVector4Length(rotation));

		THROW_INTERNAL_ERROR_IF("The rotation of a prefab instance is no quaternion", !(length > 0.0001f && std::isfinite(length)));

		// left exactly as it was given if it is normalized already
		if (std::fabs(length - 1.0f) > 0.0001f)
			DirectX::XMStoreFloat4(&*checked.rotation, DirectX::XMQuaternionNormalize(rotation));
	}

	// what the first instance takes long for is done by jobs and waited for
	AssetPreparation preparation;

	if (JobSystem* jobs = scene.GetJobSystem(); jobs != nullptr && !std::ranges::contains(m_heldFor, context.graphics))
	{
		preparation = AssetPreparation::PrepareContent(*jobs, context, *m_content);
		preparation.Wait();
	}

	SceneLoadResult result;
	std::string reason;

	try
	{
		m_content->Create(scene, context, &checked, result);
	}
	catch (...)
	{
		reason = SceneContent::GetExceptionReason();
	}

	if (!reason.empty())
	{
		for (const Entity entity : result.entities)
			scene.DestroyEntity(entity);

		THROW_INTERNAL_ERROR(std::format("Prefab {}: {}", m_asset.path, reason).c_str());
	}

	PrefabInstance instance;
	instance.root = result.roots.front();
	instance.entities = std::move(result.entities);
	instance.issues = std::move(result.issues);

	if (!m_asset.path.empty())
	{
		Registry& registry = scene.GetRegistry();

		if (PrefabComponent* component = registry.TryGet<PrefabComponent>(instance.root))
			component->prefab = m_asset;
		else
			registry.Add<PrefabComponent>(instance.root).prefab = m_asset;
	}

	Hold(scene, instance.entities, context.graphics);

	return instance;
}

void Prefab::Hold(Scene& scene, std::span<const Entity> entities, const Graphics* graphics)
{
	// once is enough, every instance uses the same
	if (std::ranges::contains(m_heldFor, graphics))
		return;

	m_heldFor.push_back(graphics);

	Registry& registry = scene.GetRegistry();

	for (const Entity entity : entities)
	{
		if (const AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(entity))
			m_animations.push_back(animator->GetAnimations());

		MeshComponent* mesh = registry.TryGet<MeshComponent>(entity);

		if (mesh == nullptr)
			continue;

		for (Mesh& part : mesh->meshes)
			for (RenderTechnique& technique : part.GetTechniques())
				for (RenderGraphicsGeometryStep& step : technique.GetSteps())
				{
					const MeshBindableContainer& bindables = step.GetBindableContainer();

					m_geometry.push_back(bindables.GetAttributeVertexBufferEntry());
					m_geometry.push_back(bindables.GetPositionVertexBufferEntry());
					m_geometry.push_back(bindables.GetIndexBufferEntry());
				}
	}
}
