#include "SceneTableTypes.h"
#include "AssetComponentEditing.h"
#include "SceneSurfaceTable.h"

#include "Scene/PreparationNeeds.h"
#include "Scene/SceneAssets.h"
#include "Scene/SceneMeshTables.h"
#include "Scene/PaintedFoliageSystem.h"
#include "Scene/SceneTerrainTypes.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "Graphics/Bindables/RenderTexture.h"

#include "Components/AudioGeometryComponent.h"
#include "Components/AudioSourceComponent.h"
#include "Components/CameraRenderTargetComponent.h"
#include "Components/DecalComponent.h"
#include "Components/FoliageComponent.h"

#include <cfloat>
#include <cmath>
#include <format>

namespace
{
	// what D3D12 can make
	constexpr std::uint32_t largestImageSize = 16384;

	// textures of decals as the drawing loads them
	const AssetSettings colorSettings;
	const AssetSettings dataSettings = { { "usage", "data" } };

	struct SavedDecalMaterial
	{
		std::uint32_t albedo = SceneTables::noIndex; // into the images
		std::uint32_t normal = SceneTables::noIndex;
		AssetPath albedoPath;
		AssetPath normalPath;
		DirectX::XMFLOAT3 color = {};
		std::optional<float> roughness;
	};

	struct SavedFoliageKind
	{
		float weight = 0.0f;
		DirectX::XMFLOAT3 baseColor = {};
		DirectX::XMFLOAT3 tipColor = {};
		float minScale = 0.0f;
		float maxScale = 0.0f;
	};

	// a FoliageCell without the type of its box, which can't be copied as bytes
	struct SavedFoliageCell
	{
		DirectX::XMFLOAT3 min;
		DirectX::XMFLOAT3 max;
		std::uint32_t firstInstance;
		std::uint32_t instanceCount;
		std::uint32_t kind;
	};

	struct SavedRenderTexture
	{
		std::uint32_t width = 0;
		std::uint32_t height = 0;
	};

	struct SavedMaterialTexture
	{
		std::string material;
		std::uint32_t texture = 0;
	};

	struct SavedAudioClip
	{
		AssetPath asset;
		bool isStreamed = false;
	};

	// components

	struct SavedDecal
	{
		std::uint32_t material = SceneTables::noIndex;
		float opacity = 0.0f;
		float fadeStartAngle = 0.0f;
		float fadeEndAngle = 0.0f;
		float normalStrength = 0.0f;
		int sortOrder = 0;
	};

	struct SavedFoliage
	{
		std::uint32_t field = SceneTables::noIndex;
		FoliageSettings settings;
	};

	struct SavedRenderTarget
	{
		std::uint32_t texture = SceneTables::noIndex;
		bool enabled = true;
		std::uint32_t updateInterval = 1;
	};

	struct SavedAudioSource
	{
		std::uint32_t clip = SceneTables::noIndex;
		AudioSourceDescription description;
		std::string bus; // empty is the master bus
		bool isPlaying = false;
	};

	struct SavedAudioGeometry
	{
		std::uint32_t mesh = SceneTables::noIndex;
		AudioMaterial material;
		bool isMovable = false;
	};

	// for values which only have to be finite
	template<class T, class F, class Owner>
	void Finite(TypeBuilder<T>& type, std::string name, F Owner::* member)
	{
		type.Field(std::move(name), member).SetLimits(-FLT_MAX, FLT_MAX);
	}

	void Describe(TypeBuilder<SavedDecalMaterial>& type)
	{
		type.SetName("DecalMaterial");
		type.Field("albedo", &SavedDecalMaterial::albedo);
		type.Field("normal", &SavedDecalMaterial::normal);
		type.Field("albedoPath", &SavedDecalMaterial::albedoPath);
		type.Field("normalPath", &SavedDecalMaterial::normalPath);
		Finite(type, "color", &SavedDecalMaterial::color);
		type.Field("roughness", &SavedDecalMaterial::roughness).SetLimits(-FLT_MAX, FLT_MAX);
	}

