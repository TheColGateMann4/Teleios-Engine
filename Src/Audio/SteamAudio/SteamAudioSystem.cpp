#include "SteamAudioSystem.h"
#include "Audio/AudioPathfinder.h"
#include "Audio/SteamAudio/SteamAudioClip.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Audio/SteamAudio/SteamAudioGeometry.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

using SteamAudioConversions::CheckStatus;

namespace
{
	void IPLCALL OnLog(IPLLogLevel level, const char* message)
	{
		OutputDebugStringA("[Steam Audio] ");
		OutputDebugStringA(message);
		OutputDebugStringA("\n");
	}

	void CheckOptions(const AudioSystemOptions& options)
	{
		THROW_INTERNAL_ERROR_IF("Audio sample rate has to be in range from 8000 to 192000", options.GetSampleRate() < 8000 || options.GetSampleRate() > 192000);
		THROW_INTERNAL_ERROR_IF("Audio frame size has to be in range from 64 to 8192", options.GetFrameSize() < 64 || options.GetFrameSize() > 8192);
		THROW_INTERNAL_ERROR_IF("Reflection ray count has to be in range from 1 to 65536", options.GetReflectionRayCount() < 1 || options.GetReflectionRayCount() > 65536);
		THROW_INTERNAL_ERROR_IF("Reflection bounce count has to be in range from 1 to 64", options.GetReflectionBounceCount() < 1 || options.GetReflectionBounceCount() > 64);
		THROW_INTERNAL_ERROR_IF("Reflection duration has to be in range from 0.1 to 10 seconds", !(options.GetReflectionDuration() >= 0.1f && options.GetReflectionDuration() <= 10.0f));
		THROW_INTERNAL_ERROR_IF("Reflecting source limit has to be at most 256", options.GetMaxReflectingSources() > 256);
		THROW_INTERNAL_ERROR_IF("Reflections volume has to be zero or positive", !(options.GetReflectionsVolume() >= 0.0f) || !std::isfinite(options.GetReflectionsVolume()));
		THROW_INTERNAL_ERROR_IF("Simulation thread count has to be in range from 1 to 64", options.GetSimulationThreadCount() < 1 || options.GetSimulationThreadCount() > 64);
	}
}

SteamAudioSystem::Context::~Context()
{
	iplHRTFRelease(&hrtf);
	iplContextRelease(&context);
}

SteamAudioSystem::Mixer::~Mixer()
{
	if (hasEngine)
		ma_engine_uninit(&engine);

	if (hasResourceManager)
		ma_resource_manager_uninit(&resourceManager);
}

SteamAudioSystem::Device::~Device()
{
	// stops the audio thread
	if (hasDevice)
		ma_device_uninit(&device);

	if (hasContext)
		ma_context_uninit(&context);
}

SteamAudioSystem::SteamAudioSystem(const AudioSystemOptions& options)
	:
	m_options(options),
	m_outputMode(options.GetOutputMode()),
	m_reflectionsVolume(options.GetReflectionsVolume())
{
	CheckOptions(options);

	CreateContext();
	CreateMixer();

	m_simulation = std::make_unique<SteamAudioSimulation>(m_context.context, options);

	if (options.ArePathsEnabled())
		m_pathfinder = std::make_unique<AudioPathfinder>();

	m_voiceContext.pGraph = ma_engine_get_node_graph(&m_mixer.engine);
	m_voiceContext.pResourceManager = &m_mixer.resourceManager;
	m_voiceContext.isOffline = options.IsOffline();
	m_voiceContext.context = m_context.context;
	m_voiceContext.hrtf = m_context.hrtf;
	m_voiceContext.audioSettings = { static_cast<IPLint32>(options.GetSampleRate()), static_cast<IPLint32>(options.GetFrameSize()) };
	m_voiceContext.reflectionIrSize = static_cast<int>(std::ceil(options.GetReflectionDuration() * static_cast<float>(options.GetSampleRate())));
	m_voiceContext.pOutputMode = &m_outputMode;
	m_voiceContext.pClock = &m_clock;

	m_masterBus = std::make_unique<SteamAudioBus>(*this, "Master", nullptr);

	try
	{
		m_masterBus->GetNode().ConnectTo(ma_engine_get_endpoint(&m_mixer.engine));

		if (!options.IsOffline())
			CreateDevice();
	}
	catch (...)
	{
		m_masterBus->Detach();
		throw;
	}
}

