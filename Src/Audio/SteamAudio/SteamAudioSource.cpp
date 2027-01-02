#include "SteamAudioSource.h"
#include "Audio/AudioPathfinder.h"
#include "Audio/SteamAudio/SteamAudioBus.h"
#include "Audio/SteamAudio/SteamAudioClip.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Audio/SteamAudio/SteamAudioReverbVolume.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	constexpr float speedOfSound = 343.0f;
	constexpr float dopplerSmoothingTime = 0.05f;
	constexpr float pathSmoothingTime = 0.15f;
	constexpr float freeOcclusion = 0.999f; // from here the straight line counts as free

	float CheckVolume(float volume)
	{
		THROW_INTERNAL_ERROR_IF("Audio volume has to be zero or positive", !(volume >= 0.0f) || !std::isfinite(volume));

		return volume;
	}

	float CheckPitch(float pitch)
	{
		THROW_INTERNAL_ERROR_IF("Audio pitch has to be positive", !(pitch > 0.0f) || !std::isfinite(pitch));

		return pitch;
	}

	void CheckDescription(const AudioSourceDescription& description)
	{
		CheckVolume(description.volume);
		CheckVolume(description.reflectionsVolume);
		CheckPitch(description.pitch);

		THROW_INTERNAL_ERROR_IF("Audio minimal distance has to be positive", !(description.minDistance > 0.0f) || !std::isfinite(description.minDistance));
		THROW_INTERNAL_ERROR_IF("Audio maximal distance has to be larger than the minimal one", !(description.maxDistance > description.minDistance) || !std::isfinite(description.maxDistance));
		THROW_INTERNAL_ERROR_IF("Audio source radius has to be zero or positive", !(description.radius >= 0.0f) || !std::isfinite(description.radius));
		THROW_INTERNAL_ERROR_IF("Audio directivity has to be in range from 0 to 1", !(description.directivity >= 0.0f && description.directivity <= 1.0f));
		THROW_INTERNAL_ERROR_IF("Audio Doppler factor has to be zero or positive", !(description.dopplerFactor >= 0.0f) || !std::isfinite(description.dopplerFactor));
	}
}

SteamAudioSource::SteamAudioSource(SteamAudioSystem& system, std::shared_ptr<SteamAudioClip> clip, const AudioSourceDescription& description, const AudioPose& pose, SteamAudioBus& bus)
	:
	m_pSystem(&system),
	m_pBus(&bus),
	m_description(description),
	m_pose(SteamAudioConversions::CheckPose(pose)),
	m_priority(description.priority)
{
	CheckDescription(description);

	m_previousPosition = m_pose.position;

	m_voice = std::make_unique<SteamAudioVoice>(system.GetVoiceContext(), std::move(clip), description.isLooping, description.isSpatial,
		description.hasReflections && system.HasReflections(), description.hasOcclusion, description.hasTransmission, description.hasAirAbsorption,
		description.hasPaths && description.hasOcclusion && system.GetPathfinder() != nullptr);

	m_voice->FadeTo(description.volume, 0.0f);
	m_voice->SetPitch(description.pitch);
	m_voice->ConnectTo(bus.GetNode());

	if (description.isSpatial)
		m_voice->ConnectOutput(1, system.GetReverbNode());

	system.RegisterSource(*this);

	try
	{
		if (description.isSpatial)
			m_pEmitter = system.GetSimulation().CreateEmitter(description.hasReflections);
	}
	catch (...)
	{
		system.UnregisterSource(*this);
		throw;
	}
}

SteamAudioSource::~SteamAudioSource()
{
	if (m_pSystem != nullptr)
		Detach();
}

void SteamAudioSource::Play()
{
	CheckAttached();
	m_voice->Play();
}

void SteamAudioSource::Pause()
{
	CheckAttached();
	m_voice->Pause();
}

void SteamAudioSource::Stop()
{
	CheckAttached();
	m_voice->Stop();
}

