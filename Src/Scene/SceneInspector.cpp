#include "SceneInspector.h"

#include "Scene.h"
#include "LightSphereMesh.h"
#include "LightInspector.h"
#include "ParticleInspector.h"
#include "EnvironmentInspector.h"
#include "PostProcessInspector.h"
#include "WorldInspector.h"
#include "UpscalingInspector.h"
#include "RenderTechnique.h"

#include "Components/AnimatorComponent.h"
#include "Components/AudioSourceComponent.h"
#include "Scene/Components/AudioGeometryComponent.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Components/CameraComponent.h"
#include "Components/FreeCameraComponent.h"
#include "Components/HierarchyComponent.h"
#include "Components/LightSphereComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TransformComponent.h"

#include "Systems/MeshSystem.h"
#include "Systems/PhysicsSystem.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pix.h"

#include <imgui.h>

void SceneInspector::Draw(Graphics& graphics, Scene& scene)
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	START_CPU_EVENT(PIX_COLOR(0, 0, 255), "Scene hierarchy");

	if(ImGui::Begin("Scene Inspector"))
	{
		EnvironmentInspector::Draw(scene.GetEnvironment());
		PostProcessInspector::Draw(scene.GetPostProcess());
		UpscalingInspector::Draw(graphics, scene);

		if(ImGui::BeginTable("SceneInspectorTable", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			ImGui::TableNextColumn();
			ImGui::BeginChild("Hierarchy", ImVec2(0, 0), false);
			{
				DrawHierarchy(scene);
			}
			ImGui::EndChild();

			ImGui::TableNextColumn();
			ImGui::BeginChild("Inspector", ImVec2(0, 0), false);
			{
				if (scene.IsAlive(m_selected))
				{
					DrawTransformProperties(scene, m_selected);

					DrawPhysicsProperties(scene, m_selected);

					DrawAudioProperties(scene, m_selected);

					DrawAnimationProperties(scene, m_selected);

					ParticleInspector::Draw(scene, m_selected);

					WorldInspector::Draw(scene, m_selected);

					ImGui::NewLine();

					DrawAdditionalProperties(graphics, scene, m_selected);

					ImGui::NewLine();

					DrawConstantBuffers(graphics, scene, m_selected);
				}
			}
			ImGui::EndChild();

			ImGui::EndTable();
		}
	}

	ImGui::End();

	END_CPU_EVENT();
}

Entity SceneInspector::GetSelected() const
{
	return m_selected;
}

void SceneInspector::DrawHierarchy(Scene& scene)
{
	if (m_rowsOutdated || m_rowsRevision != scene.GetHierarchyRevision())
		RebuildRows(scene);

	const Registry& registry = scene.GetRegistry();
	const float indentSpacing = ImGui::GetStyle().IndentSpacing; // the same as a tree push indents by

	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(m_rows.size()));

	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const HierarchyRow row = m_rows[static_cast<size_t>(i)];
			const Entity entity = row.entity;
			const bool isLeaf = registry.Get<HierarchyComponent>(entity).children.empty();
			const bool isExpanded = m_expanded.contains(entity);

			// rows are not nested in each other, so nothing is pushed which would have to be popped
			ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_NoTreePushOnOpen;

			if (m_selected == entity)
				flags |= ImGuiTreeNodeFlags_Selected;

			if (isLeaf)
				flags |= ImGuiTreeNodeFlags_Leaf;

			std::string label = scene.GetDisplayName(entity);

			if (scene.GetActiveCamera() == entity)
				label += " (Active)";

			const float indent = indentSpacing * static_cast<float>(row.depth);

			// ImGui indents by the default spacing when given 0
			if (row.depth > 0)
				ImGui::Indent(indent);

			ImGui::PushID(static_cast<int>(entity.GetHandle()));

			ImGui::SetNextItemOpen(isExpanded);
			ImGui::TreeNodeEx(label.c_str(), flags);

			if (ImGui::IsItemClicked())
				m_selected = m_selected == entity ? Entity{} : entity;

			// rows are rebuilt in the next frame, since the clipper is iterating over them now
			if (!isLeaf && ImGui::IsItemToggledOpen())
			{
				if (isExpanded)
					m_expanded.erase(entity);
				else
					m_expanded.insert(entity);

				m_rowsOutdated = true;
			}

			ImGui::PopID();

			if (row.depth > 0)
				ImGui::Unindent(indent);
		}
}

