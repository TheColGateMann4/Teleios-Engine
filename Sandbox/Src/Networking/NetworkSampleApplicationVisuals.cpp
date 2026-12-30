#include "NetworkSampleApplicationVisuals.h"

#include "Graphics/Core/Graphics.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/Scene.h"
#include "Scene/SceneLimits.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <imgui.h>

#include <random>

namespace
{
	constexpr unsigned int clipSampleRate = 48000;
	constexpr float soundsPerSecond = 10.0f;
	constexpr float soundBurst = 12.0f;
	constexpr std::size_t maxMarkers = 24;
	constexpr float lampIntensity = 6.0f;

	// the mixer is much slower in debug builds, where a few reflecting sources already make it drop out
#ifdef _DEBUG
	constexpr unsigned int maxReflectingSpeakers = 0;
	constexpr bool hasOneShotReflections = false;
#else
	constexpr unsigned int maxReflectingSpeakers = 6;
	constexpr bool hasOneShotReflections = true;
#endif

	// sound of the given length, made from a function of the time in seconds. Faded at both ends
	std::shared_ptr<AudioClip> CreateClip(AudioSystem& audio, float duration, const std::function<float(float)>& function)
	{
		std::vector<float> samples(static_cast<std::size_t>(duration * clipSampleRate));
		constexpr std::size_t fadeLength = clipSampleRate / 500;

		for (std::size_t i = 0; i < samples.size(); i++)
		{
			const std::size_t fromEnd = (std::min)(i, samples.size() - 1 - i);
			const float envelope = fromEnd >= fadeLength ? 1.0f : static_cast<float>(fromEnd) / static_cast<float>(fadeLength);

			samples[i] = std::clamp(function(static_cast<float>(i) / clipSampleRate), -1.0f, 1.0f) * envelope;
		}

		return audio.CreateClip(samples, 1, clipSampleRate);
	}

	float Tone(float frequency, float time)
	{
		return std::sin(DirectX::XM_2PI * frequency * time);
	}

	bool Project(const CameraComponent& camera, const DirectX::XMFLOAT3& position, ImVec2& screen)
	{
		const DirectX::XMVECTOR clip = DirectX::XMVector4Transform(DirectX::XMVectorSet(position.x, position.y, position.z, 1.0f), camera.view * camera.projection);
		const float w = DirectX::XMVectorGetW(clip);

		if (w <= 0.1f)
			return false;

		const ImVec2 size = ImGui::GetIO().DisplaySize;
		screen.x = (DirectX::XMVectorGetX(clip) / w * 0.5f + 0.5f) * size.x;
		screen.y = (0.5f - DirectX::XMVectorGetY(clip) / w * 0.5f) * size.y;

		return true;
	}

	// centered above the position. Text from the network is never used as a format string
	void DrawLabel(const CameraComponent& camera, const DirectX::XMFLOAT3& position, const std::string& text, ImU32 color, float offset = 0.0f)
	{
		ImVec2 screen;

		if (!Project(camera, position, screen))
			return;

		const char* pEnd = text.data() + text.size();
		const ImVec2 size = ImGui::CalcTextSize(text.data(), pEnd);
		const ImVec2 corner = { screen.x - size.x * 0.5f, screen.y - size.y - offset };

		ImDrawList* pDrawList = ImGui::GetBackgroundDrawList();
		pDrawList->AddRectFilled({ corner.x - 3.0f, corner.y - 1.0f }, { corner.x + size.x + 3.0f, corner.y + size.y + 1.0f }, IM_COL32(0, 0, 0, 140), 3.0f);
		pDrawList->AddText(corner, color, text.data(), pEnd);
	}

	ImU32 GetLabelColor(const DirectX::XMFLOAT3& color)
	{
		// brightened, dark player colors stay readable
		return ImGui::ColorConvertFloat4ToU32({ 0.4f + 0.6f * color.x, 0.4f + 0.6f * color.y, 0.4f + 0.6f * color.z, 1.0f });
	}
}

