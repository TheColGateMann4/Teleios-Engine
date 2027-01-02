#include "AssetComponentEditing.h"

#include "Assets/AssetLibrary.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "Scene/Decals.h"
#include "Scene/EditReferences.h"
#include "Scene/SceneAssets.h"
#include "Scene/SceneTableTypes.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Systems/AudioSceneSystem.h"
#include "Scene/Systems/TransformSystem.h"

#include <cfloat>
#include <cstring>
#include <format>
#include <numbers>

namespace
{
	struct EditedDecal
	{
		float opacity = 1.0f;
		float fadeStartAngle = 0.0f;
		float fadeEndAngle = 0.0f;
		float normalStrength = 1.0f;
		int sortOrder = 0;

		// of its material
		std::string albedo;
		std::string normal;
		DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
		std::optional<float> roughness;
		std::uint64_t reference = 0; // 0: no material
	};

	struct EditedAudioSource
	{
		std::string clip; // empty: no source yet
		bool isStreamed = false;
		AudioSourceDescription description;
		std::string bus; // empty: master
		bool isPlaying = false;
	};

	void Describe(TypeBuilder<EditedDecal>& type)
	{
		constexpr double largestAngle = std::numbers::pi;

		type.SetName("DecalDescription");
		type.Field("opacity", &EditedDecal::opacity).SetLimits(0.0, 1.0);
		type.Field("fadeStartAngle", &EditedDecal::fadeStartAngle).SetLimits(0.0, largestAngle);
		type.Field("fadeEndAngle", &EditedDecal::fadeEndAngle).SetLimits(0.0, largestAngle);
		type.Field("normalStrength", &EditedDecal::normalStrength).SetLimits(0.0, FLT_MAX);
		type.Field("sortOrder", &EditedDecal::sortOrder);
		type.Field("albedo", &EditedDecal::albedo);
		type.Field("normal", &EditedDecal::normal);
		type.Field("color", &EditedDecal::color).SetLimits(0.0, FLT_MAX);
		type.Field("roughness", &EditedDecal::roughness).SetLimits(0.0, 1.0);
		type.Field("reference", &EditedDecal::reference);
	}

	void Describe(TypeBuilder<EditedAudioSource>& type)
	{
		type.SetName("AudioSourceEditing");
		type.Field("clip", &EditedAudioSource::clip);
		type.Field("isStreamed", &EditedAudioSource::isStreamed);
		type.Field("description", &EditedAudioSource::description);
		type.Field("bus", &EditedAudioSource::bus);
		type.Field("isPlaying", &EditedAudioSource::isPlaying);
	}

	template<class T>
	std::vector<std::byte> ToBytes(const T& value)
	{
		ObjectWriter writer;
		writer.Write(value);

		return writer.Finish();
	}

	EditReferences<DecalMaterial>& GetMaterials()
	{
		static EditReferences<DecalMaterial> materials;

		return materials;
	}

	void DescribeMaterial(const std::shared_ptr<const DecalMaterial>& material, EditedDecal& edited)
	{
		if (material == nullptr)
			return;

		edited.albedo = material->albedoPath;
		edited.normal = material->normalPath;
		edited.color = material->color;
		edited.roughness = material->roughness;
		edited.reference = GetMaterials().Keep(material);
	}

	EditedDecal DescribeDecal(const DecalComponent& decal)
	{
		EditedDecal edited;
		edited.opacity = decal.opacity;
		edited.fadeStartAngle = decal.fadeStartAngle;
		edited.fadeEndAngle = decal.fadeEndAngle;
		edited.normalStrength = decal.normalStrength;
		edited.sortOrder = decal.sortOrder;
		DescribeMaterial(decal.material, edited);

		return edited;
	}

	bool IsSameMaterial(const EditedDecal& wanted, const DecalMaterial& material)
	{
		return wanted.albedo == material.albedoPath && wanted.normal == material.normalPath
			&& std::memcmp(&wanted.color, &material.color, sizeof(wanted.color)) == 0 && wanted.roughness == material.roughness;
	}

