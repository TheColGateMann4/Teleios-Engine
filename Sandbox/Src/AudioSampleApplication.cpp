#include "AudioSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "System/ContentPaths.h"

#include <imgui.h>

#include <random>

namespace
{
	void EffectCheckbox(const char* name, AudioEffect& effect)
	{
		bool isEnabled = effect.IsEnabled();

		if (ImGui::Checkbox(name, &isEnabled))
			effect.SetEnabled(isEnabled);
	}

	template<class Set>
	void EffectSlider(const char* name, float value, float minimum, float maximum, const Set& set, ImGuiSliderFlags flags = 0)
	{
		if (ImGui::SliderFloat(name, &value, minimum, maximum, "%.3f", flags | ImGuiSliderFlags_AlwaysClamp))
			set(value);
	}

	constexpr float earHeight = 1.7f;

	constexpr float flightRadius = 4.0f;
	constexpr float flightSpeed = 0.8f; // radians per second

	const DirectX::XMFLOAT3 wallStart = { -10.0f, 2.0f, 4.0f };
	constexpr float wallTravel = 10.0f; // along +Z
	constexpr float wallMoveTime = 3.0f;

	constexpr float tunnelX = 14.0f;
	constexpr float tunnelStartZ = -4.0f;
	constexpr float tunnelLength = 30.0f;
	constexpr float tunnelWidth = 4.0f;
	constexpr float tunnelHeight = 3.5f;

	constexpr float roomZ = 20.0f;
	constexpr float roomWidth = 7.0f;
	constexpr float roomDepth = 6.0f;
	constexpr float roomHeight = 3.2f;

	// only the oldest light is shaded, so the one light is taken along into the closed places
	const DirectX::XMFLOAT3 skyLightPosition = { -2.0f, 16.0f, 2.0f };
	const DirectX::XMFLOAT3 skyLightColor = { 220.0f, 206.0f, 190.0f };
	const DirectX::XMFLOAT3 tunnelLightColor = { 9.0f, 8.0f, 7.0f };
	const DirectX::XMFLOAT3 roomLightPosition = { 0.0f, 2.8f, roomZ };
	const DirectX::XMFLOAT3 roomLightColor = { 10.0f, 8.5f, 6.5f };

	struct Place
	{
		const char* name;
		DirectX::XMFLOAT3 position;
		float yaw;
	};

	// in the order of PlaceType
	const Place places[] =
	{
		{ "open", { 0.0f, earHeight, 0.0f }, 0.0f },
		{ "wall", { -6.0f, earHeight, wallStart.z }, -DirectX::XM_PIDIV2 },
		{ "tunnel", { tunnelX, earHeight, tunnelStartZ - 3.0f }, 0.0f },
		{ "room", { 0.0f, earHeight, roomZ - 7.0f }, 0.0f }
	};

	// in the order of SoundType
	constexpr const char* soundNames[] = { "Flying ticks", "Noise behind the wall", "Pulses in the tunnel", "Notes in the room" };

	const std::string soundDirectory = "Assets/Audio/";

	constexpr unsigned int clipSampleRate = 48000;

	// fades both ends of a sound, so it starts and ends without a click
	float Envelope(size_t sample, size_t sampleCount)
	{
		constexpr size_t fadeLength = clipSampleRate / 200;
		const size_t fromEnd = std::min(sample, sampleCount - 1 - sample);

		return fromEnd >= fadeLength ? 1.0f : float(fromEnd) / float(fadeLength);
	}

	// short bursts of noise, which are the easiest to point at. Smoothing from 0 to below 1 makes them duller
	std::shared_ptr<AudioClip> CreateNoiseClip(AudioSystem& audio, unsigned int burstCount, float burstSpacing, float burstLength, float period, float smoothing)
	{
		std::vector<float> samples(size_t(period * clipSampleRate), 0.0f);

		std::minstd_rand random(1);
		std::uniform_real_distribution<float> distribution(-0.7f, 0.7f);
		float value = 0.0f;

		const size_t burstSamples = size_t(burstLength * clipSampleRate);

		for (unsigned int burst = 0; burst < burstCount; burst++)
		{
			const size_t start = size_t(float(burst) * burstSpacing * clipSampleRate);

			for (size_t i = 0; i < burstSamples && start + i < samples.size(); i++)
			{
				value = smoothing * value + (1.0f - smoothing) * distribution(random);
				samples[start + i] = value * Envelope(i, burstSamples);
			}
		}

		return audio.CreateClip(samples, 1, clipSampleRate);
	}