SteamAudioSystem::~SteamAudioSystem()
{
	// stops the audio thread, then everything can be taken apart
	m_device.reset();

	m_oneShots.clear();

	while (!m_sources.empty())
		m_sources.back()->Detach();

	while (!m_geometry.empty())
		m_geometry.back()->Detach();

	for (SteamAudioBus* pBus : m_buses)
		pBus->Detach();

	m_masterBus->Detach();
}

void SteamAudioSystem::CreateContext()
{
	IPLContextSettings contextSettings = {};
	contextSettings.version = STEAMAUDIO_VERSION;
	contextSettings.logCallback = OnLog;
	contextSettings.simdLevel = IPL_SIMDLEVEL_AVX2;

	CheckStatus(iplContextCreate(&contextSettings, &m_context.context), "Failed to create Steam Audio context");

	IPLAudioSettings audioSettings = { static_cast<IPLint32>(m_options.GetSampleRate()), static_cast<IPLint32>(m_options.GetFrameSize()) };

	IPLHRTFSettings hrtfSettings = {};
	hrtfSettings.type = IPL_HRTFTYPE_DEFAULT;
	hrtfSettings.volume = 1.0f;
	hrtfSettings.normType = IPL_HRTFNORMTYPE_NONE;

	CheckStatus(iplHRTFCreate(m_context.context, &audioSettings, &hrtfSettings, &m_context.hrtf), "Failed to create head related transfer function");
}

void SteamAudioSystem::CreateMixer()
{
	ma_resource_manager_config resourceConfig = ma_resource_manager_config_init();
	resourceConfig.decodedFormat = ma_format_f32;
	resourceConfig.decodedSampleRate = m_options.GetSampleRate();

	// offline sources load streamed data themselves, so nothing depends on timing
	if (m_options.IsOffline())
	{
		resourceConfig.jobThreadCount = 0;
		resourceConfig.flags = MA_RESOURCE_MANAGER_FLAG_NO_THREADING | MA_RESOURCE_MANAGER_FLAG_NON_BLOCKING;
	}

	THROW_INTERNAL_ERROR_IF("Failed to create audio resource manager", ma_resource_manager_init(&resourceConfig, &m_mixer.resourceManager) != MA_SUCCESS);
	m_mixer.hasResourceManager = true;

	// the engine only mixes, the device is opened separately
	ma_engine_config engineConfig = ma_engine_config_init();
	engineConfig.noDevice = MA_TRUE;
	engineConfig.channels = 2;
	engineConfig.sampleRate = m_options.GetSampleRate();
	engineConfig.periodSizeInFrames = m_options.GetFrameSize(); // nodes process blocks of exactly this size
	engineConfig.pResourceManager = &m_mixer.resourceManager;

	THROW_INTERNAL_ERROR_IF("Failed to create audio engine", ma_engine_init(&engineConfig, &m_mixer.engine) != MA_SUCCESS);
	m_mixer.hasEngine = true;
}

void SteamAudioSystem::CreateDevice()
{
	m_hasSoundDevice = OpenDevice(false);

	// without a sound device a silent one keeps sounds advancing
	if (!m_hasSoundDevice)
	{
		THROW_INTERNAL_ERROR_IF("Failed to open audio output", !OpenDevice(true));
	}
}

bool SteamAudioSystem::OpenDevice(bool isSilent)
{
	std::unique_ptr<Device> device = std::make_unique<Device>();

	if (isSilent)
	{
		const ma_backend backend = ma_backend_null;

		if (ma_context_init(&backend, 1, nullptr, &device->context) != MA_SUCCESS)
			return false;

		device->hasContext = true;
	}

	ma_device_config config = ma_device_config_init(ma_device_type_playback);
	config.playback.format = ma_format_f32;
	config.playback.channels = 2;
	config.sampleRate = m_options.GetSampleRate();
	config.periodSizeInFrames = m_options.GetFrameSize();
	config.dataCallback = &SteamAudioSystem::OnDeviceData;
	config.pUserData = this;

	if (ma_device_init(isSilent ? &device->context : nullptr, &config, &device->device) != MA_SUCCESS)
		return false;

	device->hasDevice = true;

	if (ma_device_start(&device->device) != MA_SUCCESS)
		return false;

	m_device = std::move(device);

	return true;
}