NetworkSampleApplicationVisuals::NetworkSampleApplicationVisuals(Graphics& graphics, Scene& scene, AudioSystem& audio)
	:
	m_graphics(graphics),
	m_scene(scene),
	m_audio(audio),
	m_soundBudget(soundBurst)
{
	// buses
	{
		m_speakersBus = audio.CreateBus("Speakers");
		m_effectsBus = audio.CreateBus("Effects");
		m_speakersBus->SetVolume(m_speakersVolume);
		m_effectsBus->SetVolume(m_effectsVolume);
		m_speakersBus->SetDucking(*m_effectsBus, {});
	}

	// clips
	{
		m_sounds[static_cast<std::size_t>(NetworkSampleSound::Beep)] = CreateClip(audio, 0.8f, [](float time)
			{
				return time < 0.15f ? 0.4f * Tone(880.0f, time) : 0.0f;
			});

		m_sounds[static_cast<std::size_t>(NetworkSampleSound::Clap)] = CreateClip(audio, 1.2f, [random = std::minstd_rand(2)](float time) mutable
			{
				std::uniform_real_distribution<float> distribution(-1.0f, 1.0f);
				return 0.8f * distribution(random) * std::exp(-time / 0.02f);
			});

		m_sounds[static_cast<std::size_t>(NetworkSampleSound::Chime)] = CreateClip(audio, 1.6f, [](float time)
			{
				return 0.25f * (Tone(660.0f, time) + Tone(990.0f, time) + 0.5f * Tone(1320.0f, time)) * std::exp(-4.0f * time);
			});

		m_shot = CreateClip(audio, 0.18f, [random = std::minstd_rand(5)](float time) mutable
			{
				std::uniform_real_distribution<float> distribution(-1.0f, 1.0f);
				return (0.5f * Tone(320.0f - 900.0f * time, time) + 0.3f * distribution(random)) * std::exp(-time / 0.05f);
			});

		m_hit = CreateClip(audio, 0.4f, [](float time)
			{
				return 0.3f * (Tone(523.0f, time) + Tone(1187.0f, time) + Tone(2011.0f, time)) * std::exp(-time / 0.07f);
			});
	}

	// reverb of the room behind the doorway
	{
		AudioReverbVolumeDescription description;
		description.halfExtents = { 6.0f, 2.5f, 3.0f };
		description.pose.position = { 0.0f, 2.0f, 11.4f };
		description.decayTime = 2.2f;
		description.damping = 0.35f;
		description.wetMix = 0.6f;
		description.fadeDistance = 1.5f;

		m_reverbVolume = audio.CreateReverbVolume(description);
	}
}

void NetworkSampleApplicationVisuals::OnEntityCreated(Scene& scene, Entity entity, const NetworkSampleObject& object)
{
	AddMesh(scene, entity, object.shape, object.color);

	switch (object.kind)
	{
		case NetworkSampleObjectKind::Ground:
		case NetworkSampleObjectKind::Wall:
		case NetworkSampleObjectKind::Ramp:
		case NetworkSampleObjectKind::Lift:
		{
			AudioMeshDescription description = PrimitiveMesh::GetAudioMesh(object.shape, AudioMaterial::Concrete());
			description.isMovable = object.kind == NetworkSampleObjectKind::Lift;
			scene.AddAudioGeometry(entity, m_audio, std::move(description));
			break;
		}

		case NetworkSampleObjectKind::Player:
		{
			// shows where the player looks, removed together with it
			PrimitiveDescription visor;
			visor.halfExtents = { 0.28f, 0.09f, 0.12f };

			const Entity child = scene.CreateEntity("visor");
			scene.GetRegistry().Get<TransformComponent>(child).SetPosition({ 0.0f, 0.5f, object.shape.radius });
			scene.SetParent(child, entity);
			AddMesh(scene, child, visor, { 0.05f, 0.05f, 0.05f });
			break;
		}

		case NetworkSampleObjectKind::Lamp:
		{
			// only the oldest light is shaded by the engine, this one is stored in the buffers but doesn't light anything yet
			if (scene.GetPointLightCount() < SceneLimits::maxPointLights)
				scene.GetRegistry().Add<PointLightComponent>(entity).color = { lampIntensity * object.color.x, lampIntensity * object.color.y, lampIntensity * object.color.z };

			break;
		}

		case NetworkSampleObjectKind::Speaker:
		{
			unsigned int reflecting = 0;

			scene.GetRegistry().ForEach<AudioSourceComponent>([&](Entity other, const AudioSourceComponent& component)
				{
					if (scene.IsAlive(other) && component.description.hasReflections)
						reflecting++;
				});

			AudioSourceDescription description;
			description.isLooping = true;
			description.minDistance = 1.5f;
			description.maxDistance = 30.0f;
			description.hasReflections = reflecting < maxReflectingSpeakers;
			description.bus = m_speakersBus.get();

			scene.AddAudioSource(entity, m_audio, m_sounds[static_cast<std::size_t>(object.sound)], description).source->Play();
			break;
		}

		case NetworkSampleObjectKind::Prop:
		case NetworkSampleObjectKind::Projectile:
		case NetworkSampleObjectKind::Count:
		default:
			break;
	}
}