void SceneInspector::RebuildRows(Scene& scene)
{
	const Registry& registry = scene.GetRegistry();

	std::erase_if(m_expanded, [&](Entity entity) { return !registry.IsValid(entity); });

	m_rows.clear();

	for (const Entity root : scene.GetRootEntities())
		AppendRows(scene, root, 0);

	m_rowsRevision = scene.GetHierarchyRevision();
	m_rowsOutdated = false;
}

void SceneInspector::AppendRows(Scene& scene, Entity entity, unsigned int depth)
{
	m_rows.push_back({ entity, depth });

	if (!m_expanded.contains(entity))
		return;

	for (const Entity child : scene.GetRegistry().Get<HierarchyComponent>(entity).children)
		AppendRows(scene, child, depth + 1);
}

void SceneInspector::DrawTransformProperties(Scene& scene, Entity entity)
{
	Registry& registry = scene.GetRegistry();
	TransformComponent& transform = registry.Get<TransformComponent>(entity);

	const bool isCamera = registry.Has<CameraComponent>(entity);

	if (isCamera && ImGui::Button("Active"))
		scene.SetActiveCamera(entity);

	DirectX::XMFLOAT3 position = transform.GetPosition();
	bool positionChanged = false;

	ImGui::Text("Position");
	positionChanged |= ImGui::SliderFloat("x##position", &position.x, -100.0f, 100.0f);
	positionChanged |= ImGui::SliderFloat("y##position", &position.y, -100.0f, 100.0f);
	positionChanged |= ImGui::SliderFloat("z##position", &position.z, -100.0f, 100.0f);

	if (positionChanged)
		transform.SetPosition(position);

	if (isCamera)
	{
		FreeCameraComponent* freeCamera = registry.TryGet<FreeCameraComponent>(entity);

		if (freeCamera != nullptr)
		{
			ImGui::NewLine();
			ImGui::Text("Rotation");

			bool rotationChanged = false;
			rotationChanged |= ImGui::SliderFloat("pitch", &freeCamera->pitch, -100.0f, 100.0f);
			rotationChanged |= ImGui::SliderFloat("yaw", &freeCamera->yaw, -100.0f, 100.0f);

			if (rotationChanged)
				transform.SetEulerRotation({ freeCamera->pitch, freeCamera->yaw, 0.0f });
		}
	}
	else if (!registry.Has<PointLightComponent>(entity))
	{
		DirectX::XMFLOAT3 scale = transform.GetScale();
		bool scaleChanged = false;

		ImGui::NewLine();

		ImGui::Text("Scale");
		scaleChanged |= ImGui::SliderFloat("x##scale", &scale.x, 0.01f, 10.0f);
		scaleChanged |= ImGui::SliderFloat("y##scale", &scale.y, 0.01f, 10.0f);
		scaleChanged |= ImGui::SliderFloat("z##scale", &scale.z, 0.01f, 10.0f);

		if (scaleChanged)
			transform.SetScale(scale);
	}

	// the body would otherwise move the entity back
	if (positionChanged && registry.Has<PhysicsComponent>(entity))
	{
		DirectX::XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, transform.GetQuaternionRotation());

		PhysicsSystem::Teleport(registry, entity, position, rotation);
	}
}

