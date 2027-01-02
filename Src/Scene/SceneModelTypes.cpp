#include "SceneModelTypes.h"

#include "Animation/AnimationSets.h"
#include "Macros/ErrorMacros.h"

#include "ComponentTypes.h"
#include "MeshReplacement.h"
#include "PreparationNeeds.h"
#include "SceneMeshTables.h"
#include "SceneModelLoad.h"

#include "Components/JointAttachmentComponent.h"
#include "Components/MeshComponent.h"
#include "Components/MeshSourceComponent.h"
#include "Components/ModelComponent.h"
#include "Components/SkinComponent.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <initializer_list>

namespace
{
	using SceneModelTypes::SavedAnimator;
	using SceneModelTypes::SavedClip;
	using SceneModelTypes::SavedPlayback;
	using SceneModelTypes::SavedRamp;
	using SceneModelTypes::FindNode;
	using SceneModelTypes::FindJoint;
	using SceneModelTypes::FindClip;
	using SceneModelTypes::SaveAnimator;
	using SceneModelTypes::RestoreAnimator;

	struct SavedModel
	{
		AssetPath model;
		float importScale = 1.0f;
		std::string nodeName;
	};

	struct SavedMeshSource
	{
		MeshSourceType type = MeshSourceType::Primitive;
		PrimitiveDescription primitive;
		AssetPath model;
		float importScale = 1.0f;
		std::uint32_t node = 0;
		std::string nodeName;
		std::uint32_t mesh = 0; // of Generated: into MeshGeometryTable
	};

	struct SavedMeshSources
	{
		std::vector<SavedMeshSource> meshes;
	};

	// the rest of a skin comes from the model
	struct SavedSkin
	{
		Entity animator;
	};

	struct SavedAttachment
	{
		Entity animator;
		std::uint32_t joint = 0;
		std::string jointName;
		DirectX::XMFLOAT4X4 offset = {};
	};
}

void Describe(EnumBuilder<MeshSourceType>& type)
{
	type.SetName("MeshSourceType");
	type.Value("Primitive", MeshSourceType::Primitive);
	type.Value("ModelMesh", MeshSourceType::ModelMesh);
	type.Value("LightSphere", MeshSourceType::LightSphere);
	type.Value("CameraFrustum", MeshSourceType::CameraFrustum);
	type.Value("Generated", MeshSourceType::Generated);
}

void Describe(EnumBuilder<AnimationLayerMode>& type)
{
	type.SetName("AnimationLayerMode");
	type.Value("Override", AnimationLayerMode::Override);
	type.Value("Additive", AnimationLayerMode::Additive);
}

void Describe(EnumBuilder<AdditiveReference>& type)
{
	type.SetName("AdditiveReference");
	type.Value("FirstFrame", AdditiveReference::FirstFrame);
	type.Value("BindPose", AdditiveReference::BindPose);
}

void Describe(EnumBuilder<JointOverrideType>& type)
{
	type.SetName("JointOverrideType");
	type.Value("Rotation", JointOverrideType::Rotation);
	type.Value("AimDirection", JointOverrideType::AimDirection);
	type.Value("AimTarget", JointOverrideType::AimTarget);
}

void Describe(EnumBuilder<JointOverrideSpace>& type)
{
	type.SetName("JointOverrideSpace");
	type.Value("Local", JointOverrideSpace::Local);
	type.Value("LocalAdditive", JointOverrideSpace::LocalAdditive);
	type.Value("Model", JointOverrideSpace::Model);
}

namespace SceneModelTypes
{
	void Describe(TypeBuilder<SavedClip>& type)
	{
		type.SetName("PlayingClip");
		type.Field("clip", &SavedClip::clip);
		type.Field("name", &SavedClip::name);
		type.Field("time", &SavedClip::time);
		type.Field("speed", &SavedClip::speed);
		type.Field("loop", &SavedClip::loop);
		type.Field("weight", &SavedClip::weight);
		type.Field("fadeStartWeight", &SavedClip::fadeStartWeight);
	}

	void Describe(TypeBuilder<SavedPlayback>& type)
	{
		type.SetName("ClipPlayback");
		type.Field("clips", &SavedPlayback::clips);
		type.Field("fadeTime", &SavedPlayback::fadeTime);
		type.Field("fadeElapsed", &SavedPlayback::fadeElapsed);
	}