void NetworkSampleApplicationVisuals::OnEffect(NetworkSampleEffectKind kind, const DirectX::XMFLOAT3& position, NetworkSampleSound sound, MachineId sender)
{
	const std::string machine = std::to_string(sender.value);

	switch (kind)
	{
		case NetworkSampleEffectKind::Shot:
			PlaySoundAt(m_shot, position);
			break;

		case NetworkSampleEffectKind::Hit:
			PlaySoundAt(m_hit, position);
			AddMarker(position, "hit by #" + machine, nullptr, 1.5f);
			break;

		case NetworkSampleEffectKind::Marker:
		{
			const DirectX::XMFLOAT3 color = { 1.0f, 0.1f, 0.8f };
			PlaySoundAt(m_sounds[static_cast<std::size_t>(sound)], position);
			AddMarker(position, "ping of #" + machine, &color, 6.0f);
			break;
		}

		case NetworkSampleEffectKind::Emote:
			PlaySoundAt(m_sounds[static_cast<std::size_t>(sound)], position);
			AddMarker(position, "\\o/ #" + machine, nullptr, 3.0f);
			break;

		case NetworkSampleEffectKind::Sound:
			PlaySoundAt(m_sounds[static_cast<std::size_t>(sound)], position);
			AddMarker(position, "sound of #" + machine, nullptr, 1.5f);
			break;

		case NetworkSampleEffectKind::Count:
		default:
			break;
	}
}

void NetworkSampleApplicationVisuals::OnChat(MachineId sender, const std::string&, const std::string& text)
{
	// long messages are only complete in the chat window
	m_bubbles[sender] = { text.size() > 48 ? text.substr(0, 45) + "..." : text, 6.0f };
}

void NetworkSampleApplicationVisuals::OnHighlight(Entity entity)
{
	std::erase_if(m_highlights, [entity](const auto& highlight) { return highlight.first == entity; });
	m_highlights.emplace_back(entity, 4.0f);
}

void NetworkSampleApplicationVisuals::Update(float deltaTime)
{
	m_soundBudget = (std::min)(soundBurst, m_soundBudget + soundsPerSecond * deltaTime);

	for (Marker& marker : m_markers)
	{
		marker.remaining -= deltaTime;

		if (marker.remaining <= 0.0f && m_scene.IsAlive(marker.entity))
			m_scene.DestroyEntity(marker.entity);
	}

	std::erase_if(m_markers, [](const Marker& marker) { return marker.remaining <= 0.0f; });

	for (auto& [machine, bubble] : m_bubbles)
		bubble.remaining -= deltaTime;

	std::erase_if(m_bubbles, [](const auto& entry) { return entry.second.remaining <= 0.0f; });

	for (auto& [entity, remaining] : m_highlights)
		remaining -= deltaTime;

	std::erase_if(m_highlights, [this](const auto& highlight) { return highlight.second <= 0.0f || !m_scene.IsAlive(highlight.first); });
}

void NetworkSampleApplicationVisuals::DrawLabels(const std::vector<NetworkSamplePlayerInfo>& players, const CameraComponent& camera)
{
	const float lineHeight = ImGui::GetTextLineHeightWithSpacing();

	for (const NetworkSamplePlayerInfo& player : players)
	{
		if (!m_scene.IsAlive(player.entity))
			continue;

		DirectX::XMFLOAT3 position = m_scene.GetRegistry().Get<TransformComponent>(player.entity).GetWorldPosition();
		position.y += 1.2f;

		std::string text = player.name + " #" + std::to_string(player.machine.value);

		if (player.score != 0)
			text += " (" + std::to_string(player.score) + ")";

		DrawLabel(camera, position, text, GetLabelColor(player.color));

		if (const auto bubble = m_bubbles.find(player.machine); bubble != m_bubbles.end())
			DrawLabel(camera, position, bubble->second.text, IM_COL32(255, 255, 255, 255), lineHeight);
	}

	for (const Marker& marker : m_markers)
		DrawLabel(camera, { marker.position.x, marker.position.y + 0.5f, marker.position.z }, marker.text, IM_COL32(255, 200, 255, 255));

	for (const auto& [entity, remaining] : m_highlights)
		if (m_scene.IsAlive(entity))
			DrawLabel(camera, m_scene.GetRegistry().Get<TransformComponent>(entity).GetWorldPosition(), ">> HIGHLIGHT <<", IM_COL32(255, 230, 40, 255));
}

