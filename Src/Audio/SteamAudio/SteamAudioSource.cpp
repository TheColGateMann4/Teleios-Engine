#include "SteamAudioSource.h"
#include "Audio/SteamAudio/SteamAudioBus.h"
#include "Audio/SteamAudio/SteamAudioClip.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	constexpr float speedOfSound = 343.0f;
	constexpr float dopplerSmoothingTime = 0.05f;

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
	m_pose(SteamAudioConversions::CheckPose(pose))
{
	CheckDescription(description);

	m_previousPosition = m_pose.position;

	m_voice = std::make_unique<SteamAudioVoice>(system.GetVoiceContext(), std::move(clip), description.isLooping, description.isSpatial,
		description.hasReflections && system.HasReflections(), description.hasOcclusion, description.hasTransmission, description.hasAirAbsorption);

	m_voice->FadeTo(description.volume, 0.0f);
	m_voice->SetPitch(description.pitch);
	m_voice->ConnectTo(bus.GetNode());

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

bool SteamAudioSource::IsFinished() const
{
	return m_voice->IsFinished();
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

	// 1 / distance, faded out over the last quarter of the range
	{
		const float minDistance = m_description.minDistance;
		const float maxDistance = m_description.maxDistance;
		const float fadeStart = minDistance + (maxDistance - minDistance) * 0.75f;
		const float t = std::clamp((m_distance - fadeStart) / (maxDistance - fadeStart), 0.0f, 1.0f);

		m_distanceFade = 1.0f - t * t * (3.0f - 2.0f * t);
		m_distanceGain = std::min(1.0f, minDistance / std::max(m_distance, minDistance)) * m_distanceFade;
	}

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

bool SteamAudioSource::NeedsDirectSimulation() const
{
	return m_pEmitter != nullptr && m_distanceGain > 0.0f;
}

bool SteamAudioSource::CanReflect() const
{
	return m_pEmitter != nullptr && m_pEmitter->reflectionsSource != nullptr && m_pEmitter->isReflectionsAdded
		&& m_distanceFade > 0.0f && m_description.reflectionsVolume > 0.0f && m_voice->IsSounding();
}

float SteamAudioSource::GetDistance() const
{
	return m_distance;
}

SteamAudioSimulation::Emitter* SteamAudioSource::GetEmitter() const
{
	return m_pEmitter;
}

IPLSimulationInputs SteamAudioSource::GetSimulationInputs() const
{
	int flags = IPL_DIRECTSIMULATIONFLAGS_DISTANCEATTENUATION;

	if (m_description.hasAirAbsorption)
		flags |= IPL_DIRECTSIMULATIONFLAGS_AIRABSORPTION;
	if (m_description.hasOcclusion)
		flags |= IPL_DIRECTSIMULATIONFLAGS_OCCLUSION;
	if (m_description.hasOcclusion && m_description.hasTransmission)
		flags |= IPL_DIRECTSIMULATIONFLAGS_TRANSMISSION;

	IPLSimulationInputs inputs = {};
	inputs.directFlags = static_cast<IPLDirectSimulationFlags>(flags);
	inputs.source = SteamAudioConversions::ToCoordinateSpace(m_pose);
	inputs.distanceAttenuationModel.type = IPL_DISTANCEATTENUATIONTYPE_DEFAULT;
	inputs.airAbsorptionModel.type = IPL_AIRABSORPTIONTYPE_DEFAULT;
	inputs.occlusionType = m_description.radius > 0.0f ? IPL_OCCLUSIONTYPE_VOLUMETRIC : IPL_OCCLUSIONTYPE_RAYCAST;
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
		if (m_description.hasOcclusion && m_description.hasTransmission)
			m_transmission[band] = results.transmission[band];

		if (m_description.hasAirAbsorption)
			m_airAbsorption[band] = results.airAbsorption[band];
	}
}

void SteamAudioSource::Publish(const Listener& listener, bool isReady)
{
	using namespace DirectX;

	SteamAudioVoiceParameters parameters;
	parameters.isReady = isReady || m_pEmitter == nullptr;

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

		parameters.reflectionsIr = m_pEmitter->reflectionsIr;

		if (m_pEmitter->isSelected && m_pEmitter->hasCurrentIr && m_pSystem->GetSimulation().HasGeometry())
			parameters.reflectionsGain = m_description.reflectionsVolume * m_distanceFade;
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