	// a few noise bursts milliseconds apart, which die away quickly, then silence until the next one
	std::shared_ptr<AudioClip> CreateClapClip(AudioSystem& audio, float period)
	{
		struct Burst
		{
			float start;
			float decay; // time to fall to a third
			float amplitude;
		};

		constexpr Burst bursts[] = { { 0.0f, 0.002f, 0.6f }, { 0.009f, 0.002f, 0.7f }, { 0.019f, 0.002f, 0.8f }, { 0.028f, 0.018f, 0.9f } };
		constexpr float attack = 0.0005f;
		constexpr float decayCount = 6.0f; // inaudible after this many

		std::vector<float> samples(size_t(period * clipSampleRate), 0.0f);

		std::minstd_rand random(2);
		std::uniform_real_distribution<float> distribution(-1.0f, 1.0f);

		for (const Burst& burst : bursts)
		{
			const size_t start = size_t(burst.start * clipSampleRate);
			const size_t burstSamples = size_t(burst.decay * decayCount * clipSampleRate);

			for (size_t i = 0; i < burstSamples && start + i < samples.size(); i++)
			{
				const float time = float(i) / float(clipSampleRate);

				samples[start + i] += burst.amplitude * std::min(1.0f, time / attack) * std::exp(-time / burst.decay) * distribution(random);
			}
		}

		for (float& sample : samples)
			sample = std::clamp(sample, -1.0f, 1.0f);

		return audio.CreateClip(samples, 1, clipSampleRate);
	}

	// soft ticks of noise with a sharp start, the first of four stronger. Their high frequencies are easy to place, also above and behind
	std::shared_ptr<AudioClip> CreateTickClip(AudioSystem& audio)
	{
		constexpr unsigned int tickCount = 4;
		constexpr float spacing = 0.25f;
		constexpr float attack = 0.0005f;
		constexpr float decay = 0.012f;

		std::vector<float> samples(size_t(tickCount * spacing * clipSampleRate), 0.0f);

		std::minstd_rand random(3);
		std::uniform_real_distribution<float> distribution(-1.0f, 1.0f);

		for (unsigned int tick = 0; tick < tickCount; tick++)
		{
			const size_t start = size_t(float(tick) * spacing * clipSampleRate);
			const size_t tickSamples = size_t(decay * 8.0f * clipSampleRate);
			const float amplitude = tick == 0 ? 0.6f : 0.4f;

			for (size_t i = 0; i < tickSamples && start + i < samples.size(); i++)
			{
				const float time = float(i) / float(clipSampleRate);

				samples[start + i] = amplitude * std::min(1.0f, time / attack) * std::exp(-time / decay) * distribution(random);
			}
		}

		return audio.CreateClip(samples, 1, clipSampleRate);
	}

	// notes with harmonics which fade out, followed by a rest. Each starts with a short burst of noise, which gives the direction
	std::shared_ptr<AudioClip> CreateNoteClip(AudioSystem& audio, std::initializer_list<float> frequencies, float noteLength, float rest)
	{
		const size_t noteSamples = size_t(noteLength * clipSampleRate);
		std::vector<float> samples;

		std::minstd_rand random(4);
		std::uniform_real_distribution<float> distribution(-0.25f, 0.25f);

		for (const float frequency : frequencies)
			for (size_t i = 0; i < noteSamples; i++)
			{
				const float time = float(i) / float(clipSampleRate);
				const float phase = DirectX::XM_2PI * frequency * time;

				const float tone = std::sin(phase) + 0.5f * std::sin(2.0f * phase) + 0.3f * std::sin(3.0f * phase) + 0.2f * std::sin(5.0f * phase);

				const float click = distribution(random) * std::exp(-time / 0.004f) * std::min(1.0f, time / 0.0005f);

				samples.push_back(0.3f * tone * std::exp(-6.0f * time) * Envelope(i, noteSamples) + click);
			}

		samples.resize(samples.size() + size_t(rest * clipSampleRate), 0.0f);

		return audio.CreateClip(samples, 1, clipSampleRate);
	}
}

void AudioSampleApplication::InitializeScene()
{
	EntityFactory::CreateCamera(graphics, scene, places[place_open].position);
	m_lamp = EntityFactory::CreatePointLight(graphics, scene, skyLightPosition, skyLightColor);

	CreateMaterials();
	CreateAudioObjects();

	AddBlock("Ground", "audioGround", { 50.0f, 1.0f, 60.0f }, { 0.0f, -0.5f, 10.0f }, AudioMaterial::Generic());

	CreateWall();
	CreateTunnel();
	CreateRoom();
	CreateSounds();
	CreateClap();
	AddSystems();

	// the others are switched on by their keys, so it isn't a mess at the start
	GetSource(sound_flying)->Play();
	GetSource(sound_wall)->Play();
}