	// as the drawing would throw for it later
	void CheckTexture(const std::string& path, const AssetSettings& settings, const SceneLoadContext& context)
	{
		if (path.empty())
			return;

		SceneAssets assets(context.assets);
		const AssetLibrary* library = assets.GetLibrary();

		THROW_INTERNAL_ERROR_IF(std::format("The texture {} is not imported", path).c_str(),
			library != nullptr && !library->Find(path, AssetType::Texture, settings).IsValid());
	}

	std::shared_ptr<const DecalMaterial> ResolveMaterial(const EditedDecal& wanted, const EditedDecal& before,
		const std::shared_ptr<const DecalMaterial>& current, const SceneLoadContext& context)
	{
		// the one which the object names comes first, so that undo brings it back
		if (const std::shared_ptr<const DecalMaterial> known = GetMaterials().Find(wanted.reference); known != nullptr && IsSameMaterial(wanted, *known))
			return known;

		// without one, and the values of none
		if (wanted.reference == 0 && wanted.albedo.empty() && wanted.normal.empty() && !wanted.roughness
			&& wanted.color.x == 1.0f && wanted.color.y == 1.0f && wanted.color.z == 1.0f)
			return nullptr;

		if (current != nullptr && IsSameMaterial(wanted, *current))
			return current;

		// shared with others, so it is changed in a copy
		std::shared_ptr<DecalMaterial> material = current != nullptr ? std::make_shared<DecalMaterial>(*current) : std::make_shared<DecalMaterial>();

		// a new path takes the place of an image
		if (wanted.albedo != before.albedo)
		{
			CheckTexture(wanted.albedo, {}, context);
			material->albedo = nullptr;
		}

		if (wanted.normal != before.normal)
		{
			CheckTexture(wanted.normal, { { "usage", "data" } }, context);
			material->normal = nullptr;
		}

		material->albedoPath = wanted.albedo;
		material->normalPath = wanted.normal;
		material->color = wanted.color;
		material->roughness = wanted.roughness;

		return material;
	}

	void ApplyDecal(Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext& context)
	{
		DecalComponent& decal = scene.GetRegistry().Get<DecalComponent>(entity);

		const EditedDecal before = DescribeDecal(decal);
		EditedDecal edited = before;
		EditDetail::Read(reader, edited);

		decal.material = ResolveMaterial(edited, before, decal.material, context);
		decal.opacity = edited.opacity;
		decal.fadeStartAngle = edited.fadeStartAngle;
		decal.fadeEndAngle = edited.fadeEndAngle;
		decal.normalStrength = edited.normalStrength;
		decal.sortOrder = edited.sortOrder;
	}

	EditedAudioSource DescribeAudioSource(const AudioSourceComponent& component)
	{
		EditedAudioSource edited;
		edited.description = component.description;

		const AudioBus* bus = component.description.bus;

		if (component.clip != nullptr)
		{
			edited.clip = component.clip->GetPath();
			edited.isStreamed = component.clip->GetLoadMode() == AudioLoadMode::Stream;
		}

		if (const AudioSource* source = component.source.get())
		{
			// a source whose audio system is gone keeps what it was made with
			try
			{
				edited.description.volume = source->GetVolume();
				edited.description.pitch = source->GetPitch();
				edited.description.isLooping = source->IsLooping();
				edited.description.priority = source->GetPriority();
				edited.description.reflectionsVolume = source->GetReflectionsVolume();
				edited.isPlaying = source->IsPlaying();
				bus = source->GetOutputBus();
			}
			catch (const ErrorHandler::ObjectStateException&)
			{
			}
		}

		if (bus != nullptr)
			edited.bus = bus->GetName();

		return edited;
	}

	void SetPlaying(AudioSource& source, bool isPlaying)
	{
		if (isPlaying)
			source.Play();
		else
			source.Stop();
	}