bool SteamAudioSource::IsPlaying() const
{
	CheckAttached();

	return m_voice->IsPlaying();
}

double SteamAudioSource::GetPosition() const
{
	CheckAttached();

	return m_voice->GetPosition();
}

void SteamAudioSource::SetPosition(double seconds)
{
	CheckAttached();
	THROW_INTERNAL_ERROR_IF("Audio position has to be zero or positive", !(seconds >= 0.0) || !std::isfinite(seconds));

	m_voice->SetPosition(seconds);
}

void SteamAudioSource::FadeTo(float volume, float seconds)
{
	CheckAttached();
	CheckVolume(volume);
	THROW_INTERNAL_ERROR_IF("Audio fade time has to be zero or positive", !(seconds >= 0.0f) || !std::isfinite(seconds));

	m_description.volume = volume;
	m_voice->FadeTo(volume, seconds);
}

void SteamAudioSource::SetVolume(float volume)
{
	FadeTo(volume, 0.0f);
}

float SteamAudioSource::GetVolume() const
{
	CheckAttached();

	return m_description.volume;
}

void SteamAudioSource::SetPitch(float pitch)
{
	CheckAttached();

	m_description.pitch = CheckPitch(pitch);
	m_voice->SetPitch(pitch);
}

float SteamAudioSource::GetPitch() const
{
	CheckAttached();

	return m_description.pitch;
}

void SteamAudioSource::SetLooping(bool looping)
{
	CheckAttached();

	m_description.isLooping = looping;
	m_voice->SetLooping(looping);
}

bool SteamAudioSource::IsLooping() const
{
	CheckAttached();

	return m_description.isLooping;
}

void SteamAudioSource::SetPriority(int priority)
{
	CheckAttached();

	m_priority = priority;
}

int SteamAudioSource::GetPriority() const
{
	CheckAttached();

	return m_priority;
}

bool SteamAudioSource::IsVirtualized() const
{
	CheckAttached();

	return m_isVirtualized;
}

void SteamAudioSource::SetPose(const AudioPose& pose)
{
	CheckAttached();

	m_pose = SteamAudioConversions::CheckPose(pose);
}

AudioPose SteamAudioSource::GetPose() const
{
	CheckAttached();

	return m_pose;
}

void SteamAudioSource::Teleport(const AudioPose& pose)
{
	SetPose(pose);

	m_previousPosition = m_pose.position;
	m_doppler = 1.0f;
}

void SteamAudioSource::SetReflectionsVolume(float volume)
{
	CheckAttached();

	m_description.reflectionsVolume = CheckVolume(volume);
}

float SteamAudioSource::GetReflectionsVolume() const
{
	CheckAttached();

	return m_description.reflectionsVolume;
}

float SteamAudioSource::GetOcclusion() const
{
	CheckAttached();

	return m_occlusion;
}

void SteamAudioSource::AddEffect(std::shared_ptr<AudioEffect> effect)
{
	CheckAttached();

	m_voice->GetEffects().Add(std::move(effect));
}

void SteamAudioSource::RemoveEffect(const AudioEffect& effect)
{
	CheckAttached();

	m_voice->GetEffects().Remove(effect);
}

size_t SteamAudioSource::GetEffectCount() const
{
	CheckAttached();

	return m_voice->GetEffects().GetCount();
}

const AudioBus* SteamAudioSource::GetOutputBus() const
{
	CheckAttached();

	// only the master bus has no parent
	return m_pBus->GetParent() == nullptr ? nullptr : m_pBus;
}

bool SteamAudioSource::IsFinished() const
{
	return m_voice->IsFinished();
}

bool SteamAudioSource::IsSounding() const
{
	return m_voice->IsSounding();
}

void SteamAudioSource::SetVirtualized(bool isVirtualized)
{
	m_isVirtualized = isVirtualized;
}