	void Describe(TypeBuilder<SavedRamp>& type)
	{
		type.SetName("AnimationRamp");
		type.Field("value", &SavedRamp::value);
		type.Field("start", &SavedRamp::start);
		type.Field("target", &SavedRamp::target);
		type.Field("time", &SavedRamp::time);
		type.Field("elapsed", &SavedRamp::elapsed);
	}

	void Describe(TypeBuilder<SavedJointWeight>& type)
	{
		type.SetName("JointWeight");
		type.Field("joint", &SavedJointWeight::joint);
		type.Field("name", &SavedJointWeight::name);
		type.Field("weight", &SavedJointWeight::weight);
	}

	void Describe(TypeBuilder<SavedLayer>& type)
	{
		type.SetName("AnimationLayer");
		type.Field("name", &SavedLayer::name);
		type.Field("hasMask", &SavedLayer::hasMask);
		type.Field("mask", &SavedLayer::mask);
		type.Field("mode", &SavedLayer::mode);
		type.Field("reference", &SavedLayer::reference);
		type.Field("playback", &SavedLayer::playback);
		type.Field("weight", &SavedLayer::weight);
		type.Field("presence", &SavedLayer::presence);
	}

	void Describe(TypeBuilder<SavedOverride>& type)
	{
		type.SetName("JointOverride");
		type.Field("joint", &SavedOverride::joint);
		type.Field("jointName", &SavedOverride::jointName);
		type.Field("type", &SavedOverride::type);
		type.Field("space", &SavedOverride::space);
		type.Field("rotation", &SavedOverride::rotation);
		type.Field("axis", &SavedOverride::axis);
		type.Field("aim", &SavedOverride::aim);
		type.Field("maxAngle", &SavedOverride::maxAngle);
		type.Field("weight", &SavedOverride::weight);
	}

	void Describe(TypeBuilder<SavedAnimator>& type)
	{
		type.SetName("AnimatorComponent");
		type.Field("model", &SavedAnimator::model);
		type.Field("importScale", &SavedAnimator::importScale);
		type.Field("base", &SavedAnimator::base);
		type.Field("layers", &SavedAnimator::layers);
		type.Field("overrides", &SavedAnimator::overrides);
		type.Field("speed", &SavedAnimator::speed);
		type.Field("paused", &SavedAnimator::paused);
	}
}

namespace
{
	void Describe(TypeBuilder<SavedModel>& type)
	{
		type.SetName("ModelComponent");
		type.Field("model", &SavedModel::model);
		type.Field("importScale", &SavedModel::importScale);
		type.Field("nodeName", &SavedModel::nodeName);
	}

	void Describe(TypeBuilder<SavedMeshSource>& type)
	{
		type.SetName("MeshSource");
		type.Field("type", &SavedMeshSource::type);
		type.Field("primitive", &SavedMeshSource::primitive);
		type.Field("model", &SavedMeshSource::model);
		type.Field("importScale", &SavedMeshSource::importScale);
		type.Field("node", &SavedMeshSource::node);
		type.Field("nodeName", &SavedMeshSource::nodeName);
		type.Field("mesh", &SavedMeshSource::mesh);
	}

	void Describe(TypeBuilder<SavedMeshSources>& type)
	{
		type.SetName("MeshSourceComponent");
		type.Field("meshes", &SavedMeshSources::meshes);
	}

	void Describe(TypeBuilder<SavedSkin>& type)
	{
		type.SetName("SkinComponent");
		type.Field("animator", &SavedSkin::animator);
	}

	void Describe(TypeBuilder<SavedAttachment>& type)
	{
		type.SetName("JointAttachmentComponent");
		type.Field("animator", &SavedAttachment::animator);
		type.Field("joint", &SavedAttachment::joint);
		type.Field("jointName", &SavedAttachment::jointName);
		type.Field("offset", &SavedAttachment::offset);
	}

	template<class T>
	std::optional<std::uint32_t> FindNamed(const std::vector<T>& elements, std::uint32_t index, const std::string& name)
	{
		if (index < elements.size() && elements[index].name == name)
			return index;

		std::optional<std::uint32_t> found;

		for (std::uint32_t i = 0; i < elements.size(); i++)
			if (elements[i].name == name)
			{
				if (found)
					return std::nullopt;

				found = i;
			}

		return found;
	}

	void CheckNumbers(std::initializer_list<float> values)
	{
		for (const float value : values)
		{
			THROW_INTERNAL_ERROR_IF("A value of the animator is no number", !std::isfinite(value));
		}
	}