void AudioSampleApplication::CreateMaterials()
{
	const auto add = [this](const char* name, DirectX::XMFLOAT3 color, float roughness, float metalness)
		{
			scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness));
		};

	add("audioGround", { 0.3f, 0.36f, 0.3f }, 0.9f, 0.0f);
	add("audioConcrete", { 0.55f, 0.55f, 0.57f }, 0.85f, 0.0f);
	add("audioMovingWall", { 0.7f, 0.3f, 0.12f }, 0.8f, 0.0f);
	add("audioWood", { 0.45f, 0.26f, 0.1f }, 0.6f, 0.0f);
	add("audioFlying", { 1.0f, 0.72f, 0.25f }, 0.4f, 0.6f);
	add("audioWallSound", { 0.95f, 0.15f, 0.1f }, 0.3f, 0.6f);
	add("audioTunnelSound", { 0.05f, 0.75f, 0.75f }, 0.4f, 0.0f);
	add("audioRoomSound", { 0.1f, 0.3f, 0.8f }, 0.4f, 0.0f);
}

void AudioSampleApplication::CreateAudioObjects()
{
	m_effectsBus = audio->CreateBus("Effects");
	m_musicBus = audio->CreateBus("Music");

	// effects of the whole mix on the master bus, switched on in the panel
	{
		m_lowPass = std::make_shared<AudioLowPassEffect>(1000.0f);
		m_highPass = std::make_shared<AudioHighPassEffect>(500.0f);
		m_compressor = std::make_shared<AudioCompressorEffect>(-20.0f, 4.0f, 0.01f, 0.2f, 6.0f);
		m_distortion = std::make_shared<AudioDistortionEffect>(4.0f, 0.5f);

		const std::shared_ptr<AudioEffect> effects[] = { m_lowPass, m_highPass, m_compressor, m_distortion };

		for (const std::shared_ptr<AudioEffect>& effect : effects)
		{
			effect->SetEnabled(false);
			audio->GetMasterBus().AddEffect(effect);
		}
	}

	// files played as they are, for comparing the formats
	{
		AudioSourceDescription description;
		description.isSpatial = false;
		description.bus = m_musicBus.get();

		m_fileSources[file_wav] = audio->CreateSource(audio->LoadClip(ContentPaths::ResolveAsset(soundDirectory + "Melody.wav")), description);
		m_fileSources[file_flac] = audio->CreateSource(audio->LoadClip(ContentPaths::ResolveAsset(soundDirectory + "Melody.flac")), description);
		m_fileSources[file_mp3] = audio->CreateSource(audio->LoadClip(ContentPaths::ResolveAsset(soundDirectory + "Melody.mp3"), AudioLoadMode::Stream), description);
	}
}

Entity AudioSampleApplication::AddBlock(const std::string& name, const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, const AudioMaterial& audioMaterial, bool isMovable)
{
	const Entity block = EntityFactory::CreateCube(graphics, scene, material, size, position, EntityFactory::noRotation, name);

	AudioMeshDescription description = PrimitiveMesh::GetAudioMesh(scene.GetRegistry().Get<PrimitiveComponent>(block).description, audioMaterial);
	description.isMovable = isMovable;

	scene.AddAudioGeometry(block, *audio, std::move(description));

	return block;
}

void AudioSampleApplication::CreateWall()
{
	m_wall = AddBlock("Moving wall", "audioMovingWall", { 0.5f, 4.0f, 8.0f }, wallStart, AudioMaterial::Concrete(), true);
}