SteamAudioBus* SteamAudioSource::GetBus() const
{
	return m_pBus;
}

void SteamAudioSource::SetBus(SteamAudioBus& bus)
{
	m_pBus = &bus;
	m_voice->ConnectTo(bus.GetNode());
}

void SteamAudioSource::UpdateSpatial(const Listener& listener, float deltaTime)
{
	if (m_pEmitter == nullptr)
		return;

	using namespace DirectX;

	const XMVECTOR position = XMLoadFloat3(&m_pose.position);
	const XMVECTOR toSource = XMVectorSubtract(position, XMLoadFloat3(&listener.pose.position));

	m_distance = XMVectorGetX(XMVector3Length(toSource));

	m_distanceGain = GetDistanceCurve(m_distance, &m_distanceFade);
	m_isUsingCheapSpatial = m_description.isSpatial && m_distance > m_pSystem->GetOptions().GetHrtfMaxDistance();
	m_isDistantSimulation = m_description.isSpatial && m_distance > m_pSystem->GetOptions().GetDetailedSimulationDistance();

	// Doppler, a call without time keeps the old positions for the next one
	if (deltaTime > 0.0f)
	{
		float target = 1.0f;

		if (m_distance > 0.001f)
		{
			const XMVECTOR direction = XMVectorScale(toSource, 1.0f / m_distance);
			const XMVECTOR velocity = XMVectorScale(XMVectorSubtract(position, XMLoadFloat3(&m_previousPosition)), 1.0f / deltaTime);

			// positive along the direction from the listener to the source
			const float sourceSpeed = XMVectorGetX(XMVector3Dot(velocity, direction)) * m_description.dopplerFactor;
			const float listenerSpeed = XMVectorGetX(XMVector3Dot(XMLoadFloat3(&listener.velocity), direction)) * m_description.dopplerFactor;

			target = std::clamp(std::max(speedOfSound + listenerSpeed, 0.0f) / std::max(speedOfSound + sourceSpeed, 1.0f), 0.5f, 2.0f);
		}

		m_doppler += (target - m_doppler) * (1.0f - std::exp(-deltaTime / dopplerSmoothingTime));
		m_previousPosition = m_pose.position;
	}
}

// 1 / distance, faded out over the last quarter of the range
float SteamAudioSource::GetDistanceCurve(float distance, float* pFade) const
{
	const float minDistance = m_description.minDistance;
	const float maxDistance = m_description.maxDistance;
	const float fadeStart = minDistance + (maxDistance - minDistance) * 0.75f;
	const float t = std::clamp((distance - fadeStart) / (maxDistance - fadeStart), 0.0f, 1.0f);
	const float fade = 1.0f - t * t * (3.0f - 2.0f * t);

	if (pFade != nullptr)
		*pFade = fade;

	return std::min(1.0f, minDistance / std::max(distance, minDistance)) * fade;
}

// how much of the sound gets through, apart from its distance: straight through what is in the way, or around it
float SteamAudioSource::GetAudibility() const
{
	if (!m_description.hasOcclusion)
		return 1.0f;

	const float transmission = m_description.hasTransmission && !m_isDistantSimulation ? std::max({ m_transmission[0], m_transmission[1], m_transmission[2] }) : 0.0f;

	return m_occlusion + (1.0f - m_occlusion) * std::max(transmission, m_pathLoss);
}

bool SteamAudioSource::NeedsPaths() const
{
	return !m_isVirtualized && !m_isDistantSimulation && m_pEmitter != nullptr && m_description.hasPaths && m_description.hasOcclusion
		&& m_occlusion < freeOcclusion && m_distance < m_description.maxDistance && m_voice->IsSounding();
}