	SavedPlayback SavePlayback(const ClipPlayback::State& state, const AnimationSet& animations)
	{
		SavedPlayback saved;
		saved.fadeTime = state.fadeTime;
		saved.fadeElapsed = state.fadeElapsed;

		for (const ClipPlayback::PlayingClip& playing : state.clips)
			saved.clips.push_back({ playing.clip, animations.clips.at(playing.clip).name, playing.time, playing.speed, playing.loop, playing.weight, playing.fadeStartWeight });

		return saved;
	}

	ClipPlayback::State RestorePlayback(const SavedPlayback& saved, const AnimationSet& animations, std::vector<std::string>& missing)
	{
		CheckNumbers({ saved.fadeTime, saved.fadeElapsed });

		ClipPlayback::State state;
		state.fadeTime = saved.fadeTime;
		state.fadeElapsed = saved.fadeElapsed;

		bool hasNewest = false;

		for (const SavedClip& clip : saved.clips)
		{
			CheckNumbers({ clip.time, clip.speed, clip.weight, clip.fadeStartWeight });

			const std::optional<std::uint32_t> found = FindClip(animations, clip.clip, clip.name);

			hasNewest = found.has_value();

			if (!found)
			{
				missing.push_back("clip " + clip.name);
				continue;
			}

			const float time = std::clamp(clip.time, 0.0f, animations.clips[*found].duration);

			state.clips.push_back({ *found, time, clip.speed, clip.loop, clip.weight, clip.fadeStartWeight });
		}

		if (state.clips.size() == saved.clips.size())
			return state;

		if (state.clips.empty())
			return {};

		// the weights of those which are left sum to 1 again
		std::vector<ClipPlayback::PlayingClip>& clips = state.clips;

		if (state.fadeTime > 0.0f && hasNewest && clips.size() > 1)
		{
			const float progress = std::clamp(clips.back().weight, 0.0f, 1.0f);
			float total = 0.0f;

			for (size_t i = 0; i + 1 < clips.size(); i++)
				total += clips[i].fadeStartWeight;

			for (size_t i = 0; i + 1 < clips.size(); i++)
			{
				clips[i].fadeStartWeight = total > 0.0f ? clips[i].fadeStartWeight / total : 1.0f / static_cast<float>(clips.size() - 1);
				clips[i].weight = clips[i].fadeStartWeight * (1.0f - progress);
			}
		}
		else
		{
			state.fadeTime = 0.0f;

			float total = 0.0f;

			for (const ClipPlayback::PlayingClip& playing : clips)
				total += playing.weight;

			if (total > 0.0f)
			{
				for (ClipPlayback::PlayingClip& playing : clips)
					playing.weight /= total;
			}
			else
				clips.back().weight = 1.0f;
		}

		return state;
	}

	SavedRamp SaveRamp(const AnimatorComponent::Ramp& ramp)
	{
		return { ramp.value, ramp.start, ramp.target, ramp.time, ramp.elapsed };
	}

	AnimatorComponent::Ramp RestoreRamp(const SavedRamp& ramp)
	{
		CheckNumbers({ ramp.value, ramp.start, ramp.target, ramp.time, ramp.elapsed });

		return { ramp.value, ramp.start, ramp.target, ramp.time, ramp.elapsed };
	}

	ComponentType CreateModelType()
	{
		ComponentType type;
		type.name = GetType<SavedModel>().GetName();

		type.has = [](const Registry& registry, Entity entity) { return registry.Has<ModelComponent>(entity); };

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const ModelComponent& component = context.scene.GetRegistry().Get<ModelComponent>(entity);

				context.writer.Write(SavedModel{ context.assets.Save(component.filePath, AssetType::Model), component.importScale, component.nodeName });
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedModel saved;

				THROW_INTERNAL_ERROR_IF("A model component is damaged", !context.reader.Read(saved));

				context.scene.GetRegistry().Add<ModelComponent>(entity, ModelComponent{ context.models.ResolveModel(saved.model), saved.importScale, std::move(saved.nodeName) });
			};