	void Describe(TypeBuilder<SavedFoliageKind>& type)
	{
		type.SetName("FoliageKind");
		Finite(type, "weight", &SavedFoliageKind::weight);
		Finite(type, "baseColor", &SavedFoliageKind::baseColor);
		Finite(type, "tipColor", &SavedFoliageKind::tipColor);
		Finite(type, "minScale", &SavedFoliageKind::minScale);
		Finite(type, "maxScale", &SavedFoliageKind::maxScale);
	}

	void Describe(TypeBuilder<SavedRenderTexture>& type)
	{
		type.SetName("RenderTexture");
		type.Field("width", &SavedRenderTexture::width);
		type.Field("height", &SavedRenderTexture::height);
	}

	void Describe(TypeBuilder<SavedMaterialTexture>& type)
	{
		type.SetName("MaterialRenderTexture");
		type.Field("material", &SavedMaterialTexture::material);
		type.Field("texture", &SavedMaterialTexture::texture);
	}

	void Describe(TypeBuilder<SavedAudioClip>& type)
	{
		type.SetName("AudioClip");
		type.Field("asset", &SavedAudioClip::asset);
		type.Field("isStreamed", &SavedAudioClip::isStreamed);
	}

	void Describe(TypeBuilder<SavedDecal>& type)
	{
		type.SetName("Decal");
		type.Field("material", &SavedDecal::material);
		Finite(type, "opacity", &SavedDecal::opacity);
		Finite(type, "fadeStartAngle", &SavedDecal::fadeStartAngle);
		Finite(type, "fadeEndAngle", &SavedDecal::fadeEndAngle);
		Finite(type, "normalStrength", &SavedDecal::normalStrength);
		type.Field("sortOrder", &SavedDecal::sortOrder);
	}

	void Describe(TypeBuilder<SavedFoliage>& type)
	{
		type.SetName("Foliage");
		type.Field("field", &SavedFoliage::field);
		type.Field("settings", &SavedFoliage::settings);
	}

	void Describe(TypeBuilder<SavedRenderTarget>& type)
	{
		type.SetName("CameraRenderTarget");
		type.Field("texture", &SavedRenderTarget::texture);
		type.Field("enabled", &SavedRenderTarget::enabled);
		type.Field("updateInterval", &SavedRenderTarget::updateInterval);
	}

	void Describe(TypeBuilder<SavedAudioSource>& type)
	{
		type.SetName("AudioSource");
		type.Field("clip", &SavedAudioSource::clip);
		type.Field("description", &SavedAudioSource::description);
		type.Field("bus", &SavedAudioSource::bus);
		type.Field("isPlaying", &SavedAudioSource::isPlaying);
	}

	void Describe(TypeBuilder<SavedAudioGeometry>& type)
	{
		type.SetName("AudioGeometry");
		type.Field("mesh", &SavedAudioGeometry::mesh);
		type.Field("material", &SavedAudioGeometry::material);
		type.Field("isMovable", &SavedAudioGeometry::isMovable);
	}