void AudioSampleApplication::CreateTunnel()
{
	constexpr float thickness = 0.5f;
	constexpr float floorThickness = 0.1f;
	constexpr float centerZ = tunnelStartZ + tunnelLength / 2.0f;
	constexpr float outerWidth = tunnelWidth + 2.0f * thickness;
	constexpr float wallHeight = tunnelHeight + floorThickness;
	constexpr float wallOffset = (tunnelWidth + thickness) / 2.0f;

	const AudioMaterial concrete = AudioMaterial::Concrete();

	AddBlock("Tunnel floor", "audioConcrete", { tunnelWidth, floorThickness, tunnelLength }, { tunnelX, floorThickness / 2.0f, centerZ }, concrete);
	AddBlock("Tunnel left wall", "audioConcrete", { thickness, wallHeight, tunnelLength }, { tunnelX - wallOffset, wallHeight / 2.0f, centerZ }, concrete);
	AddBlock("Tunnel right wall", "audioConcrete", { thickness, wallHeight, tunnelLength }, { tunnelX + wallOffset, wallHeight / 2.0f, centerZ }, concrete);
	AddBlock("Tunnel roof", "audioConcrete", { outerWidth, thickness, tunnelLength }, { tunnelX, wallHeight + thickness / 2.0f, centerZ }, concrete);

	AudioReverbVolumeDescription reverbDescription;
	reverbDescription.halfExtents = { tunnelWidth / 2.0f, tunnelHeight / 2.0f, tunnelLength / 2.0f };
	reverbDescription.pose.position = { tunnelX, floorThickness + tunnelHeight / 2.0f, centerZ };
	reverbDescription.decayTime = 2.5f;
	reverbDescription.damping = 0.35f;
	reverbDescription.wetMix = 0.6f;
	reverbDescription.fadeDistance = 2.0f;
	reverbDescription.reflectionsScale = 0.0f;
	reverbDescription.isEnabled = false;

	m_tunnelReverbVolume = audio->CreateReverbVolume(reverbDescription);
}

void AudioSampleApplication::CreateRoom()
{
	constexpr float thickness = 0.2f;
	constexpr float floorThickness = 0.05f;
	constexpr float doorWidth = 1.4f;
	constexpr float doorHeight = 2.4f;

	// side walls span the whole depth, front and back walls fit between them
	constexpr float sideOffset = (roomWidth - thickness) / 2.0f;
	constexpr float innerWidth = roomWidth - 2.0f * thickness;
	constexpr float frontZ = roomZ - (roomDepth - thickness) / 2.0f;
	constexpr float backZ = roomZ + (roomDepth - thickness) / 2.0f;
	constexpr float frontWidth = (innerWidth - doorWidth) / 2.0f;
	constexpr float frontOffset = (doorWidth + frontWidth) / 2.0f;

	const AudioMaterial wood = AudioMaterial::Wood();

	AddBlock("Room floor", "audioWood", { roomWidth, floorThickness, roomDepth }, { 0.0f, floorThickness / 2.0f, roomZ }, wood);
	AddBlock("Room left wall", "audioWood", { thickness, roomHeight, roomDepth }, { -sideOffset, roomHeight / 2.0f, roomZ }, wood);
	AddBlock("Room right wall", "audioWood", { thickness, roomHeight, roomDepth }, { sideOffset, roomHeight / 2.0f, roomZ }, wood);
	AddBlock("Room back wall", "audioWood", { innerWidth, roomHeight, thickness }, { 0.0f, roomHeight / 2.0f, backZ }, wood);
	AddBlock("Room front wall left", "audioWood", { frontWidth, roomHeight, thickness }, { -frontOffset, roomHeight / 2.0f, frontZ }, wood);
	AddBlock("Room front wall right", "audioWood", { frontWidth, roomHeight, thickness }, { frontOffset, roomHeight / 2.0f, frontZ }, wood);
	AddBlock("Room door lintel", "audioWood", { doorWidth, roomHeight - doorHeight, thickness }, { 0.0f, (roomHeight + doorHeight) / 2.0f, frontZ }, wood);
	AddBlock("Room roof", "audioWood", { roomWidth, thickness, roomDepth }, { 0.0f, roomHeight + thickness / 2.0f, roomZ }, wood);
}

void AudioSampleApplication::CreateSounds()
{
	AddSound(sound_flying, "audioFlying", { flightRadius, 2.0f, 0.0f }, CreateTickClip(*audio), 1.0f, 40.0f);
	AddSound(sound_wall, "audioWallSound", { wallStart.x - 3.0f, 1.5f, wallStart.z }, CreateNoiseClip(*audio, 3, 0.2f, 0.07f, 1.2f, 0.0f), 2.0f, 35.0f);
	AddSound(sound_tunnel, "audioTunnelSound", { tunnelX, 1.5f, tunnelStartZ + 22.0f }, CreateNoiseClip(*audio, 2, 0.15f, 0.03f, 1.5f, 0.6f), 2.0f, 45.0f);
	AddSound(sound_room, "audioRoomSound", { -2.2f, 1.2f, roomZ + 1.8f }, CreateNoteClip(*audio, { 440.0f, 554.4f, 659.3f, 880.0f }, 0.25f, 0.8f), 1.0f, 30.0f);
}