void SteamAudioSystem::OnDeviceData(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount)
{
	SteamAudioSystem* pSystem = static_cast<SteamAudioSystem*>(pDevice->pUserData);

	pSystem->m_clock.BeginBlock();
	ma_engine_read_pcm_frames(&pSystem->m_mixer.engine, pOutput, frameCount, nullptr);
	pSystem->m_clock.EndBlock();
}

void SteamAudioSystem::Update(float deltaTime)
{
	THROW_INTERNAL_ERROR_IF("Delta time has to be zero or positive", !(deltaTime >= 0.0f) || !std::isfinite(deltaTime));

	std::erase_if(m_oneShots, [](const std::unique_ptr<AudioSource>& source) { return static_cast<const SteamAudioSource&>(*source).IsFinished(); });

	// listener velocity, a call without time keeps the old position for the next one
	if (deltaTime > 0.0f)
	{
		m_listenerVelocity = {};

		if (m_hasPreviousListenerPosition)
			DirectX::XMStoreFloat3(&m_listenerVelocity, DirectX::XMVectorScale(
				DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&m_listenerPose.position), DirectX::XMLoadFloat3(&m_previousListenerPosition)), 1.0f / deltaTime));

		m_previousListenerPosition = m_listenerPose.position;
		m_hasPreviousListenerPosition = true;
	}

	const SteamAudioSource::Listener listener = GetListener();

	// the scene changes only here and only while reflections are not simulated
	m_simulation->Synchronize();
	m_simulation->CommitDirect();

	for (SteamAudioSource* pSource : m_sources)
		pSource->UpdateSpatial(listener, deltaTime);

	// direct sound
	{
		for (SteamAudioSource* pSource : m_sources)
		{
			if (pSource->GetEmitter() == nullptr)
				continue;

			IPLSimulationInputs inputs = pSource->GetSimulationInputs();

			if (pSource->NeedsDirectSimulation())
				inputs.flags = IPL_SIMULATIONFLAGS_DIRECT;

			m_simulation->SetDirectInputs(*pSource->GetEmitter(), inputs);
		}

		m_simulation->RunDirect(listener.space);

		for (SteamAudioSource* pSource : m_sources)
			if (pSource->NeedsDirectSimulation())
				pSource->SetDirectResults(m_simulation->GetDirectOutputs(*pSource->GetEmitter()));
	}

	// ways around walls for sources which are blocked
	if (m_pathfinder != nullptr)
	{
		if (std::any_of(m_sources.begin(), m_sources.end(), [](const SteamAudioSource* pSource) { return pSource->NeedsPaths(); }))
			m_pathfinder->Update(listener.pose.position);

		for (SteamAudioSource* pSource : m_sources)
			pSource->UpdatePaths(*m_pathfinder, listener, deltaTime);
	}

	// the closest sources get reflections
	if (HasReflections())
	{
		std::vector<std::pair<float, SteamAudioSource*>> candidates;

		for (SteamAudioSource* pSource : m_sources)
			if (pSource->WantsReflections())
			{
				// a small advantage for the ones which have them, so two sources do not swap back and forth
				const float distance = pSource->GetDistance() * (pSource->GetEmitter()->isSelected ? 0.9f : 1.0f);

				candidates.emplace_back(distance, pSource);
			}

		std::stable_sort(candidates.begin(), candidates.end(), [](const auto& first, const auto& second) { return first.first < second.first; });

		for (SteamAudioSource* pSource : m_sources)
			if (pSource->GetEmitter() != nullptr)
			{
				pSource->GetEmitter()->isSelected = false;
				pSource->GetEmitter()->isExpected = false;
			}

		size_t selectedCount = 0;

		// sources which the simulator does not have yet are not selected, but expect to be
		for (size_t i = 0; i < candidates.size(); i++)
		{
			SteamAudioSimulation::Emitter& emitter = *candidates[i].second->GetEmitter();

			emitter.isExpected = i < m_options.GetMaxReflectingSources();

			if (emitter.isReflectionsAdded && selectedCount < m_options.GetMaxReflectingSources())
			{
				emitter.isSelected = true;
				selectedCount++;
			}
		}

		if (m_simulation->IsIdle() && m_simulation->HasGeometry())
		{
			std::vector<std::pair<SteamAudioSimulation::Emitter*, IPLSimulationInputs>> inputs;

			for (SteamAudioSource* pSource : m_sources)
			{
				SteamAudioSimulation::Emitter* pEmitter = pSource->GetEmitter();

				if (pEmitter == nullptr || pEmitter->reflectionsSource == nullptr)
					continue;

				IPLSimulationInputs sourceInputs = pSource->GetSimulationInputs();

				if (pEmitter->isSelected)
					sourceInputs.flags = IPL_SIMULATIONFLAGS_REFLECTIONS;

				inputs.emplace_back(pEmitter, sourceInputs);
			}

			m_simulation->RunReflections(listener.space, inputs);
		}
	}

	for (SteamAudioSource* pSource : m_sources)
		pSource->Publish(listener, true);
}