	bool IsFinite(const DirectX::XMFLOAT3& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	// the path of the saved asset in this library. A refused entry if there is none
	std::string ResolveTexture(SceneTableReader& context, const AssetPath& asset, const AssetSettings& settings)
	{
		const std::optional<std::string> path = context.assets.Find(asset, AssetType::Texture, settings);

		if (path)
			return *path;

		context.Refuse(std::format("the texture {} is not imported", asset.path));

		return asset.path;
	}

	std::shared_ptr<const DecalImage> GetImage(SceneTableReader& context, std::uint32_t index)
	{
		if (index == SceneTables::noIndex)
			return nullptr;

		const SceneTableEntry& entry = context.tables.Get<DecalImageTable>(index);

		if (entry.object == nullptr)
			context.Refuse(entry.problem);

		return std::static_pointer_cast<const DecalImage>(entry.object);
	}

	void Report(const ComponentSaveContext& context, Entity entity, const char* component, const char* text)
	{
		context.issues.push_back(std::format("Entity {}: {} {}", context.scene.GetDisplayName(entity), component, text));
	}

	// false if the component has to be left out, throws for damaged data
	template<class T>
	bool ReadSaved(ComponentLoadContext& context, Entity entity, const char* component, T& saved)
	{
		const size_t issueCount = context.reader.GetIssues().size();

		THROW_INTERNAL_ERROR_IF("A component is damaged", !context.reader.Read(saved));

		if (context.reader.GetIssues().size() == issueCount)
			return true;

		context.Report(entity, component, context.reader.GetIssues()[issueCount]);

		return false;
	}

	// the object of a table which a component refers to, false if the component has to be left out
	template<class Table>
	bool Find(ComponentLoadContext& context, Entity entity, const char* component, std::uint32_t index, std::shared_ptr<typename Table::Type>& object)
	{
		if (index == SceneTables::noIndex)
			return true;

		const SceneTableEntry& entry = context.tables.Get<Table>(index);

		if (entry.object == nullptr)
		{
			context.Report(entity, component, entry.problem);

			return false;
		}

		object = std::static_pointer_cast<typename Table::Type>(entry.object);

		return true;
	}

	// a type whose name is the one of the description of Saved
	template<class Component, class Saved>
	ComponentType CreateType()
	{
		ComponentType type;
		type.name = GetType<Saved>().GetName();
		type.has = [](const Registry& registry, Entity entity) { return registry.Has<Component>(entity); };

		return type;
	}

	template<class Component>
	void CheckNew(ComponentLoadContext& context, Entity entity)
	{
		THROW_INTERNAL_ERROR_IF("An entity has a component twice", context.scene.GetRegistry().Has<Component>(entity));
	}

	ComponentType CreateDecalType()
	{
		ComponentType type = CreateType<DecalComponent, SavedDecal>();
		AssetComponentEditing::ExtendDecal(type);

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const DecalComponent& decal = context.scene.GetRegistry().Get<DecalComponent>(entity);

				SavedDecal saved;
				saved.material = context.tables.Add<DecalMaterialTable>(decal.material);
				saved.opacity = decal.opacity;
				saved.fadeStartAngle = decal.fadeStartAngle;
				saved.fadeEndAngle = decal.fadeEndAngle;
				saved.normalStrength = decal.normalStrength;
				saved.sortOrder = decal.sortOrder;

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedDecal saved;
				std::shared_ptr<DecalMaterial> material;

				if (!ReadSaved(context, entity, "DecalComponent", saved) || !Find<DecalMaterialTable>(context, entity, "DecalComponent", saved.material, material))
					return;

				CheckNew<DecalComponent>(context, entity);

				DecalComponent& decal = context.scene.GetRegistry().Add<DecalComponent>(entity);
				decal.material = std::move(material);
				decal.opacity = saved.opacity;
				decal.fadeStartAngle = saved.fadeStartAngle;
				decal.fadeEndAngle = saved.fadeEndAngle;
				decal.normalStrength = saved.normalStrength;
				decal.sortOrder = saved.sortOrder;
			};

		return type;
	}

	ComponentType CreateFoliageType()
	{
		ComponentType type = CreateType<FoliageComponent, SavedFoliage>();

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const FoliageComponent& foliage = context.scene.GetRegistry().Get<FoliageComponent>(entity);

				SavedFoliage saved;
				saved.field = context.tables.Add<FoliageFieldTable>(foliage.field);
				saved.settings = foliage.settings;

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedFoliage saved;
				std::shared_ptr<FoliageField> field;

				if (!ReadSaved(context, entity, "FoliageComponent", saved) || !Find<FoliageFieldTable>(context, entity, "FoliageComponent", saved.field, field))
					return;

				CheckNew<FoliageComponent>(context, entity);

				FoliageComponent& foliage = context.scene.GetRegistry().Add<FoliageComponent>(entity);
				foliage.settings = saved.settings;
				foliage.field = std::move(field);
			};