void NetworkSampleApplicationVisuals::DrawAudioPanel()
{
	if (ImGui::SliderFloat("master", &m_masterVolume, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		m_audio.GetMasterBus().SetVolume(m_masterVolume);

	if (ImGui::SliderFloat("speakers", &m_speakersVolume, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		m_speakersBus->SetVolume(m_speakersVolume);

	if (ImGui::SliderFloat("effects", &m_effectsVolume, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		m_effectsBus->SetVolume(m_effectsVolume);

	if (ImGui::Checkbox("effects duck the speakers", &m_isDucking))
	{
		if (m_isDucking)
			m_speakersBus->SetDucking(*m_effectsBus, {});
		else
			m_speakersBus->RemoveDucking(*m_effectsBus);
	}

	if (ImGui::Checkbox("underwater preset", &m_isUnderwater))
		m_audio.GetMasterBus().SetPreset(m_isUnderwater ? AudioBusPreset::Underwater : AudioBusPreset::None);

	const AudioDebugStats stats = m_audio.GetDebugStats();
	ImGui::Text("playing sources: %u, device: %s", m_audio.GetPlayingSourceCount(), m_audio.HasDevice() ? "yes" : "none");

	if (ImGui::Button("test shot"))
		m_audio.PlayOneShot(m_shot, { .isSpatial = false, .bus = m_effectsBus.get() });

	ImGui::SameLine();

	if (ImGui::Button("test hit"))
		m_audio.PlayOneShot(m_hit, { .isSpatial = false, .bus = m_effectsBus.get() });

	ImGui::TextWrapped("Walls, ground and lift block and reflect sound. The space behind the doorway has a reverb volume. More details are in the Audio window of the engine.");
}

std::string NetworkSampleApplicationVisuals::GetMaterial(const DirectX::XMFLOAT3& color)
{
	// 7 steps of each channel give at most 343 materials, whatever comes over the network
	const auto round = [](float value) { return static_cast<int>(std::clamp(value, 0.0f, 1.0f) * 6.0f + 0.5f); };

	const int red = round(color.x);
	const int green = round(color.y);
	const int blue = round(color.z);

	const std::string name = "networkSample" + std::to_string(red) + std::to_string(green) + std::to_string(blue);

	if (m_materials.insert(name).second)
		m_scene.AddMaterial(name, Material::CreateColored(m_graphics, { red / 6.0f, green / 6.0f, blue / 6.0f }, 0.6f, 0.1f));

	return name;
}

void NetworkSampleApplicationVisuals::AddMesh(Scene& scene, Entity entity, const PrimitiveDescription& shape, const DirectX::XMFLOAT3& color)
{
	Registry& registry = scene.GetRegistry();

	registry.Add<PrimitiveComponent>(entity).description = shape;
	registry.Add<MaterialComponent>(entity).materials = { GetMaterial(color) };

	MeshComponent mesh;
	mesh.meshes.push_back(PrimitiveMesh::Build(m_graphics, entity, shape));
	registry.Add<MeshComponent>(entity, std::move(mesh));
}

void NetworkSampleApplicationVisuals::PlaySoundAt(const std::shared_ptr<AudioClip>& clip, const DirectX::XMFLOAT3& position)
{
	if (m_soundBudget < 1.0f)
		return;

	m_soundBudget -= 1.0f;

	AudioSourceDescription description;
	description.minDistance = 2.0f;
	description.maxDistance = 50.0f;
	description.hasReflections = hasOneShotReflections;
	description.bus = m_effectsBus.get();

	m_audio.PlayOneShot(clip, description, { .position = position });
}

void NetworkSampleApplicationVisuals::AddMarker(const DirectX::XMFLOAT3& position, std::string text, const DirectX::XMFLOAT3* pColor, float duration)
{
	if (m_markers.size() >= maxMarkers)
	{
		if (m_scene.IsAlive(m_markers.front().entity))
			m_scene.DestroyEntity(m_markers.front().entity);

		m_markers.erase(m_markers.begin());
	}

	Marker marker;
	marker.position = position;
	marker.text = std::move(text);
	marker.remaining = duration;

	if (pColor != nullptr)
	{
		PrimitiveDescription shape;
		shape.type = PrimitiveType::Pyramid;
		shape.halfExtents = { 0.15f, 0.3f, 0.15f };

		marker.entity = m_scene.CreateEntity("marker");
		m_scene.GetRegistry().Get<TransformComponent>(marker.entity).SetPosition({ position.x, position.y + 0.3f, position.z });
		AddMesh(m_scene, marker.entity, shape, *pColor);
	}

	m_markers.push_back(std::move(marker));
}
