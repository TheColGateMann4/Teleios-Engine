#include "SteamAudioGeometry.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"
#include "Macros/ErrorMacros.h"

SteamAudioGeometry::SteamAudioGeometry(SteamAudioSystem& system, const AudioMeshDescription& description)
	:
	m_pSystem(&system),
	m_pMesh(system.GetSimulation().CreateMesh(description))
{
	system.RegisterGeometry(*this);
}

SteamAudioGeometry::~SteamAudioGeometry()
{
	if (m_pSystem != nullptr)
		Detach();
}

void SteamAudioGeometry::SetPose(const AudioPose& pose)
{
	THROW_OBJECT_STATE_ERROR_IF("Audio geometry is detached, its audio system was destroyed", m_pSystem == nullptr);

	m_pSystem->GetSimulation().SetMeshPose(*m_pMesh, pose);
}

void SteamAudioGeometry::Detach() noexcept
{
	m_pSystem->UnregisterGeometry(*this);
	m_pSystem->GetSimulation().DestroyMesh(m_pMesh);

	m_pMesh = nullptr;
	m_pSystem = nullptr;
}