		return type;
	}

	ComponentType CreateRenderTargetType()
	{
		ComponentType type = CreateType<CameraRenderTargetComponent, SavedRenderTarget>();

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const CameraRenderTargetComponent& target = context.scene.GetRegistry().Get<CameraRenderTargetComponent>(entity);

				SavedRenderTarget saved;
				saved.texture = context.tables.Add<RenderTextureTable>(target.texture);
				saved.enabled = target.enabled;
				saved.updateInterval = target.updateInterval;

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedRenderTarget saved;
				std::shared_ptr<RenderTexture> texture;

				if (!ReadSaved(context, entity, "CameraRenderTargetComponent", saved)
					|| !Find<RenderTextureTable>(context, entity, "CameraRenderTargetComponent", saved.texture, texture))
					return;

				if (saved.updateInterval == 0)
				{
					context.Report(entity, "CameraRenderTargetComponent", "its update interval is 0");
					return;
				}

				CheckNew<CameraRenderTargetComponent>(context, entity);

				CameraRenderTargetComponent& target = context.scene.GetRegistry().Add<CameraRenderTargetComponent>(entity);
				target.texture = std::move(texture);
				target.enabled = saved.enabled;
				target.updateInterval = saved.updateInterval;
			};

		return type;
	}

	ComponentType CreateAudioSourceType()
	{
		ComponentType type = CreateType<AudioSourceComponent, SavedAudioSource>();
		type.needsAudio = true;
		AssetComponentEditing::ExtendAudioSource(type);

		type.canWrite = [](ComponentSaveContext& context, Entity entity)
			{
				const AudioSourceComponent& audio = context.scene.GetRegistry().Get<AudioSourceComponent>(entity);

				// added in an editor, whose clip is not chosen yet
				if (audio.clip == nullptr && audio.source == nullptr)
					return true;

				if (audio.clip == nullptr || audio.source == nullptr)
				{
					Report(context, entity, "AudioSourceComponent", "has no clip and is not saved");
					return false;
				}

				if (audio.clip->GetPath().empty())
				{
					Report(context, entity, "AudioSourceComponent", "plays a clip made from samples, which can't be saved");
					return false;
				}

				try
				{
					if (audio.source->GetEffectCount() > 0)
						Report(context, entity, "AudioSourceComponent", "has effects, which are not saved");
				}
				catch (const ErrorHandler::ObjectStateException&)
				{
					Report(context, entity, "AudioSourceComponent", "lost its audio system and is not saved");
					return false;
				}

				return true;
			};

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const AudioSourceComponent& audio = context.scene.GetRegistry().Get<AudioSourceComponent>(entity);
				SavedAudioSource saved;

				if (audio.source == nullptr)
				{
					saved.description = audio.description;

					if (audio.description.bus != nullptr)
						saved.bus = audio.description.bus->GetName();

					context.writer.Write(saved);
					return;
				}

				const AudioSource& source = *audio.source;

				saved.clip = context.tables.Add<AudioClipTable>(audio.clip);

				// what can be changed is asked of the source, the description is the one it was created with
				saved.description = audio.description;
				saved.description.volume = source.GetVolume();
				saved.description.pitch = source.GetPitch();
				saved.description.isLooping = source.IsLooping();
				saved.description.priority = source.GetPriority();
				saved.description.reflectionsVolume = source.GetReflectionsVolume();
				saved.isPlaying = source.IsPlaying();

				if (const AudioBus* bus = source.GetOutputBus())
					saved.bus = bus->GetName();

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedAudioSource saved;
				std::shared_ptr<AudioClip> clip;

				if (!ReadSaved(context, entity, "AudioSourceComponent", saved) || !Find<AudioClipTable>(context, entity, "AudioSourceComponent", saved.clip, clip))
					return;

				// after the transforms of the entity and its parents
				context.afterComponents.push_back([&context, entity, saved, clip]()
					{
						AudioSourceDescription description = saved.description;

						if (!saved.bus.empty())
						{
							description.bus = context.load.findBus ? context.load.findBus(saved.bus) : nullptr;

							if (description.bus == nullptr)
								context.issues.push_back(std::format("Entity {}: there is no audio bus named {}, its source plays on the master bus",
									context.scene.GetDisplayName(entity), saved.bus));
						}

						// without a clip there is nothing to play yet
						if (clip == nullptr)
						{
							context.scene.GetRegistry().Add<AudioSourceComponent>(entity).description = description;
							return;
						}

						context.Try(entity, "AudioSourceComponent", [&]()
							{
								AudioSourceComponent& audio = context.scene.AddAudioSource(entity, *context.load.audio, clip, description);

								if (saved.isPlaying)
									audio.source->Play();
							});
					});
			};

		return type;
	}

	ComponentType CreateAudioGeometryType()
	{
		ComponentType type = CreateType<AudioGeometryComponent, SavedAudioGeometry>();
		type.needsAudio = true;

		type.canWrite = [](ComponentSaveContext& context, Entity entity)
			{
				if (context.scene.GetRegistry().Get<AudioGeometryComponent>(entity).mesh != nullptr)
					return true;

				Report(context, entity, "AudioGeometryComponent", "has no mesh and is not saved");

				return false;
			};

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const AudioGeometryComponent& audio = context.scene.GetRegistry().Get<AudioGeometryComponent>(entity);

				SavedAudioGeometry saved;
				saved.mesh = context.tables.Add<AudioMeshTable>(audio.mesh);
				saved.material = audio.material;
				saved.isMovable = audio.isMovable;

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedAudioGeometry saved;
				std::shared_ptr<AudioGeometryMesh> mesh;

				if (!ReadSaved(context, entity, "AudioGeometryComponent", saved) || !Find<AudioMeshTable>(context, entity, "AudioGeometryComponent", saved.mesh, mesh))
					return;

				if (mesh == nullptr)
				{
					context.Report(entity, "AudioGeometryComponent", "it has no mesh");
					return;
				}

				// after the transforms, which place the vertices and scale them
				context.afterComponents.push_back([&context, entity, saved, mesh]()
					{
						context.Try(entity, "AudioGeometryComponent", [&]()
							{
								context.scene.AddAudioGeometry(entity, *context.load.audio, mesh, saved.material, saved.isMovable);
							});
					});
			};

		return type;
	}
}