void AudioSampleApplication::AddSound(SoundType type, const std::string& material, DirectX::XMFLOAT3 position, std::shared_ptr<AudioClip> clip, float minDistance, float maxDistance)
{
	m_sounds[type] = EntityFactory::CreateSphere(graphics, scene, material, 0.3f, position, EntityFactory::noRotation, soundNames[type]);

	AudioSourceDescription description;
	description.isLooping = true;
	description.minDistance = minDistance;
	description.maxDistance = maxDistance;
	description.bus = m_effectsBus.get();

	AddSoundEffects(*scene.AddAudioSource(m_sounds[type], *audio, std::move(clip), description).source);
}

void AudioSampleApplication::AddSoundEffects(AudioSource& source)
{
	const auto echo = std::make_shared<AudioEchoEffect>(0.35f, 0.4f, 0.35f);
	const auto reverb = std::make_shared<AudioReverbEffect>(2.0f, 0.5f, 0.3f);

	echo->SetEnabled(false);
	reverb->SetEnabled(false);
	source.AddEffect(echo);
	source.AddEffect(reverb);

	m_echoes.push_back(echo);
	m_reverbs.push_back(reverb);
}

void AudioSampleApplication::CreateClap()
{
	// it keeps sounding, so its reflections are simulated and every clap after the first one shows the room
	m_clap = scene.CreateEntity("Clap");
	scene.GetRegistry().Get<TransformComponent>(m_clap).SetPosition(places[place_open].position);

	AudioSourceDescription description;
	description.isLooping = true;
	description.bus = m_effectsBus.get();

	AddSoundEffects(*scene.AddAudioSource(m_clap, *audio, CreateClapClip(*audio, 2.0f), description).source);
}

void AudioSampleApplication::AddSystems()
{
	scene.AddSystem(UpdateStage::Normal, "Flying sound", [this](Scene&, float deltaTime) { UpdateFlyingSound(deltaTime); });
	scene.AddSystem(UpdateStage::Normal, "Moving wall", [this](Scene&, float deltaTime) { UpdateWall(deltaTime); });
	scene.AddSystem(UpdateStage::Late, "Lamp", [this](Scene&, float) { UpdateLamp(); });
	scene.AddSystem(UpdateStage::Late, "Clap", [this](Scene&, float) { UpdateClap(); });
}

void AudioSampleApplication::UpdateFlyingSound(float deltaTime)
{
	if (!scene.IsAlive(m_sounds[sound_flying]))
		return;

	m_flightTime += deltaTime;

	const float angle = flightSpeed * m_flightTime;

	scene.GetRegistry().Get<TransformComponent>(m_sounds[sound_flying]).SetPosition(
		{ flightRadius * std::cos(angle), 2.0f + 1.5f * std::sin(0.53f * m_flightTime), flightRadius * std::sin(angle) });
}

void AudioSampleApplication::UpdateWall(float deltaTime)
{
	const float target = m_isWallAway ? 1.0f : 0.0f;

	if (m_wallProgress == target || !scene.IsAlive(m_wall))
		return;

	const float step = deltaTime / wallMoveTime;

	m_wallProgress = m_isWallAway ? std::min(m_wallProgress + step, target) : std::max(m_wallProgress - step, target);

	// starts and stops gently
	const float eased = m_wallProgress * m_wallProgress * (3.0f - 2.0f * m_wallProgress);

	scene.GetRegistry().Get<TransformComponent>(m_wall).SetPosition({ wallStart.x, wallStart.y, wallStart.z + wallTravel * eased });
}

void AudioSampleApplication::UpdateLamp()
{
	Registry& registry = scene.GetRegistry();

	if (!scene.IsAlive(m_lamp))
		return;

	const DirectX::XMFLOAT3 camera = registry.Get<TransformComponent>(scene.GetActiveCamera()).GetPosition();

	DirectX::XMFLOAT3 position = skyLightPosition;
	DirectX::XMFLOAT3 color = skyLightColor;

	const bool isInTunnel = std::abs(camera.x - tunnelX) < tunnelWidth / 2.0f && camera.y < tunnelHeight
		&& camera.z > tunnelStartZ && camera.z < tunnelStartZ + tunnelLength;

	const bool isInRoom = std::abs(camera.x) < roomWidth / 2.0f && camera.y < roomHeight && std::abs(camera.z - roomZ) < roomDepth / 2.0f;

	if (isInTunnel)
	{
		position = { tunnelX, tunnelHeight - 0.3f, camera.z };
		color = tunnelLightColor;
	}
	else if (isInRoom)
	{
		position = roomLightPosition;
		color = roomLightColor;
	}

	TransformComponent& transform = registry.Get<TransformComponent>(m_lamp);
	const DirectX::XMFLOAT3 current = transform.GetPosition();

	if (current.x != position.x || current.y != position.y || current.z != position.z)
		transform.SetPosition(position);

	registry.Get<PointLightComponent>(m_lamp).color = color;
}