void SteamAudioSource::UpdatePaths(const AudioPathfinder& pathfinder, const Listener& listener, float deltaTime)
{
	using namespace DirectX;

	if (m_pEmitter == nullptr || !m_description.hasPaths || !m_description.hasOcclusion)
	{
		ClearPathDebug();
		return;
	}

	const XMVECTOR toSource = XMVectorSubtract(XMLoadFloat3(&m_pose.position), XMLoadFloat3(&listener.pose.position));
	const XMVECTOR direct = XMVectorScale(toSource, 1.0f / std::max(m_distance, 0.001f));

	float bands[3] = {};
	float loss = 0.0f;
	XMVECTOR direction = XMLoadFloat3(&m_pathDirection);
	const bool isFree = m_occlusion >= freeOcclusion;

	// a free line is a way without bends. Its share is zero, and when the line gets blocked the way around
	// starts from here
	if (!m_isDistantSimulation && isFree)
	{
		ClearPathDebug();

		const float curve = GetDistanceCurve(m_distance);

		bands[0] = bands[1] = bands[2] = curve;
		loss = 1.0f;
		direction = direct;
	}
	else if (NeedsPaths())
	{
		const AudioPathResult result = pathfinder.Find(listener.pose.position, m_pose.position, &m_pathDebug);
		m_pathDebugCount = result.count;
		XMVECTOR sum = XMVectorZero();

		for (unsigned int i = 0; i < result.count; i++)
		{
			const AudioPathWay& way = result.ways[i];
			float fade = 1.0f;
			const float curve = GetDistanceCurve(way.length, &fade);

			for (int band = 0; band < 3; band++)
				bands[band] = std::max(bands[band], curve * AudioPathLoss::GetGain(way.bend, band));

			loss = std::max(loss, fade * AudioPathLoss::GetGain(way.bend, 0));

			// the direction goes between the ways, strongly towards the louder one
			const float level = curve * AudioPathLoss::GetGain(way.bend, 1);
			sum = XMVectorAdd(sum, XMVectorScale(XMLoadFloat3(&way.direction), level * level * level * level));
		}

		if (XMVectorGetX(XMVector3LengthSq(sum)) > 0.0f)
			direction = XMVector3Normalize(sum);
	}
	else
		ClearPathDebug();

	const float blend = !m_hasPathState || (!m_isDistantSimulation && isFree) ? 1.0f : 1.0f - std::exp(-deltaTime / pathSmoothingTime);

	for (int band = 0; band < 3; band++)
		m_pathBands[band] += (bands[band] - m_pathBands[band]) * blend;

	// a way which appears has its direction from the start
	const bool wasSilent = m_pathLoss < 0.001f;
	m_pathLoss += (loss - m_pathLoss) * blend;

	if (m_isDistantSimulation)
		m_pathLoss = 0.0f;

	if (loss > 0.0f)
	{
		const XMVECTOR old = XMLoadFloat3(&m_pathDirection);
		const XMVECTOR next = wasSilent ? direction : XMVectorAdd(old, XMVectorScale(XMVectorSubtract(direction, old), blend));

		if (XMVectorGetX(XMVector3LengthSq(next)) > 1.0e-6f)
			XMStoreFloat3(&m_pathDirection, XMVector3Normalize(next));
		else
			XMStoreFloat3(&m_pathDirection, direction);
	}

	// the values of a source which was silent are of no use when it starts again
	m_hasPathState = m_voice->IsSounding();
}

float SteamAudioSource::GetPathLevel() const
{
	CheckAttached();

	return (1.0f - m_occlusion) * m_pathBands[1];
}

bool SteamAudioSource::IsUsingCheapSpatial() const
{
	CheckAttached();

	return m_isUsingCheapSpatial;
}

bool SteamAudioSource::NeedsDirectSimulation() const
{
	return !m_isVirtualized && m_pEmitter != nullptr && m_distanceGain > 0.0f;
}

bool SteamAudioSource::WantsReflections() const
{
	return !m_isVirtualized && m_pEmitter != nullptr && m_pEmitter->reflectionsSource != nullptr
		&& m_distanceFade > 0.0f && m_description.reflectionsVolume > 0.0f && m_voice->IsSounding();
}