void SteamAudioSystem::SetListener(const AudioPose& pose)
{
	m_listenerPose = SteamAudioConversions::CheckPose(pose);
}

void SteamAudioSystem::TeleportListener(const AudioPose& pose)
{
	SetListener(pose);

	m_previousListenerPosition = m_listenerPose.position;
	m_hasPreviousListenerPosition = true;
	m_listenerVelocity = {};
}

void SteamAudioSystem::SetReflectionsVolume(float volume)
{
	THROW_INTERNAL_ERROR_IF("Audio volume has to be zero or positive", !(volume >= 0.0f) || !std::isfinite(volume));

	m_reflectionsVolume = volume;
}

float SteamAudioSystem::GetReflectionsVolume() const
{
	return m_reflectionsVolume;
}

void SteamAudioSystem::SetOutputMode(AudioOutputMode mode)
{
	m_outputMode = mode;
}

AudioOutputMode SteamAudioSystem::GetOutputMode() const
{
	return m_outputMode;
}

std::shared_ptr<AudioClip> SteamAudioSystem::LoadClip(const std::string& path, AudioLoadMode mode)
{
	return SteamAudioClip::Load(path, mode, m_options.GetSampleRate());
}

std::shared_ptr<AudioClip> SteamAudioSystem::CreateClip(std::span<const float> samples, unsigned int channelCount, unsigned int sampleRate)
{
	return SteamAudioClip::Create(samples, channelCount, sampleRate, m_options.GetSampleRate());
}

AudioBus& SteamAudioSystem::GetMasterBus()
{
	return *m_masterBus;
}

std::unique_ptr<AudioBus> SteamAudioSystem::CreateBus(const std::string& name, AudioBus* parent)
{
	SteamAudioBus& parentBus = GetBus(parent);

	m_buses.reserve(m_buses.size() + 1);

	std::unique_ptr<SteamAudioBus> bus = std::make_unique<SteamAudioBus>(*this, name, &parentBus);
	m_buses.push_back(bus.get());

	return bus;
}

std::unique_ptr<AudioSource> SteamAudioSystem::CreateSource(std::shared_ptr<AudioClip> clip, const AudioSourceDescription& description, const AudioPose& pose)
{
	std::unique_ptr<SteamAudioSource> source = std::make_unique<SteamAudioSource>(*this, CheckClip(clip), description, pose, GetBus(description.bus));

	// distance and direction are right from the start, the scene is taken into account at the next update
	const SteamAudioSource::Listener listener = GetListener();
	source->UpdateSpatial(listener, 0.0f);
	source->Publish(listener, m_options.IsOffline());

	return source;
}

std::unique_ptr<AudioGeometry> SteamAudioSystem::CreateGeometry(const AudioMeshDescription& description)
{
	return std::make_unique<SteamAudioGeometry>(*this, description);
}