void AudioSampleApplication::UpdateClap()
{
	if (!scene.IsAlive(m_clap))
		return;

	Registry& registry = scene.GetRegistry();

	// at the listener, who is the active camera
	const DirectX::XMFLOAT3 camera = registry.Get<TransformComponent>(scene.GetActiveCamera()).GetPosition();

	TransformComponent& transform = registry.Get<TransformComponent>(m_clap);
	const DirectX::XMFLOAT3 current = transform.GetPosition();

	if (current.x != camera.x || current.y != camera.y || current.z != camera.z)
		transform.SetPosition(camera);
}

void AudioSampleApplication::OnUpdate(float deltaTime)
{
	HandleKeys();
	DrawPanel();
}

void AudioSampleApplication::HandleKeys()
{
	if (window.input.GetKeyDown(KEY_1))
		ToggleSound(sound_flying);
	else if (window.input.GetKeyDown(KEY_2))
		ToggleSound(sound_wall);
	else if (window.input.GetKeyDown(KEY_3))
		ToggleSound(sound_tunnel);
	else if (window.input.GetKeyDown(KEY_4))
		ToggleSound(sound_room);
	else if (window.input.GetKeyDown(KEY_5))
		ToggleFile(file_wav);
	else if (window.input.GetKeyDown(KEY_6))
		ToggleFile(file_flac);
	else if (window.input.GetKeyDown(KEY_7))
		ToggleFile(file_mp3);
	else if (window.input.GetKeyDown(KEY_O))
		m_isWallAway = !m_isWallAway;
	else if (window.input.GetKeyDown(KEY_C))
		ToggleClap();
	else if (window.input.GetKeyDown(KEY_T))
		JumpToNextPlace();
	else if (window.input.GetKeyDown(KEY_H))
		ToggleOutputMode();
}

void AudioSampleApplication::ToggleSound(SoundType type)
{
	AudioSource* source = GetSource(type);

	if (source == nullptr)
		return;

	// pausing fades out and lets the reverb ring, stopping would cut it
	if (source->IsPlaying())
		source->Pause();
	else
		source->Play();
}

void AudioSampleApplication::ToggleFile(FileType type)
{
	const bool wasPlaying = m_fileSources[type]->IsPlaying();

	// one at a time, so the formats can be compared
	for (const std::unique_ptr<AudioSource>& source : m_fileSources)
		source->Stop();

	if (!wasPlaying)
		m_fileSources[type]->Play();
}

void AudioSampleApplication::ToggleClap()
{
	if (!scene.IsAlive(m_clap))
		return;

	AudioSource& source = *scene.GetRegistry().Get<AudioSourceComponent>(m_clap).source;

	// stopping rewinds, so switching on starts with a clap
	if (source.IsPlaying())
		source.Stop();
	else
		source.Play();
}

void AudioSampleApplication::JumpToNextPlace()
{
	Registry& registry = scene.GetRegistry();

	m_place = static_cast<PlaceType>((m_place + 1) % place_count);

	const Place& place = places[m_place];
	const Entity camera = scene.GetActiveCamera();

	TransformComponent& transform = registry.Get<TransformComponent>(camera);
	transform.SetPosition(place.position);
	transform.SetEulerRotation({ 0.0f, place.yaw, 0.0f });

	// otherwise the next mouse movement would turn back
	if (FreeCameraComponent* freeCamera = registry.TryGet<FreeCameraComponent>(camera))
	{
		freeCamera->pitch = 0.0f;
		freeCamera->yaw = place.yaw;
	}

	// a jump is not movement, without this the pitch would bend
	scene.TeleportListener();
}

void AudioSampleApplication::ToggleOutputMode()
{
	audio->SetOutputMode(audio->GetOutputMode() == AudioOutputMode::Headphones ? AudioOutputMode::Speakers : AudioOutputMode::Headphones);
}

void AudioSampleApplication::SetReflections(bool enabled)
{
	m_hasReflections = enabled;

	const float volume = enabled ? 1.0f : 0.0f;

	scene.GetRegistry().ForEach<AudioSourceComponent>([&](Entity, AudioSourceComponent& component)
		{
			component.source->SetReflectionsVolume(volume);
		});
}

AudioSource* AudioSampleApplication::GetSource(SoundType type)
{
	if (!scene.IsAlive(m_sounds[type]))
		return nullptr;

	return scene.GetRegistry().Get<AudioSourceComponent>(m_sounds[type]).source.get();
}

void AudioSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 470.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(460.0f, 640.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Audio sample"))
	{
		ImGui::Text("1 2 3 4 - sounds on/off   O - move the wall");
		ImGui::Text("C - repeating clap on/off T - jump to the next place");
		ImGui::Text("5 6 7 - WAV / FLAC / MP3 files (no position)");
		ImGui::Text("H - headphones / speakers Esc - mouse look");
		ImGui::Text("W S A E Space Ctrl Shift - move the camera");
		ImGui::TextWrapped("To hear the room, switch the clap on: it repeats at your position, and every clap after the first one shows the echo of the place");
		ImGui::Separator();

		ImGui::Text("Sound device: %s", audio->HasDevice() ? "found" : "not found, nothing will be heard");
		ImGui::Text("Playing sources: %u", audio->GetPlayingSourceCount());
		ImGui::Text("Place of the last jump: %s", places[m_place].name);

		if (ImGui::RadioButton("Headphones", audio->GetOutputMode() == AudioOutputMode::Headphones))
			audio->SetOutputMode(AudioOutputMode::Headphones);

		ImGui::SameLine();

		if (ImGui::RadioButton("Speakers", audio->GetOutputMode() == AudioOutputMode::Speakers))
			audio->SetOutputMode(AudioOutputMode::Speakers);

		bool hasReflections = m_hasReflections;

		if (ImGui::Checkbox("Reflections", &hasReflections))
			SetReflections(hasReflections);

		ImGui::SameLine();
		ImGui::Checkbox("Wall moved away", &m_isWallAway);

		ImGui::SeparatorText("Volumes");

		for (AudioBus* bus : { &audio->GetMasterBus(), m_effectsBus.get(), m_musicBus.get() })
		{
			float volume = bus->GetVolume();

			if (ImGui::SliderFloat(bus->GetName().c_str(), &volume, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
				bus->SetVolume(volume);
		}

		float reflectionsVolume = audio->GetReflectionsVolume();

		if (ImGui::SliderFloat("Reflections##volume", &reflectionsVolume, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
			audio->SetReflectionsVolume(reflectionsVolume);

		AudioBus& masterBus = audio->GetMasterBus();
		const AudioBusPreset currentPreset = masterBus.GetPreset();

		ImGui::Text("Bus preset (master)");

		struct PresetOption
		{
			const char* label;
			AudioBusPreset preset;
		};

		constexpr PresetOption presetOptions[] =
		{
			{ "None", AudioBusPreset::None },
			{ "Underwater", AudioBusPreset::Underwater },
			{ "Deafened", AudioBusPreset::Deafened }
		};

		for (size_t i = 0; i < std::size(presetOptions); i++)
		{
			if (i > 0)
				ImGui::SameLine();

			if (ImGui::RadioButton(presetOptions[i].label, currentPreset == presetOptions[i].preset))
				masterBus.SetPreset(presetOptions[i].preset);
		}

		if (ImGui::Checkbox("Duck music under effects", &m_duckMusic))
		{
			if (m_duckMusic)
				m_musicBus->SetDucking(*m_effectsBus, AudioDuckingDescription{});
			else
				m_musicBus->RemoveDucking(*m_effectsBus);
		}

		if (m_tunnelReverbVolume != nullptr)
		{
			bool isEnabled = m_tunnelReverbVolume->IsEnabled();

			if (ImGui::Checkbox("Tunnel reverb override", &isEnabled))
				m_tunnelReverbVolume->SetEnabled(isEnabled);
		}

		ImGui::SeparatorText("Sounds");

		const DirectX::XMFLOAT3 camera = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera()).GetPosition();

		for (int i = 0; i < sound_count; i++)
		{
			const SoundType type = static_cast<SoundType>(i);
			AudioSource* source = GetSource(type);

			if (source == nullptr)
				continue;

			bool isPlaying = source->IsPlaying();

			ImGui::PushID(i);

			if (ImGui::Checkbox(soundNames[i], &isPlaying))
				ToggleSound(type);

			const DirectX::XMFLOAT3 position = scene.GetRegistry().Get<TransformComponent>(m_sounds[type]).GetPosition();
			const float distance = DirectX::XMVectorGetX(DirectX::XMVector3Length(
				DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&position), DirectX::XMLoadFloat3(&camera))));

			ImGui::Text("    distance %5.1f m    occlusion %.2f (1 is free)    path %.2f", distance, source->GetOcclusion(), source->GetPathLevel());

			ImGui::PopID();
		}

		DrawEffects();
	}

	ImGui::End();
}

void AudioSampleApplication::DrawEffects()
{
	DrawSoundEffects();

	ImGui::SeparatorText("Effects of the master bus");

	ImGui::PushID("lowPass");
	EffectCheckbox("Low-pass", *m_lowPass);
	EffectSlider("cutoff Hz", m_lowPass->GetCutoff(), 50.0f, 20000.0f, [this](float value) { m_lowPass->SetCutoff(value); }, ImGuiSliderFlags_Logarithmic);
	ImGui::PopID();

	ImGui::PushID("highPass");
	EffectCheckbox("High-pass", *m_highPass);
	EffectSlider("cutoff Hz", m_highPass->GetCutoff(), 20.0f, 10000.0f, [this](float value) { m_highPass->SetCutoff(value); }, ImGuiSliderFlags_Logarithmic);
	ImGui::PopID();

	ImGui::PushID("compressor");
	EffectCheckbox("Compressor", *m_compressor);
	EffectSlider("threshold dB", m_compressor->GetThreshold(), -60.0f, 0.0f, [this](float value) { m_compressor->SetThreshold(value); });
	EffectSlider("ratio", m_compressor->GetRatio(), 1.0f, 20.0f, [this](float value) { m_compressor->SetRatio(value); });
	EffectSlider("attack s", m_compressor->GetAttack(), 0.0f, 0.5f, [this](float value) { m_compressor->SetAttack(value); });
	EffectSlider("release s", m_compressor->GetRelease(), 0.0f, 2.0f, [this](float value) { m_compressor->SetRelease(value); });
	EffectSlider("makeup dB", m_compressor->GetMakeupGain(), 0.0f, 24.0f, [this](float value) { m_compressor->SetMakeupGain(value); });
	ImGui::PopID();

	ImGui::PushID("distortion");
	EffectCheckbox("Distortion", *m_distortion);
	EffectSlider("drive", m_distortion->GetDrive(), 0.1f, 30.0f, [this](float value) { m_distortion->SetDrive(value); });
	EffectSlider("mix", m_distortion->GetMix(), 0.0f, 1.0f, [this](float value) { m_distortion->SetMix(value); });
	ImGui::PopID();
}

void AudioSampleApplication::DrawSoundEffects()
{
	ImGui::SeparatorText("Echo and reverb of the sounds");

	if (m_echoes.empty() || m_reverbs.empty())
		return;

	// the controls show the first effect of each kind and set all of them
	const AudioEchoEffect& echo = *m_echoes.front();
	const AudioReverbEffect& reverb = *m_reverbs.front();

	const auto setEchoes = [this](const auto& set)
		{
			for (const std::shared_ptr<AudioEchoEffect>& effect : m_echoes)
				set(*effect);
		};

	const auto setReverbs = [this](const auto& set)
		{
			for (const std::shared_ptr<AudioReverbEffect>& effect : m_reverbs)
				set(*effect);
		};

	ImGui::PushID("echo");
	bool hasEcho = echo.IsEnabled();

	if (ImGui::Checkbox("Echo", &hasEcho))
		setEchoes([&](AudioEchoEffect& effect) { effect.SetEnabled(hasEcho); });

	EffectSlider("delay s", echo.GetDelay(), 0.001f, AudioEchoEffect::maxDelay, [&](float value) { setEchoes([&](AudioEchoEffect& effect) { effect.SetDelay(value); }); });
	EffectSlider("feedback", echo.GetFeedback(), 0.0f, 0.95f, [&](float value) { setEchoes([&](AudioEchoEffect& effect) { effect.SetFeedback(value); }); });
	EffectSlider("mix", echo.GetMix(), 0.0f, 1.0f, [&](float value) { setEchoes([&](AudioEchoEffect& effect) { effect.SetMix(value); }); });
	ImGui::PopID();

	ImGui::PushID("reverb");
	bool hasReverb = reverb.IsEnabled();

	if (ImGui::Checkbox("Reverb", &hasReverb))
		setReverbs([&](AudioReverbEffect& effect) { effect.SetEnabled(hasReverb); });

	EffectSlider("decay s", reverb.GetDecayTime(), 0.05f, 10.0f, [&](float value) { setReverbs([&](AudioReverbEffect& effect) { effect.SetDecayTime(value); }); });
	EffectSlider("damping", reverb.GetDamping(), 0.0f, 1.0f, [&](float value) { setReverbs([&](AudioReverbEffect& effect) { effect.SetDamping(value); }); });
	EffectSlider("mix", reverb.GetMix(), 0.0f, 1.0f, [&](float value) { setReverbs([&](AudioReverbEffect& effect) { effect.SetMix(value); }); });
	ImGui::PopID();
}