		return type;
	}

	// a NaN would break the order of the sets
	bool IsScale(float scale)
	{
		return scale > 0.0f && std::isfinite(scale);
	}

	// meshes made by hand have no sources which fit them, the save reports those
	bool HasSources(const Registry& registry, Entity entity)
	{
		const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

		if (sources == nullptr)
			return false;

		return !registry.Has<MeshComponent>(entity) || MeshReplacement::GetMeshCount(registry, entity) == sources->meshes.size();
	}

	ComponentType CreateMeshSourceType()
	{
		ComponentType type;
		type.name = GetType<SavedMeshSources>().GetName();

		type.has = HasSources;

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				SavedMeshSources saved;

				for (const MeshSource& source : context.scene.GetRegistry().Get<MeshSourceComponent>(entity).meshes)
				{
					// in the field of model meshes, so that the format of the other sources stays as it was
					const std::uint32_t mesh = source.type == MeshSourceType::Generated ? context.tables.Add<MeshGeometryTable>(source.geometry) : source.mesh;

					saved.meshes.push_back({ source.type, source.primitive, context.assets.Save(source.path, AssetType::Model),
						source.importScale, source.node, source.nodeName, mesh });
				}

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedMeshSources saved;

				THROW_INTERNAL_ERROR_IF("Mesh sources are damaged", !context.reader.Read(saved));

				MeshSourceComponent component;
				component.meshes.reserve(saved.meshes.size());

				for (SavedMeshSource& source : saved.meshes)
				{
					const bool isModel = source.type == MeshSourceType::ModelMesh;

					component.meshes.push_back({ source.type, source.primitive, isModel ? context.models.ResolveModel(source.model) : std::string(),
						source.importScale, source.node, std::move(source.nodeName), source.mesh });

					if (source.type != MeshSourceType::Generated)
						continue;

					std::string problem = "it has no geometry";
					component.meshes.back().mesh = 0;

					if (source.mesh != SceneTables::noIndex)
					{
						const SceneTableEntry& entry = context.tables.Get<MeshGeometryTable>(source.mesh);

						component.meshes.back().geometry = std::static_pointer_cast<const MeshGeometry>(entry.object);
						problem = entry.problem;
					}

					// with graphics SceneModelLoad reports the mesh which it can't make
					if (component.meshes.back().geometry == nullptr && context.load.graphics == nullptr)
						context.Report(entity, "MeshSourceComponent", problem);
				}

				context.scene.GetRegistry().Add<MeshSourceComponent>(entity, std::move(component));
			};

		type.collect = [](ObjectReader& reader, PreparationNeeds& needs)
			{
				SavedMeshSources saved;

				THROW_INTERNAL_ERROR_IF("Mesh sources are damaged", !reader.Read(saved));

				for (SavedMeshSource& source : saved.meshes)
					if (source.type == MeshSourceType::ModelMesh && IsScale(source.importScale))
						needs.meshes.push_back({ needs.assets.Resolve(source.model, AssetType::Model), source.importScale, source.node,
							std::move(source.nodeName), source.mesh });
			};

		return type;
	}

	ComponentType CreateAnimatorType()
	{
		ComponentType type;
		type.name = GetType<SavedAnimator>().GetName();

		// others are reported by the save
		type.has = [](const Registry& registry, Entity entity)
			{
				const AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(entity);

				return animator != nullptr && animator->GetAnimations() != nullptr && AnimationSets::Find(*animator->GetAnimations()).has_value();
			};

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const AnimatorComponent& animator = context.scene.GetRegistry().Get<AnimatorComponent>(entity);
				const AnimationSets::Source source = *AnimationSets::Find(*animator.GetAnimations());

				SavedAnimator saved = SaveAnimator(animator.GetState(), *animator.GetAnimations());
				saved.model = context.assets.Save(source.path, AssetType::Model);
				saved.importScale = source.scale;

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedAnimator saved;

				THROW_INTERNAL_ERROR_IF("An animator is damaged", !context.reader.Read(saved));

				const std::string path = context.models.ResolveModel(saved.model);

				context.Try(entity, "AnimatorComponent", [&]()
					{
						THROW_INTERNAL_ERROR_IF("Import scale of the animations is out of range", !(saved.importScale > 0.0f && std::isfinite(saved.importScale)));

						const std::shared_ptr<const AnimationSet> animations = AnimationSets::Share(path, saved.importScale, [&]()
							{
								const std::shared_ptr<const ModelData> model = context.models.Require(path);

								THROW_INTERNAL_ERROR_IF(("The model has no skeleton: " + path).c_str(), !model->animations);

								return ScaleAnimationSet(*model->animations, saved.importScale);
							});

						std::vector<std::string> missing;

						AnimatorComponent animator(animations);
						animator.SetState(RestoreAnimator(saved, *animations, missing));

						context.scene.GetRegistry().Add<AnimatorComponent>(entity, std::move(animator));

						for (const std::string& what : missing)
							context.Report(entity, std::format("the {} of the AnimatorComponent", what), "the animations don't have it");
					});
			};

		type.collect = [](ObjectReader& reader, PreparationNeeds& needs)
			{
				SavedAnimator saved;

				THROW_INTERNAL_ERROR_IF("An animator is damaged", !reader.Read(saved));

				if (IsScale(saved.importScale))
					needs.animations.insert({ needs.assets.Resolve(saved.model, AssetType::Model), saved.importScale });
			};

		return type;
	}

	void AddSkin(ComponentLoadContext& context, Entity entity, Entity animator)
	{
		Registry& registry = context.scene.GetRegistry();
		const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

		THROW_INTERNAL_ERROR_IF("The entity has no mesh of a model", sources == nullptr);

		for (const MeshSource& source : sources->meshes)
		{
			if (source.type != MeshSourceType::ModelMesh)
				continue;

			const std::shared_ptr<const ModelData> model = context.models.Require(source.path);
			const std::optional<std::uint32_t> node = FindNode(*model, source.node, source.nodeName);

			if (!node)
				continue;

			const auto found = model->skins.find(*node);

			if (found == model->skins.end())
				continue;

			SkinData skin = ScaleSkin(found->second, source.importScale);

			// the animation would fail in a later frame
			if (const AnimatorComponent* component = registry.TryGet<AnimatorComponent>(animator); component != nullptr && component->GetAnimations() != nullptr)
				for (const SkinPaletteEntry& entry : skin.palette)
				{
					THROW_INTERNAL_ERROR_IF("The skin uses a joint which the animator doesn't have",
						entry.joint >= component->GetAnimations()->skeleton.GetJointCount());
				}

			SkinComponent component;
			component.animator = animator;
			component.palette = std::move(skin.palette);
			component.jointBounds = std::move(skin.jointBounds);

			registry.Add<SkinComponent>(entity, std::move(component));

			return;
		}

		THROW_INTERNAL_ERROR("The model has no skin for the meshes of the entity");
	}

	ComponentType CreateSkinType()
	{
		ComponentType type;
		type.name = GetType<SavedSkin>().GetName();

		// others are reported by the save
		type.has = [](const Registry& registry, Entity entity)
			{
				const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

				return registry.Has<SkinComponent>(entity) && sources != nullptr && HasSources(registry, entity)
					&& std::ranges::contains(sources->meshes, MeshSourceType::ModelMesh, &MeshSource::type);
			};

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				context.writer.Write(SavedSkin{ context.scene.GetRegistry().Get<SkinComponent>(entity).animator });
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedSkin saved;

				THROW_INTERNAL_ERROR_IF("A skin is damaged", !context.reader.Read(saved));

				// after the mesh sources and animators of all entities
				context.afterComponents.push_back([&context, entity, animator = saved.animator]()
					{
						context.Try(entity, "SkinComponent", [&]() { AddSkin(context, entity, animator); });
					});
			};

		return type;
	}

	ComponentType CreateAttachmentType()
	{
		ComponentType type;
		type.name = GetType<SavedAttachment>().GetName();

		type.has = [](const Registry& registry, Entity entity) { return registry.Has<JointAttachmentComponent>(entity); };

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const Registry& registry = context.scene.GetRegistry();
				const JointAttachmentComponent& attachment = registry.Get<JointAttachmentComponent>(entity);

				SavedAttachment saved;
				saved.animator = attachment.animator;
				saved.joint = attachment.joint;
				DirectX::XMStoreFloat4x4(&saved.offset, attachment.offset);

				if (const AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(attachment.animator))
					if (animator->GetAnimations() && attachment.joint < animator->GetAnimations()->skeleton.GetJointCount())
						saved.jointName = animator->GetAnimations()->skeleton.GetJoints()[attachment.joint].name;

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedAttachment saved;

				THROW_INTERNAL_ERROR_IF("A joint attachment is damaged", !context.reader.Read(saved));

				// after the animators of all entities
				context.afterComponents.push_back([&context, entity, saved]()
					{
						context.Try(entity, "JointAttachmentComponent", [&]()
							{
								Registry& registry = context.scene.GetRegistry();

								JointAttachmentComponent component;
								component.animator = saved.animator;
								component.joint = saved.joint;
								component.offset = DirectX::XMLoadFloat4x4(&saved.offset);

								const AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(saved.animator);

								if (animator != nullptr && animator->GetAnimations() != nullptr)
								{
									const std::optional<std::uint32_t> joint = FindJoint(animator->GetAnimations()->skeleton, saved.joint, saved.jointName);

									THROW_INTERNAL_ERROR_IF(("The animator has no joint " + saved.jointName).c_str(), !joint);

									component.joint = *joint;
								}

								registry.Add<JointAttachmentComponent>(entity, std::move(component));
							});
					});
			};

		return type;
	}
}

