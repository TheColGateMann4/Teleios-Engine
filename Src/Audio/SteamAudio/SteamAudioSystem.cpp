#include "SteamAudioSystem.h"
#include "Audio/AudioPathfinder.h"
#include "Audio/SteamAudio/SteamAudioClip.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Audio/SteamAudio/SteamAudioGeometry.h"
#include "Audio/SteamAudio/SteamAudioReverbVolume.h"
#include "Audio/SteamAudio/SteamAudioVfs.h"
#include "Macros/ErrorMacros.h"
#include "System/Log.h"

#include <algorithm>
#include <chrono>
#include <cmath>

using SteamAudioConversions::CheckStatus;

namespace
{
	// may be called by any thread of Steam Audio, so the message is only queued
	void IPLCALL OnLog(IPLLogLevel level, const char* message)
	{
		const LogLevel logLevel = level == IPL_LOGLEVEL_ERROR ? LogLevel::Error : level == IPL_LOGLEVEL_WARNING ? LogLevel::Warning : LogLevel::Info;

		Log::WriteRealtime(logLevel, "Steam Audio", message);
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
		THROW_INTERNAL_ERROR_IF("Max active voices has to be at least 1", options.GetMaxActiveVoices() == 0);
		THROW_INTERNAL_ERROR_IF("HRTF max distance has to be zero or positive", !(options.GetHrtfMaxDistance() >= 0.0f) || !std::isfinite(options.GetHrtfMaxDistance()));
		THROW_INTERNAL_ERROR_IF("Detailed simulation distance has to be zero or positive", !(options.GetDetailedSimulationDistance() >= 0.0f) || !std::isfinite(options.GetDetailedSimulationDistance()));
	}