void SteamAudioSystem::PlayOneShot(std::shared_ptr<AudioClip> clip, const AudioSourceDescription& description, const AudioPose& pose)
{
	THROW_INTERNAL_ERROR_IF("A one shot sound can't loop, it would never end", description.isLooping);

	std::unique_ptr<AudioSource> source = CreateSource(std::move(clip), description, pose);
	source->Play();

	m_oneShots.push_back(std::move(source));
}

bool SteamAudioSystem::HasDevice() const
{
	return m_hasSoundDevice;
}

unsigned int SteamAudioSystem::GetPlayingSourceCount() const
{
	return static_cast<unsigned int>(std::count_if(m_sources.begin(), m_sources.end(), [](const SteamAudioSource* pSource) { return pSource->IsPlaying(); }));
}

void SteamAudioSystem::Render(std::span<float> stereoSamples)
{
	THROW_OBJECT_STATE_ERROR_IF("Audio can be rendered only in offline mode", !m_options.IsOffline());
	THROW_INTERNAL_ERROR_IF("Stereo sample count has to be even", stereoSamples.size() % 2 != 0);

	if (stereoSamples.empty())
		return;

	std::fill(stereoSamples.begin(), stereoSamples.end(), 0.0f);

	THROW_INTERNAL_ERROR_IF("Failed to render audio",
		ma_engine_read_pcm_frames(&m_mixer.engine, stereoSamples.data(), stereoSamples.size() / 2, nullptr) != MA_SUCCESS);
}

const SteamAudioVoiceContext& SteamAudioSystem::GetVoiceContext() const
{
	return m_voiceContext;
}

SteamAudioSimulation& SteamAudioSystem::GetSimulation()
{
	return *m_simulation;
}

bool SteamAudioSystem::HasReflections() const
{
	return m_options.GetMaxReflectingSources() > 0;
}

AudioPathfinder* SteamAudioSystem::GetPathfinder()
{
	return m_pathfinder.get();
}

std::unique_ptr<SteamAudioBusNode> SteamAudioSystem::CreateBusNode(bool isMaster)
{
	return std::make_unique<SteamAudioBusNode>(*ma_engine_get_node_graph(&m_mixer.engine), m_clock, m_options.GetSampleRate(), m_options.GetFrameSize(), isMaster);
}

void SteamAudioSystem::RemoveBus(SteamAudioBus& bus) noexcept
{
	for (SteamAudioSource* pSource : m_sources)
		if (pSource->GetBus() == &bus)
			pSource->SetBus(*m_masterBus);

	for (SteamAudioBus* pBus : m_buses)
		if (pBus->GetParent() == &bus)
			pBus->SetParent(*m_masterBus);

	std::erase(m_buses, &bus);

	bus.Detach();
}

void SteamAudioSystem::RegisterSource(SteamAudioSource& source)
{
	m_sources.push_back(&source);
}

void SteamAudioSystem::UnregisterSource(SteamAudioSource& source) noexcept
{
	std::erase(m_sources, &source);
}

void SteamAudioSystem::RegisterGeometry(SteamAudioGeometry& geometry)
{
	m_geometry.push_back(&geometry);
}

void SteamAudioSystem::UnregisterGeometry(SteamAudioGeometry& geometry) noexcept
{
	std::erase(m_geometry, &geometry);
}

std::shared_ptr<SteamAudioClip> SteamAudioSystem::CheckClip(const std::shared_ptr<AudioClip>& clip) const
{
	std::shared_ptr<SteamAudioClip> steamClip = std::dynamic_pointer_cast<SteamAudioClip>(clip);

	THROW_INTERNAL_ERROR_IF("Audio source needs a clip created by an audio system", steamClip == nullptr);

	return steamClip;
}

SteamAudioBus& SteamAudioSystem::GetBus(AudioBus* bus) const
{
	if (bus == nullptr)
		return *m_masterBus;

	SteamAudioBus* pBus = dynamic_cast<SteamAudioBus*>(bus);

	THROW_INTERNAL_ERROR_IF("Audio bus belongs to another audio system", pBus == nullptr || !pBus->BelongsTo(*this));

	return *pBus;
}

SteamAudioSource::Listener SteamAudioSystem::GetListener() const
{
	return { m_listenerPose, m_listenerVelocity, SteamAudioConversions::ToCoordinateSpace(m_listenerPose) };
}