void Describe(TypeBuilder<FoliageSettings>& type)
{
	type.SetName("FoliageSettings");
	Finite(type, "fullDensityDistance", &FoliageSettings::fullDensityDistance);
	Finite(type, "endDistance", &FoliageSettings::endDistance);
	Finite(type, "endDensity", &FoliageSettings::endDensity);
	Finite(type, "fadeDistance", &FoliageSettings::fadeDistance);
	Finite(type, "windStrength", &FoliageSettings::windStrength);
	Finite(type, "windSpeed", &FoliageSettings::windSpeed);
	Finite(type, "roughness", &FoliageSettings::roughness);
}

void Describe(TypeBuilder<AudioSourceDescription>& type)
{
	using Source = AudioSourceDescription;

	// wrong values are refused when the source is created, not moved into a range
	type.SetName("AudioSourceDescription");
	type.Field("isSpatial", &Source::isSpatial);
	Finite(type, "volume", &Source::volume);
	Finite(type, "pitch", &Source::pitch);
	type.Field("isLooping", &Source::isLooping);
	Finite(type, "minDistance", &Source::minDistance);
	Finite(type, "maxDistance", &Source::maxDistance);
	Finite(type, "radius", &Source::radius);
	Finite(type, "directivity", &Source::directivity);
	Finite(type, "dopplerFactor", &Source::dopplerFactor);
	type.Field("hasOcclusion", &Source::hasOcclusion);
	type.Field("hasTransmission", &Source::hasTransmission);
	type.Field("hasAirAbsorption", &Source::hasAirAbsorption);
	type.Field("hasPaths", &Source::hasPaths);
	type.Field("hasReflections", &Source::hasReflections);
	Finite(type, "reflectionsVolume", &Source::reflectionsVolume);
	type.Field("priority", &Source::priority);
}

void Describe(TypeBuilder<AudioMaterial>& type)
{
	type.SetName("AudioMaterial");
	Finite(type, "absorption", &AudioMaterial::absorption);
	Finite(type, "scattering", &AudioMaterial::scattering);
	Finite(type, "transmission", &AudioMaterial::transmission);
}

