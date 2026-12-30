#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioGeometry.h"
#include "Audio/SteamAudio/SteamAudioSimulation.h"

class SteamAudioSystem;

// internal to the Steam Audio backend
class SteamAudioGeometry : public AudioGeometry
{
public:
	SteamAudioGeometry(SteamAudioSystem& system, const AudioMeshDescription& description);
	virtual ~SteamAudioGeometry() override;

public:
	virtual void SetPose(const AudioPose& pose) override;

public: // used by the system
	// removes the mesh, afterwards the geometry can only be destroyed
	void Detach() noexcept;

private:
	SteamAudioSystem* m_pSystem = nullptr;
	SteamAudioSimulation::Mesh* m_pMesh = nullptr;
	std::optional<unsigned int> m_pathMesh; // the same mesh as the search around walls knows it
};