	void ApplyAudioSource(Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext& context)
	{
		AudioSourceComponent& component = scene.GetRegistry().Get<AudioSourceComponent>(entity);

		const EditedAudioSource before = DescribeAudioSource(component);
		EditedAudioSource edited = before;
		EditDetail::Read(reader, edited);

		if (ToBytes(edited) == ToBytes(before))
			return;

		if (edited.bus != before.bus)
		{
			edited.description.bus = nullptr;

			if (!edited.bus.empty())
			{
				edited.description.bus = context.findBus ? context.findBus(edited.bus) : nullptr;

				THROW_INTERNAL_ERROR_IF(std::format("There is no audio bus named {}", edited.bus).c_str(), edited.description.bus == nullptr);
			}
		}

		if (edited.clip.empty())
		{
			component.source = nullptr;
			component.clip = nullptr;
			component.description = edited.description;
			return;
		}

		EditedAudioSource onlyPlaying = before;
		onlyPlaying.isPlaying = edited.isPlaying;

		if (component.source != nullptr && ToBytes(edited) == ToBytes(onlyPlaying))
		{
			SetPlaying(*component.source, edited.isPlaying);
			return;
		}

		// most of the description only counts when a source is made
		THROW_INTERNAL_ERROR_IF("Changing an audio source needs an audio system", context.audio == nullptr);

		std::shared_ptr<AudioClip> clip = component.clip;
		std::unique_ptr<AudioSource> source;

		try
		{
			if (clip == nullptr || edited.clip != before.clip || edited.isStreamed != before.isStreamed)
				clip = context.audio->LoadClip(edited.clip, edited.isStreamed ? AudioLoadMode::Stream : AudioLoadMode::Decode);

			source = context.audio->CreateSource(clip, edited.description,
				AudioSceneSystem::GetPose(TransformSystem::CalculateWorldMatrix(scene.GetRegistry(), entity)));
		}
		catch (const ErrorHandler::InternalException&)
		{
			throw;
		}
		catch (const std::exception& exception)
		{
			THROW_INTERNAL_ERROR(exception.what());
		}

		// another clip starts from the beginning
		if (component.source != nullptr && edited.clip == before.clip)
		{
			try
			{
				source->SetPosition(component.source->GetPosition());
			}
			catch (const ErrorHandler::ObjectStateException&)
			{
				// the source lost its audio system
			}
		}

		if (edited.isPlaying)
			source->Play();

		component.source = std::move(source);
		component.clip = std::move(clip);
		component.description = edited.description;
	}
}

void AssetComponentEditing::ExtendDecal(ComponentType& type)
{
	type.description = &GetType<EditedDecal>();
	type.hiddenFields = { "reference" };

	type.save = [](const Scene& scene, Entity entity, ObjectWriter& writer)
		{
			writer.Write(DescribeDecal(scene.GetRegistry().Get<DecalComponent>(entity)));
		};

	type.apply = ApplyDecal;

	// white, so that it is seen at once
	type.add = [](Scene& scene, Entity entity, const SceneLoadContext&)
		{
			scene.GetRegistry().Add<DecalComponent>(entity).material = std::make_shared<DecalMaterial>();
		};

	type.remove = [](Scene& scene, Entity entity, const SceneLoadContext&) { scene.GetRegistry().Remove<DecalComponent>(entity); };
}

void AssetComponentEditing::ExtendAudioSource(ComponentType& type)
{
	type.description = &GetType<EditedAudioSource>();

	type.save = [](const Scene& scene, Entity entity, ObjectWriter& writer)
		{
			writer.Write(DescribeAudioSource(scene.GetRegistry().Get<AudioSourceComponent>(entity)));
		};

	type.apply = ApplyAudioSource;
	type.add = [](Scene& scene, Entity entity, const SceneLoadContext&) { scene.GetRegistry().Add<AudioSourceComponent>(entity); };
	type.remove = [](Scene& scene, Entity entity, const SceneLoadContext&) { scene.GetRegistry().Remove<AudioSourceComponent>(entity); };
}