void DecalImageTable::Write(SceneTableWriter& context, const DecalImage& image)
{
	PacketWriter& values = context.writer.GetValues();

	values.Write(image.width);
	values.Write(image.height);
	SceneTables::WriteBlock(values, image.pixels);
}

std::shared_ptr<DecalImage> DecalImageTable::Read(SceneTableReader& context)
{
	PacketReader& values = context.reader.GetValues();

	std::shared_ptr<DecalImage> image = std::make_shared<DecalImage>();
	image->width = values.Read<std::uint32_t>();
	image->height = values.Read<std::uint32_t>();
	image->pixels = SceneTables::ReadBlock<std::uint32_t>(values);

	if (image->width == 0 || image->height == 0 || image->width > largestImageSize || image->height > largestImageSize
		|| image->pixels.size() != static_cast<std::uint64_t>(image->width) * image->height)
		context.Refuse("a decal image has a wrong size");

	return image;
}

void DecalMaterialTable::Write(SceneTableWriter& context, const DecalMaterial& material)
{
	SavedDecalMaterial saved;
	saved.albedo = context.tables.Add<DecalImageTable>(material.albedo);
	saved.normal = context.tables.Add<DecalImageTable>(material.normal);
	saved.color = material.color;
	saved.roughness = material.roughness;

	saved.albedoPath = context.tables.GetAssets().Save(material.albedoPath, AssetType::Texture, colorSettings);

	saved.normalPath = context.tables.GetAssets().Save(material.normalPath, AssetType::Texture, dataSettings);

	context.writer.Write(saved);
}

std::shared_ptr<DecalMaterial> DecalMaterialTable::Read(SceneTableReader& context)
{
	SavedDecalMaterial saved;
	context.ReadObject(saved);

	std::shared_ptr<DecalMaterial> material = std::make_shared<DecalMaterial>();
	material->albedo = GetImage(context, saved.albedo);
	material->normal = GetImage(context, saved.normal);
	material->color = saved.color;
	material->roughness = saved.roughness;

	// an image takes the place of the path, which then needs no asset
	material->albedoPath = saved.albedoPath.path;
	material->normalPath = saved.normalPath.path;

	if (material->albedo == nullptr && !saved.albedoPath.path.empty())
		material->albedoPath = ResolveTexture(context, saved.albedoPath, colorSettings);

	if (material->normal == nullptr && !saved.normalPath.path.empty())
		material->normalPath = ResolveTexture(context, saved.normalPath, dataSettings);

	return material;
}

void FoliageFieldTable::Write(SceneTableWriter& context, const FoliageField& field)
{
	PacketWriter& values = context.writer.GetValues();

	values.Write(static_cast<std::uint32_t>(field.kinds.size()));

	for (const FoliageKind& kind : field.kinds)
	{
		context.writer.Write(SavedFoliageKind{ kind.weight, kind.baseColor, kind.tipColor, kind.minScale, kind.maxScale });
		SceneTables::WriteBlock(values, kind.vertices);
	}

	SceneTables::WriteBlock(values, field.instances);

	std::vector<SavedFoliageCell> cells;
	cells.reserve(field.cells.size());

	for (const FoliageCell& cell : field.cells)
		cells.push_back({ cell.bounds.min, cell.bounds.max, cell.firstInstance, cell.instanceCount, cell.kind });

	SceneTables::WriteBlock(values, cells);
}

