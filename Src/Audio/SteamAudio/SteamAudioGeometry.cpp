#include "SteamAudioGeometry.h"
#include "Audio/AudioPathfinder.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"
#include "Macros/ErrorMacros.h"

SteamAudioGeometry::SteamAudioGeometry(SteamAudioSystem& system, const AudioMeshDescription& description)
	:
	m_pSystem(&system),
	m_pMesh(system.GetSimulation().CreateMesh(description))
{
	// the simulation has checked the description
	if (AudioPathfinder* pPathfinder = system.GetPathfinder())
	{
		AudioMeshDescription checked = description;
		checked.pose = SteamAudioConversions::CheckPose(description.pose);

		try
		{
			m_pathMesh = pPathfinder->AddMesh(checked);
		}
		catch (...)
		{
			system.GetSimulation().DestroyMesh(m_pMesh);
			throw;
		}
	}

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

	if (m_pathMesh.has_value())
		m_pSystem->GetPathfinder()->SetMeshPose(*m_pathMesh, SteamAudioConversions::CheckPose(pose));
}

void SteamAudioGeometry::Detach() noexcept
{
	m_pSystem->UnregisterGeometry(*this);
	m_pSystem->GetSimulation().DestroyMesh(m_pMesh);

	if (m_pathMesh.has_value())
		m_pSystem->GetPathfinder()->RemoveMesh(*m_pathMesh);

	m_pathMesh.reset();
	m_pMesh = nullptr;
	m_pSystem = nullptr;
}