std::optional<std::uint32_t> SceneModelTypes::FindNode(const ModelData& model, std::uint32_t node, const std::string& name)
{
	return FindNamed(model.nodes, node, name);
}

std::optional<std::uint32_t> SceneModelTypes::FindJoint(const Skeleton& skeleton, std::uint32_t joint, const std::string& name)
{
	return FindNamed(skeleton.GetJoints(), joint, name);
}

std::optional<std::uint32_t> SceneModelTypes::FindClip(const AnimationSet& animations, std::uint32_t clip, const std::string& name)
{
	return FindNamed(animations.clips, clip, name);
}

SavedAnimator SceneModelTypes::SaveAnimator(const AnimatorComponent::State& state, const AnimationSet& animations)
{
	const std::vector<Joint>& joints = animations.skeleton.GetJoints();

	SavedAnimator saved;
	saved.base = SavePlayback(state.base, animations);
	saved.speed = state.speed;
	saved.paused = state.paused;

	for (const AnimatorComponent::LayerState& layer : state.layers)
	{
		SavedLayer& result = saved.layers.emplace_back();
		result.name = layer.name;
		result.hasMask = !layer.mask.IsEmpty();
		result.mode = layer.mode;
		result.reference = layer.reference;
		result.playback = SavePlayback(layer.playback, animations);
		result.weight = SaveRamp(layer.weight);
		result.presence = SaveRamp(layer.presence);

		const std::vector<float>& weights = layer.mask.GetWeights();

		for (std::uint32_t joint = 0; joint < weights.size(); joint++)
			if (weights[joint] != 0.0f)
				result.mask.push_back({ joint, joints[joint].name, weights[joint] });
	}

	for (const JointOverride& change : state.overrides)
		saved.overrides.push_back({ change.joint, joints.at(change.joint).name, change.type, change.space, change.rotation,
			change.axis, change.aim, change.maxAngle, change.weight });

	return saved;
}