std::shared_ptr<FoliageField> FoliageFieldTable::Read(SceneTableReader& context)
{
	PacketReader& values = context.reader.GetValues();

	std::shared_ptr<FoliageField> field = std::make_shared<FoliageField>();

	const std::uint32_t kindCount = values.ReadCount(sizeof(std::uint32_t));

	THROW_INTERNAL_ERROR_IF("A foliage field is damaged", !values.IsValid());

	field->kinds.resize(kindCount);

	for (FoliageKind& kind : field->kinds)
	{
		SavedFoliageKind saved;
		context.ReadObject(saved);

		kind.weight = saved.weight;
		kind.baseColor = saved.baseColor;
		kind.tipColor = saved.tipColor;
		kind.minScale = saved.minScale;
		kind.maxScale = saved.maxScale;
		kind.vertices = SceneTables::ReadBlock<FoliageVertex>(values);

		if (kind.vertices.empty() || kind.vertices.size() % 3 != 0)
			context.Refuse("a foliage kind has no triangles");

		for (const FoliageVertex& vertex : kind.vertices)
			if (!IsFinite(vertex.position) || !IsFinite(vertex.normal))
			{
				context.Refuse("a foliage vertex is not finite");
				break;
			}
	}

	field->instances = SceneTables::ReadBlock<FoliageInstance>(values);

	for (const FoliageInstance& instance : field->instances)
		if (!IsFinite(instance.position) || !std::isfinite(instance.angle) || !std::isfinite(instance.scale)
			|| !std::isfinite(instance.rank) || !std::isfinite(instance.variation) || !std::isfinite(instance.padding))
		{
			context.Refuse("a foliage instance is not finite");
			break;
		}

	const std::vector<SavedFoliageCell> cells = SceneTables::ReadBlock<SavedFoliageCell>(values);
	field->cells.reserve(cells.size());

	// the drawing uses these without checks
	for (const SavedFoliageCell& saved : cells)
	{
		if (saved.kind >= field->kinds.size()
			|| static_cast<std::uint64_t>(saved.firstInstance) + saved.instanceCount > field->instances.size())
			context.Refuse("a foliage cell is out of range");

		if (!IsFinite(saved.min) || !IsFinite(saved.max))
			context.Refuse("a foliage cell is not finite");

		FoliageCell& cell = field->cells.emplace_back();
		cell.bounds.min = saved.min;
		cell.bounds.max = saved.max;
		cell.firstInstance = saved.firstInstance;
		cell.instanceCount = saved.instanceCount;
		cell.kind = saved.kind;
	}

	return field;
}

void RenderTextureTable::Write(SceneTableWriter& context, const RenderTexture& texture)
{
	context.writer.Write(SavedRenderTexture{ texture.GetWidth(), texture.GetHeight() });
}

std::shared_ptr<RenderTexture> RenderTextureTable::Read(SceneTableReader& context)
{
	SavedRenderTexture saved;
	context.ReadObject(saved);

	if (saved.width == 0 || saved.height == 0 || saved.width > largestImageSize || saved.height > largestImageSize)
		context.Refuse("a render texture has a wrong size");
	else if (context.load.graphics == nullptr)
		context.Refuse("a render texture needs a GPU");

	if (!context.problem.empty())
		return nullptr;

	try
	{
		return RenderTexture::Create(*context.load.graphics, saved.width, saved.height);
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		// for example another size than the render textures which exist
		context.Refuse(exception.GetErrorString());
	}

	return nullptr;
}

void MaterialTextureTable::Write(SceneTableWriter& context, const SceneMaterialTexture& link)
{
	context.writer.Write(SavedMaterialTexture{ link.material, context.tables.Add<RenderTextureTable>(link.texture) });
}

std::shared_ptr<SceneMaterialTexture> MaterialTextureTable::Read(SceneTableReader& context)
{
	SavedMaterialTexture saved;
	context.ReadObject(saved);

	const SceneTableEntry& entry = context.tables.Get<RenderTextureTable>(saved.texture);

	// not refused, since the name of the material is needed to leave it out
	return std::make_shared<SceneMaterialTexture>(SceneMaterialTexture{ std::move(saved.material), std::static_pointer_cast<RenderTexture>(entry.object), entry.problem });
}

void DecalMaterialTable::Collect(ObjectReader& reader, PreparationNeeds& needs)
{
	SavedDecalMaterial saved;

	THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", !reader.Read(saved));

	const auto addTexture = [&needs](std::uint32_t image, const AssetPath& asset, const AssetSettings& settings, TextureType type)
		{
			// an image takes the place of the path
			if (image != SceneTables::noIndex || asset.path.empty())
				return;

			if (const std::optional<std::string> path = needs.assets.Find(asset, AssetType::Texture, settings))
				needs.textures.insert({ *path, type });
		};

	// as DecalPass loads them
	addTexture(saved.albedo, saved.albedoPath, colorSettings, TextureType::texture_albedo);
	addTexture(saved.normal, saved.normalPath, dataSettings, TextureType::texture_normal);
}