	float GetBusChainGain(const SteamAudioBus* pBus)
	{
		float gain = 1.0f;

		while (pBus != nullptr)
		{
			if (pBus->IsMuted())
				return 0.0f;

			gain *= pBus->GetVolume();
			pBus = pBus->GetParent();
		}

		return gain;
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

namespace
{
	std::string GetClipIdentifier(const std::string& path, AudioLoadMode mode)
	{
		return path + (mode == AudioLoadMode::Stream ? "#stream" : "#decode");
	}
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
	m_reverbNode = std::make_unique<SteamAudioReverbNode>(*ma_engine_get_node_graph(&m_mixer.engine), m_clock, options.GetSampleRate());

	try
	{
		m_masterBus->GetNode().ConnectTo(ma_engine_get_endpoint(&m_mixer.engine));
		m_reverbNode->ConnectTo(m_masterBus->GetNode());

		if (!options.IsOffline())
			CreateDevice();
	}
	catch (...)
	{
		m_reverbNode.reset();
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

	while (!m_reverbVolumes.empty())
		m_reverbVolumes.back()->Detach();

	// after all sources are detached so no output bus 1 still points to it
	m_reverbNode.reset();

	for (SteamAudioBus* pBus : m_buses)
		pBus->GetNode().ClearDucking();

	m_masterBus->GetNode().ClearDucking();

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
	resourceConfig.ppCustomDecodingBackendVTables = SoundDecoding::GetBackends(resourceConfig.customDecodingBackendCount);
	resourceConfig.pVFS = SteamAudioVfs::Get(); // streams read from imported files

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
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	pSystem->MixDevice(static_cast<float*>(pOutput), frameCount);
	const float elapsedMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
	pSystem->m_clock.EndBlock();
	pSystem->RecordAudioThreadTime(elapsedMs);
}

void SteamAudioSystem::MixDevice(float* output, unsigned int frameCount) noexcept
{
	constexpr unsigned int rampFrames = 128;
	const unsigned int ramp = (std::min)(rampFrames, frameCount);

	if (m_isPaused)
	{
		// what was heard last goes to zero instead of breaking off, without anything being rendered for it
		for (unsigned int frame = 0; frame < frameCount; frame++)
		{
			const float gain = !m_wasDevicePaused && frame < ramp ? 1.0f - static_cast<float>(frame + 1) / static_cast<float>(ramp) : 0.0f;

			output[frame * 2] = m_lastDeviceFrame[0] * gain;
			output[frame * 2 + 1] = m_lastDeviceFrame[1] * gain;
		}

		m_wasDevicePaused = true;
		return;
	}

	ma_engine_read_pcm_frames(&m_mixer.engine, output, frameCount, nullptr);

	if (m_wasDevicePaused)
		for (unsigned int frame = 0; frame < ramp; frame++)
		{
			const float gain = static_cast<float>(frame + 1) / static_cast<float>(ramp);

			output[frame * 2] *= gain;
			output[frame * 2 + 1] *= gain;
		}

	m_wasDevicePaused = false;

	if (frameCount > 0)
	{
		m_lastDeviceFrame[0] = output[frameCount * 2 - 2];
		m_lastDeviceFrame[1] = output[frameCount * 2 - 1];
	}
}

void SteamAudioSystem::SetPaused(bool isPaused)
{
	m_isPaused = isPaused;

	// so that nothing moves any more once this returns
	if (isPaused)
		m_clock.Wait();
}

bool SteamAudioSystem::IsPaused() const
{
	return m_isPaused;
}

void SteamAudioSystem::Update(float deltaTime)
{
	THROW_INTERNAL_ERROR_IF("Delta time has to be zero or positive", !(deltaTime >= 0.0f) || !std::isfinite(deltaTime));

	// messages which Steam Audio queued
	Log::Flush();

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

	UpdateVoiceBudget();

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
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();

		if (std::any_of(m_sources.begin(), m_sources.end(), [](const SteamAudioSource* pSource) { return pSource->NeedsPaths(); }))
			m_pathfinder->Update(listener.pose.position);

		for (SteamAudioSource* pSource : m_sources)
			pSource->UpdatePaths(*m_pathfinder, listener, deltaTime);

		m_pathfinderMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
	}
	else
		m_pathfinderMs = 0.0f;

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

	// reverb override volumes
	const SteamAudioReverbVolume* pWinner = nullptr;
	float winnerWeight = 0.0f;

	for (const SteamAudioReverbVolume* pVolume : m_reverbVolumes)
	{
		const float weight = pVolume->EvaluateWeight(listener.pose.position);

		if (weight <= 0.0f)
			continue;

		if (pWinner == nullptr)
		{
			pWinner = pVolume;
			winnerWeight = weight;
			continue;
		}

		const int priority = pVolume->GetDescription().priority;
		const int winnerPriority = pWinner->GetDescription().priority;

		if (priority > winnerPriority || (priority == winnerPriority && (weight > winnerWeight || (weight == winnerWeight && pVolume->GetVolumeSize() < pWinner->GetVolumeSize()))))
		{
			pWinner = pVolume;
			winnerWeight = weight;
		}
	}

	m_activeReverbOverrideWeight = winnerWeight;

	float geometricReflectionsScale = 1.0f;
	float reverbSendWeight = 0.0f;

	if (pWinner != nullptr)
	{
		const AudioReverbVolumeDescription& description = pWinner->GetDescription();
		m_lastReverbDecayTime = description.decayTime;
		m_lastReverbDamping = description.damping;
		m_reverbNode->SetParameters(description.decayTime, description.damping, 1.0f);
		geometricReflectionsScale = std::lerp(1.0f, description.reflectionsScale, winnerWeight);
		reverbSendWeight = winnerWeight * description.wetMix;
	}
	else
	{
		m_reverbNode->SetParameters(m_lastReverbDecayTime, m_lastReverbDamping, 0.0f);
	}

	for (SteamAudioSource* pSource : m_sources)
		pSource->Publish(listener, true, geometricReflectionsScale, reverbSendWeight, GetBusChainGain(pSource->GetBus()));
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
	if (std::optional<std::shared_ptr<SteamAudioClip>> clip = m_preparedClips.Take<AudioClip, std::shared_ptr<SteamAudioClip>>(GetClipIdentifier(path, mode)))
		return std::move(*clip);

	return SteamAudioClip::Load(path, mode, m_options.GetSampleRate());
}

PreparedHandle SteamAudioSystem::PrepareClip(JobSystem& jobs, const std::string& path, AudioLoadMode mode, JobPriority priority)
{
	// the job may not use this system, which can be gone when it runs
	return m_preparedClips.Prepare<AudioClip, std::shared_ptr<SteamAudioClip>>(GetClipIdentifier(path, mode), jobs, priority,
		[path, mode, sampleRate = m_options.GetSampleRate()]() { return SteamAudioClip::Load(path, mode, sampleRate); });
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

std::unique_ptr<AudioReverbVolume> SteamAudioSystem::CreateReverbVolume(const AudioReverbVolumeDescription& description)
{
	return std::make_unique<SteamAudioReverbVolume>(*this, description);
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

AudioDebugStats SteamAudioSystem::GetDebugStats() const
{
	AudioDebugStats stats;
	stats.hasDevice = m_hasSoundDevice;
	stats.outputMode = m_outputMode.load();
	stats.playingSourceCount = GetPlayingSourceCount();
	stats.maxActiveVoices = m_options.GetMaxActiveVoices();
	stats.maxReflectingSources = m_options.GetMaxReflectingSources();
	stats.geometryCount = static_cast<unsigned int>(m_geometry.size());
	stats.reverbVolumeCount = static_cast<unsigned int>(m_reverbVolumes.size());
	stats.reverbOverrideWeight = m_activeReverbOverrideWeight;
	stats.audioThreadMs = m_audioThreadMs.load(std::memory_order_relaxed);
	stats.audioThreadPeakMs = m_audioThreadPeakMs.load(std::memory_order_relaxed);
	stats.simulationMs = m_simulation->GetLastSimulationMs();
	stats.pathfinderMs = m_pathfinderMs;

	for (const SteamAudioSource* pSource : m_sources)
	{
		if (pSource->IsPlaying() || pSource->IsSounding())
		{
			if (pSource->IsVirtualized())
				stats.virtualizedVoiceCount++;
			else
				stats.activeVoiceCount++;
		}

		if (pSource->IsReflecting())
			stats.reflectingSourceCount++;
	}

	const float blockDurationMs = 1000.0f * static_cast<float>(m_options.GetFrameSize()) / static_cast<float>(m_options.GetSampleRate());
	stats.audioThreadLoad = blockDurationMs > 0.0f ? stats.audioThreadMs / blockDurationMs : 0.0f;

	return stats;
}

std::vector<AudioDebugSourceInfo> SteamAudioSystem::GetDebugSources() const
{
	std::vector<AudioDebugSourceInfo> sources;
	sources.reserve(m_sources.size());

	for (const SteamAudioSource* pSource : m_sources)
	{
		AudioDebugSourceInfo info;
		info.position = pSource->GetPose().position;
		info.distance = pSource->GetDistance();
		info.volume = pSource->GetVolume();
		info.occlusion = pSource->GetOcclusion();
		info.pathLevel = pSource->GetPathLevel();
		info.priority = pSource->GetPriority();
		info.isSpatial = pSource->IsSpatial();
		info.isPlaying = pSource->IsPlaying();
		info.isVirtualized = pSource->IsVirtualized();
		info.isReflecting = pSource->IsReflecting();
		info.isUsingCheapSpatial = pSource->IsUsingCheapSpatial();
		info.busName = pSource->GetBus() != nullptr ? pSource->GetBus()->GetName() : "";

		const unsigned int pathCount = pSource->GetDebugPathCount();
		info.paths.reserve(pathCount);

		for (unsigned int i = 0; i < pathCount; i++)
			info.paths.push_back(pSource->GetDebugPathWaypoints(i));

		sources.push_back(std::move(info));
	}

	return sources;
}

void SteamAudioSystem::Render(std::span<float> stereoSamples)
{
	THROW_OBJECT_STATE_ERROR_IF("Audio can be rendered only in offline mode", !m_options.IsOffline());
	THROW_INTERNAL_ERROR_IF("Stereo sample count has to be even", stereoSamples.size() % 2 != 0);

	if (stereoSamples.empty())
		return;

	std::fill(stereoSamples.begin(), stereoSamples.end(), 0.0f);

	if (m_isPaused)
		return;

	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	const ma_result result = ma_engine_read_pcm_frames(&m_mixer.engine, stereoSamples.data(), stereoSamples.size() / 2, nullptr);
	const float elapsedMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
	RecordAudioThreadTime(elapsedMs);

	THROW_INTERNAL_ERROR_IF("Failed to render audio", result != MA_SUCCESS);
}

const AudioSystemOptions& SteamAudioSystem::GetOptions() const
{
	return m_options;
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
	m_masterBus->GetNode().RemoveDucking(bus.GetNode());

	for (SteamAudioBus* pBus : m_buses)
		if (pBus != &bus)
			pBus->GetNode().RemoveDucking(bus.GetNode());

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

SteamAudioReverbNode& SteamAudioSystem::GetReverbNode()
{
	return *m_reverbNode;
}

void SteamAudioSystem::RegisterReverbVolume(SteamAudioReverbVolume& volume)
{
	m_reverbVolumes.push_back(&volume);
}

void SteamAudioSystem::UnregisterReverbVolume(SteamAudioReverbVolume& volume) noexcept
{
	std::erase(m_reverbVolumes, &volume);
}

float SteamAudioSystem::GetActiveReverbOverrideWeight() const noexcept
{
	return m_activeReverbOverrideWeight;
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

void SteamAudioSystem::UpdateVoiceBudget()
{
	struct VoiceEntry
	{
		SteamAudioSource* pSource;
		int priority;
		float loudness;
	};

	std::vector<VoiceEntry> active;
	active.reserve(m_sources.size());

	for (SteamAudioSource* pSource : m_sources)
	{
		if (pSource->IsPlaying() || pSource->IsSounding())
		{
			const float distanceGain = pSource->GetEmitter() != nullptr ? pSource->GetDistanceGain() : 1.0f;
			const float busGain = GetBusChainGain(pSource->GetBus());
			const float hysteresis = !pSource->IsVirtualized() ? 1.15f : 1.0f;
			const float loudness = pSource->GetVolume() * distanceGain * busGain * hysteresis;

			active.push_back({ pSource, pSource->GetPriority(), loudness });
		}
		else
			pSource->SetVirtualized(false);
	}

	std::stable_sort(active.begin(), active.end(), [](const VoiceEntry& a, const VoiceEntry& b)
		{
			if (a.priority != b.priority)
				return a.priority > b.priority;

			return a.loudness > b.loudness;
		});

	const size_t maxActive = m_options.GetMaxActiveVoices();

	for (size_t i = 0; i < active.size(); i++)
		active[i].pSource->SetVirtualized(i >= maxActive);
}

void SteamAudioSystem::RecordAudioThreadTime(float milliseconds) noexcept
{
	const float old = m_audioThreadMs.load(std::memory_order_relaxed);
	const float next = old == 0.0f ? milliseconds : old + (milliseconds - old) * 0.1f;
	m_audioThreadMs.store(next, std::memory_order_relaxed);

	const float oldPeak = m_audioThreadPeakMs.load(std::memory_order_relaxed);
	const float nextPeak = std::max(oldPeak * 0.98f, milliseconds);
	m_audioThreadPeakMs.store(nextPeak, std::memory_order_relaxed);
}

SteamAudioSource::Listener SteamAudioSystem::GetListener() const
{
	return { m_listenerPose, m_listenerVelocity, SteamAudioConversions::ToCoordinateSpace(m_listenerPose) };
}