float SteamAudioSource::GetDistance() const noexcept
{
	return m_distance;
}

float SteamAudioSource::GetDistanceGain() const
{
	return m_distanceGain;
}

bool SteamAudioSource::IsReflecting() const noexcept
{
	return m_pEmitter != nullptr && m_pEmitter->isSelected && m_voice->IsSounding();
}

bool SteamAudioSource::IsSpatial() const noexcept
{
	return m_description.isSpatial;
}

unsigned int SteamAudioSource::GetDebugPathCount() const noexcept
{
	return m_pathDebugCount;
}

const std::vector<DirectX::XMFLOAT3>& SteamAudioSource::GetDebugPathWaypoints(unsigned int index) const noexcept
{
	static const std::vector<DirectX::XMFLOAT3> empty;

	if (index >= m_pathDebugCount || index >= 2)
		return empty;

	return m_pathDebug.waypoints[index];
}

SteamAudioSimulation::Emitter* SteamAudioSource::GetEmitter() const
{
	return m_pEmitter;
}

IPLSimulationInputs SteamAudioSource::GetSimulationInputs() const
{
	// distance attenuation is not simulated, the curve of the engine from UpdateSpatial is used instead
	int flags = 0;

	if (m_description.hasAirAbsorption)
		flags |= IPL_DIRECTSIMULATIONFLAGS_AIRABSORPTION;
	if (m_description.hasOcclusion)
		flags |= IPL_DIRECTSIMULATIONFLAGS_OCCLUSION;
	if (m_description.hasOcclusion && m_description.hasTransmission && !m_isDistantSimulation)
		flags |= IPL_DIRECTSIMULATIONFLAGS_TRANSMISSION;

	IPLSimulationInputs inputs = {};
	inputs.directFlags = static_cast<IPLDirectSimulationFlags>(flags);
	inputs.source = SteamAudioConversions::ToCoordinateSpace(m_pose);
	inputs.distanceAttenuationModel.type = IPL_DISTANCEATTENUATIONTYPE_DEFAULT;
	inputs.airAbsorptionModel.type = IPL_AIRABSORPTIONTYPE_DEFAULT;
	inputs.occlusionType = !m_isDistantSimulation && m_description.radius > 0.0f ? IPL_OCCLUSIONTYPE_VOLUMETRIC : IPL_OCCLUSIONTYPE_RAYCAST;
	inputs.occlusionRadius = m_description.radius;
	inputs.numOcclusionSamples = 32;
	inputs.numTransmissionRays = 8;

	for (float& scale : inputs.reverbScale)
		scale = 1.0f;

	return inputs;
}

void SteamAudioSource::SetDirectResults(const IPLDirectEffectParams& results)
{
	if (m_description.hasOcclusion)
		m_occlusion = std::clamp(results.occlusion, 0.0f, 1.0f);

	for (int band = 0; band < 3; band++)
	{
		if (m_description.hasOcclusion && m_description.hasTransmission && !m_isDistantSimulation)
			m_transmission[band] = results.transmission[band];
		else if (m_isDistantSimulation)
			m_transmission[band] = 0.0f;

		if (m_description.hasAirAbsorption)
			m_airAbsorption[band] = results.airAbsorption[band];
	}
}