AnimatorComponent::State SceneModelTypes::RestoreAnimator(const SavedAnimator& saved, const AnimationSet& animations, std::vector<std::string>& missing)
{
	const Skeleton& skeleton = animations.skeleton;

	CheckNumbers({ saved.speed });

	AnimatorComponent::State state;
	state.base = RestorePlayback(saved.base, animations, missing);
	state.speed = saved.speed;
	state.paused = saved.paused;

	// layers stay even without clips, since their indices are how they are used
	for (const SavedLayer& layer : saved.layers)
	{
		AnimatorComponent::LayerState& result = state.layers.emplace_back();
		result.name = layer.name;
		result.mode = layer.mode;
		result.reference = layer.reference;
		result.playback = RestorePlayback(layer.playback, animations, missing);
		result.weight = RestoreRamp(layer.weight);
		result.presence = RestoreRamp(layer.presence);

		if (!layer.hasMask)
			continue;

		std::vector<float> weights(skeleton.GetJointCount(), 0.0f);

		for (const SavedJointWeight& weight : layer.mask)
		{
			CheckNumbers({ weight.weight });

			if (const std::optional<std::uint32_t> joint = FindJoint(skeleton, weight.joint, weight.name))
				weights[*joint] = weight.weight;
			else
				missing.push_back("joint " + weight.name);
		}

		result.mask = BoneMask(std::move(weights));
	}

	for (const SavedOverride& change : saved.overrides)
	{
		CheckNumbers({ change.rotation.x, change.rotation.y, change.rotation.z, change.rotation.w, change.axis.x, change.axis.y, change.axis.z,
			change.aim.x, change.aim.y, change.aim.z, change.maxAngle, change.weight });

		const std::optional<std::uint32_t> joint = FindJoint(skeleton, change.joint, change.jointName);

		if (!joint)
		{
			missing.push_back("joint " + change.jointName);
			continue;
		}

		state.overrides.push_back({ *joint, change.type, change.space, change.rotation, change.axis, change.aim, change.maxAngle, change.weight });
	}

	return state;
}

std::vector<ComponentType> SceneModelTypes::Create()
{
	std::vector<ComponentType> types;
	types.push_back(CreateModelType());
	types.push_back(CreateMeshSourceType());
	types.push_back(CreateAnimatorType());
	types.push_back(CreateSkinType());
	types.push_back(CreateAttachmentType());

	return types;
}