void AudioClipTable::Collect(ObjectReader& reader, PreparationNeeds& needs)
{
	SavedAudioClip saved;

	THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", !reader.Read(saved));

	needs.clips.insert({ needs.assets.Resolve(saved.asset, AssetType::Audio), saved.isStreamed });
}

void AudioClipTable::Write(SceneTableWriter& context, const AudioClip& clip)
{
	SavedAudioClip saved;
	saved.asset = context.tables.GetAssets().Save(clip.GetPath(), AssetType::Audio);
	saved.isStreamed = clip.GetLoadMode() == AudioLoadMode::Stream;

	context.writer.Write(saved);
}

std::shared_ptr<AudioClip> AudioClipTable::Read(SceneTableReader& context)
{
	SavedAudioClip saved;
	context.ReadObject(saved);

	if (context.load.audio == nullptr)
		context.Refuse("an audio clip needs an audio system");

	if (!context.problem.empty())
		return nullptr;

	// an unknown asset keeps its path, so that loading it says what is missing
	const std::string path = context.assets.Resolve(saved.asset, AssetType::Audio);

	try
	{
		return context.load.audio->LoadClip(path, saved.isStreamed ? AudioLoadMode::Stream : AudioLoadMode::Decode);
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		context.Refuse(exception.GetErrorString());
	}

	return nullptr;
}

void AudioMeshTable::Write(SceneTableWriter& context, const AudioGeometryMesh& mesh)
{
	PacketWriter& values = context.writer.GetValues();

	SceneTables::WriteBlock(values, mesh.vertices);
	SceneTables::WriteBlock(values, mesh.indices);
}

std::shared_ptr<AudioGeometryMesh> AudioMeshTable::Read(SceneTableReader& context)
{
	PacketReader& values = context.reader.GetValues();

	std::shared_ptr<AudioGeometryMesh> mesh = std::make_shared<AudioGeometryMesh>();
	mesh->vertices = SceneTables::ReadBlock<DirectX::XMFLOAT3>(values);
	mesh->indices = SceneTables::ReadBlock<unsigned int>(values);

	if (mesh->vertices.empty() || mesh->indices.empty() || mesh->indices.size() % 3 != 0)
		context.Refuse("audio geometry has no triangles");

	for (const DirectX::XMFLOAT3& vertex : mesh->vertices)
		if (!IsFinite(vertex))
		{
			context.Refuse("a vertex of audio geometry is not finite");
			break;
		}

	for (const unsigned int index : mesh->indices)
		if (index >= mesh->vertices.size())
		{
			context.Refuse("an index of audio geometry is out of range");
			break;
		}

	return mesh;
}

std::vector<SceneTableType> CreateEngineSceneTables()
{
	// each before those which refer to it
	return
	{
		SceneTables::Create<MeshGeometryTable>(),
		SceneTables::Create<DecalImageTable>(),
		SceneTables::Create<DecalMaterialTable>(),
		SceneTables::Create<FoliageFieldTable>(),
		SceneTables::Create<RenderTextureTable>(),
		SceneTables::Create<MaterialTextureTable>(),
		SceneTables::Create<SurfaceMaterialTable>(),
		SceneTables::Create<AudioClipTable>(),
		SceneTables::Create<AudioMeshTable>(),
		SceneTables::Create<TerrainTileTable>(),
		SceneTables::Create<HeightFieldTable>(),
		SceneTables::Create<FoliageKindTable>(),
		SceneTables::Create<PaintedFoliageTable>()
	};
}

std::vector<ComponentType> CreateTableComponentTypes()
{
	return { CreateDecalType(), CreateFoliageType(), CreateRenderTargetType(), CreateAudioSourceType(), CreateAudioGeometryType(),
		CreateTerrainComponentType(), CreatePaintedFoliageComponentType() };
}