void SteamAudioSource::Publish(const Listener& listener, bool isReady, float geometricReflectionsScale, float reverbSendWeight, float busChainGain)
{
	using namespace DirectX;

	SteamAudioVoiceParameters parameters;
	parameters.isReady = isReady || m_pEmitter == nullptr;
	parameters.isVirtualized = m_isVirtualized;
	parameters.useCheapSpatial = m_isUsingCheapSpatial;

	if (m_pEmitter != nullptr)
	{
		const XMVECTOR toSource = XMVectorSubtract(XMLoadFloat3(&m_pose.position), XMLoadFloat3(&listener.pose.position));

		if (m_distance > 0.001f)
		{
			XMFLOAT3 local;
			XMStoreFloat3(&local, XMVectorScale(XMVector3InverseRotate(toSource, XMLoadFloat4(&listener.pose.rotation)), 1.0f / m_distance));

			parameters.direction = SteamAudioConversions::ToIpl(local);
		}

		// cardioid around the forward axis, mixed with an even pattern
		if (m_description.directivity > 0.0f && m_distance > 0.001f)
		{
			const XMVECTOR forward = XMVector3Rotate(XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), XMLoadFloat4(&m_pose.rotation));
			const float cosine = -XMVectorGetX(XMVector3Dot(forward, toSource)) / m_distance;

			parameters.directivityGain = 1.0f + (0.5f * (1.0f + cosine) - 1.0f) * m_description.directivity;
		}

		parameters.distanceGain = m_distanceGain;
		parameters.occlusion = m_occlusion;
		parameters.doppler = m_doppler;
		parameters.listener = listener.space;

		for (int band = 0; band < 3; band++)
		{
			parameters.transmission[band] = m_transmission[band];
			parameters.airAbsorption[band] = m_airAbsorption[band];
		}

		// the way around walls, for what the occlusion does not let through
		{
			float bands[3];

			for (int band = 0; band < 3; band++)
				bands[band] = m_pathBands[band] * (1.0f - m_occlusion) * m_airAbsorption[band];

			const float gain = std::max({ bands[0], bands[1], bands[2] });

			if (gain > 0.00001f)
			{
				parameters.pathGain = gain;

				for (int band = 0; band < 3; band++)
					parameters.pathBands[band] = bands[band] / gain;

				XMFLOAT3 local;
				XMStoreFloat3(&local, XMVector3InverseRotate(XMLoadFloat3(&m_pathDirection), XMLoadFloat4(&listener.pose.rotation)));

				parameters.pathDirection = SteamAudioConversions::ToIpl(local);
			}
		}

		parameters.reflectionsIr = m_pEmitter->reflectionsIr;
		// an emitter which was left out for a while still has the handle of its old results
		const bool hasResults = m_pEmitter->hasCurrentIr && m_pEmitter->reflectionsIr != nullptr;
		parameters.isReflectionsPending = m_pEmitter->isExpected && !hasResults && m_pSystem->GetSimulation().HasGeometry();

		if (m_pEmitter->isSelected && m_pEmitter->hasCurrentIr && m_pSystem->GetSimulation().HasGeometry())
			parameters.reflectionsGain = m_description.reflectionsVolume;

		// reflections are as audible as the sound itself
		const float audibility = GetAudibility() * m_distanceFade;
		parameters.reflectionsLevel = audibility * m_pSystem->GetReflectionsVolume() * geometricReflectionsScale;

		if (!m_isVirtualized && m_description.isSpatial && m_description.hasReflections)
			parameters.reverbSendGain = reverbSendWeight * audibility * busChainGain * m_description.reflectionsVolume;
	}

	m_voice->SetParameters(parameters);
}

void SteamAudioSource::Detach() noexcept
{
	m_pSystem->UnregisterSource(*this);

	// the audio thread stops reading the reflections before its source goes
	m_voice.reset();

	if (m_pEmitter != nullptr)
		m_pSystem->GetSimulation().DestroyEmitter(m_pEmitter);

	m_pEmitter = nullptr;
	m_pBus = nullptr;
	m_pSystem = nullptr;
}

void SteamAudioSource::CheckAttached() const
{
	THROW_OBJECT_STATE_ERROR_IF("Audio source is detached, its audio system was destroyed", m_pSystem == nullptr);
}

void SteamAudioSource::ClearPathDebug() noexcept
{
	m_pathDebugCount = 0;
	m_pathDebug.waypoints[0].clear();
	m_pathDebug.waypoints[1].clear();
}