void SceneInspector::DrawPhysicsProperties(Scene& scene, Entity entity)
{
	const PhysicsComponent* physics = scene.GetRegistry().TryGet<PhysicsComponent>(entity);

	if (physics == nullptr)
		return;

	const PhysicsBody& body = *physics->body;

	static constexpr const char* motionTypeNames[] = { "Static", "Kinematic", "Dynamic" };

	const DirectX::XMFLOAT3 velocity = body.GetLinearVelocity();
	const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);

	ImGui::NewLine();
	ImGui::Text("Physics body: %s", motionTypeNames[static_cast<int>(body.GetMotionType())]);
	ImGui::Text("Linear speed: %.2f m/s", speed);
	ImGui::Text("Layer: %u", body.GetLayer());
}

void SceneInspector::DrawAudioProperties(Scene& scene, Entity entity)
{
	Registry& registry = scene.GetRegistry();

	if (AudioSourceComponent* audio = registry.TryGet<AudioSourceComponent>(entity); audio != nullptr && audio->source != nullptr)
	{
		AudioSource& source = *audio->source;

		ImGui::NewLine();
		ImGui::PushID("AudioSource");
		ImGui::Text("Audio source: %s", source.IsPlaying() ? "playing" : "not playing");

		float volume = source.GetVolume();

		// clamped, since typed values could be negative, which the source doesn't accept
		if (ImGui::SliderFloat("Volume", &volume, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		{
			source.SetVolume(volume);
			audio->description.volume = volume;
		}

		ImGui::Text("Occlusion: %.2f", source.GetOcclusion());
		ImGui::Text("Path level: %.2f", source.GetPathLevel());

		int priority = source.GetPriority();
		if (ImGui::InputInt("Priority", &priority))
		{
			source.SetPriority(priority);
			audio->description.priority = priority;
		}

		ImGui::Text("Virtualized: %s", source.IsVirtualized() ? "yes" : "no");
		ImGui::Text("Spatial mode: %s", source.IsUsingCheapSpatial() ? "cheap (panning)" : "full");
		ImGui::PopID();
	}

	if (const AudioGeometryComponent* geometry = registry.TryGet<AudioGeometryComponent>(entity))
	{
		ImGui::NewLine();
		ImGui::Text("Audio geometry");
		ImGui::Text("Movable: %s", geometry->isMovable ? "yes" : "no");
		ImGui::Text(
			"Absorption (L/M/H): %.2f / %.2f / %.2f",
			geometry->material.absorption.x,
			geometry->material.absorption.y,
			geometry->material.absorption.z
		);
		ImGui::Text(
			"Transmission (L/M/H): %.3f / %.3f / %.3f",
			geometry->material.transmission.x,
			geometry->material.transmission.y,
			geometry->material.transmission.z
		);
	}

	if (AudioReverbVolumeComponent* reverb = registry.TryGet<AudioReverbVolumeComponent>(entity))
	{
		ImGui::NewLine();
		ImGui::PushID("AudioReverbVolume");
		ImGui::Text("Audio reverb volume");

		bool isEnabled = reverb->volume != nullptr ? reverb->volume->IsEnabled() : reverb->description.isEnabled;
		if (ImGui::Checkbox("Enabled", &isEnabled))
		{
			reverb->description.isEnabled = isEnabled;

			if (reverb->volume != nullptr)
				reverb->volume->SetEnabled(isEnabled);
		}

		float decayTime = reverb->volume != nullptr ? reverb->volume->GetDecayTime() : reverb->description.decayTime;
		if (ImGui::SliderFloat("Decay time", &decayTime, 0.05f, 15.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp))
		{
			reverb->description.decayTime = decayTime;

			if (reverb->volume != nullptr)
				reverb->volume->SetDecayTime(decayTime);
		}

		float damping = reverb->volume != nullptr ? reverb->volume->GetDamping() : reverb->description.damping;
		if (ImGui::SliderFloat("Damping", &damping, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		{
			reverb->description.damping = damping;

			if (reverb->volume != nullptr)
				reverb->volume->SetDamping(damping);
		}

		float wetMix = reverb->volume != nullptr ? reverb->volume->GetWetMix() : reverb->description.wetMix;
		if (ImGui::SliderFloat("Wet mix", &wetMix, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		{
			reverb->description.wetMix = wetMix;

			if (reverb->volume != nullptr)
				reverb->volume->SetWetMix(wetMix);
		}

		float reflectionsScale = reverb->volume != nullptr ? reverb->volume->GetReflectionsScale() : reverb->description.reflectionsScale;
		if (ImGui::SliderFloat("Reflections scale", &reflectionsScale, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		{
			reverb->description.reflectionsScale = reflectionsScale;

			if (reverb->volume != nullptr)
				reverb->volume->SetReflectionsScale(reflectionsScale);
		}

		int priority = reverb->volume != nullptr ? reverb->volume->GetPriority() : reverb->description.priority;
		if (ImGui::InputInt("Priority", &priority))
		{
			reverb->description.priority = priority;

			if (reverb->volume != nullptr)
				reverb->volume->SetPriority(priority);
		}

		ImGui::PopID();
	}
}

void SceneInspector::DrawAnimationProperties(Scene& scene, Entity entity)
{
	AnimatorComponent* animator = scene.GetRegistry().TryGet<AnimatorComponent>(entity);

	if (animator == nullptr || animator->GetAnimations() == nullptr)
		return;

	const std::vector<AnimationClip>& clips = animator->GetAnimations()->clips;

	const auto getName = [&](std::uint32_t clip)
		{
			return clips[clip].name.empty() ? "clip " + std::to_string(clip) : clips[clip].name;
		};

	ImGui::NewLine();
	ImGui::PushID("Animator");
	ImGui::Text("Animator: %zu clips, %s", clips.size(), animator->IsPlaying() ? "playing" : "not playing");

	bool isPaused = animator->IsPaused();

	if (ImGui::Checkbox("Paused", &isPaused))
		animator->SetPaused(isPaused);

	float speed = animator->GetSpeed();

	if (ImGui::SliderFloat("Speed", &speed, -2.0f, 2.0f, "%.2f"))
		animator->SetSpeed(speed);

	if (!animator->GetPlayingClips().empty())
	{
		const float duration = clips[animator->GetPlayingClips().back().clip].duration;
		float time = animator->GetTime();

		if (ImGui::SliderFloat("Time", &time, 0.0f, duration, "%.2f s", ImGuiSliderFlags_AlwaysClamp))
			animator->SetTime(time);
	}

	for (const AnimatorComponent::PlayingClip& playing : animator->GetPlayingClips())
		ImGui::Text("%s: %.2f s, weight %.2f", getName(playing.clip).c_str(), playing.time, playing.weight);

	for (std::uint32_t clip = 0; clip < clips.size(); clip++)
	{
		ImGui::PushID(static_cast<int>(clip));

		if (ImGui::Button(("Play " + getName(clip)).c_str()))
			animator->Play(clip, 0.3f);

		ImGui::PopID();
	}

	for (std::size_t i = 0; i < animator->GetLayers().size(); i++)
	{
		const AnimatorComponent::Layer& layer = animator->GetLayers()[i];

		ImGui::PushID(static_cast<int>(i + clips.size()));
		ImGui::Text("Layer %s (%s): %s", layer.name.c_str(), layer.mode == AnimationLayerMode::Additive ? "additive" : "override",
			layer.playback.GetClips().empty() ? "nothing" : getName(layer.playback.GetClips().back().clip).c_str());

		float weight = layer.weight.value;

		if (ImGui::SliderFloat("Weight", &weight, 0.0f, 1.0f, "%.2f"))
			animator->SetLayerWeight(i, weight);

		ImGui::PopID();
	}

	const char* const spaces[] = { "local", "local additive", "model" };

	for (const JointOverride& change : animator->GetJointOverrides())
		ImGui::Text("%s: %s, weight %.2f", animator->GetAnimations()->skeleton.GetJoints()[change.joint].name.c_str(),
			change.type == JointOverrideType::Rotation ? spaces[static_cast<int>(change.space)] : "aim", change.weight);

	ImGui::PopID();
}

void SceneInspector::DrawAdditionalProperties(Graphics& graphics, Scene& scene, Entity entity)
{
	Registry& registry = scene.GetRegistry();

	if (CameraComponent* camera = registry.TryGet<CameraComponent>(entity))
	{
		if (FreeCameraComponent* freeCamera = registry.TryGet<FreeCameraComponent>(entity))
		{
			ImGui::Text("Conveniency Options:");
			ImGui::SliderFloat("Sensivity", &freeCamera->sensitivity, 0.01f, 1.0f, "%.2f");
			ImGui::SliderFloat("Speed", &freeCamera->speed, 1.0f, 1440.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("FastSpeed", &freeCamera->fastSpeed, freeCamera->speed, freeCamera->speed + 2880.0f, "%.1f", ImGuiSliderFlags_Logarithmic);

			ImGui::NewLine();
		}

		CameraSettings& settings = camera->settings;

		ImGui::Text("View Options:");
		ImGui::SliderAngle("Fov", &settings.fovAngleY, 1.0f, 179.0f);
		ImGui::SliderFloat("AspectRatio", &settings.aspectRatio, 0.1f, 2.0f);
		ImGui::SliderFloat("NearZ", &settings.nearZ, 0.001f, 100.0f);
		ImGui::SliderFloat("FarZ", &settings.farZ, settings.nearZ + 0.01f, 800.0f);
		ImGui::SliderAngle("View model Fov", &settings.viewModelFovAngleY, 1.0f, 179.0f);
	}

	LightInspector::Draw(registry, entity);

	if (LightSphereComponent* lightSphere = registry.TryGet<LightSphereComponent>(entity))
	{
		MeshComponent* mesh = registry.TryGet<MeshComponent>(entity);

		static constexpr unsigned int minTesselationVal = 3;
		static constexpr unsigned int maxTesselationVal = 64;

		bool changed = false;

		ImGui::Text("Mesh Propeties");
		changed |= ImGui::SliderFloat("diameter", &lightSphere->diameter, 0.1f, 10.0f);
		changed |= ImGui::SliderScalar("tesselation", ImGuiDataType_U32, &lightSphere->tesselation, &minTesselationVal, &maxTesselationVal);

		if (changed && mesh != nullptr)
		{
			LightSphereMesh::UpdateGeometry(graphics, mesh->meshes.front(), *lightSphere);
			MeshSystem::UpdateBoundingBox(*mesh);
		}
	}
}

void SceneInspector::DrawConstantBuffers(Graphics& graphics, Scene& scene, Entity entity)
{
	MeshComponent* mesh = scene.GetRegistry().TryGet<MeshComponent>(entity);

	if (mesh == nullptr)
		return;

	for (Mesh& part : mesh->meshes)
	{
		ImGui::Separator();

		for (RenderTechnique& technique : part.GetTechniques())
		{
			std::string techniqueNodeName = "Technique: " + std::to_string(static_cast<int>(technique.GetType()));

			if (ImGui::TreeNodeEx(
				techniqueNodeName.c_str(),
				ImGuiTreeNodeFlags_DefaultOpen
			))
			{
				for (RenderGraphicsGeometryStep& step : technique.GetSteps())
				{
					std::string stepNodeName = "Step: " + step.GetName();

					if (ImGui::TreeNodeEx(
						stepNodeName.c_str(),
						ImGuiTreeNodeFlags_DefaultOpen
					))
					{
						step.DrawConstantBuffers(graphics);

						ImGui::TreePop();
					}

				}

				ImGui::TreePop();
			}
		}
	}
}
