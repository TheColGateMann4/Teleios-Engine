#pragma once
#include "Application.h"
#include "Audio/AudioBus.h"
#include "Audio/AudioEffect.h"
#include "Audio/AudioReverbVolume.h"

// positional audio to hear and see. Every wall which is drawn also blocks and reflects sound
class AudioSampleApplication : public Application
{
public:
	using Application::Application;

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private:
	enum SoundType
	{
		sound_flying,
		sound_wall,
		sound_tunnel,
		sound_room,
		sound_count
	};

	enum FileType
	{
		file_wav,
		file_flac,
		file_mp3,
		file_count
	};

	enum PlaceType
	{
		place_open,
		place_wall,
		place_tunnel,
		place_room,
		place_count
	};

private: // scene creation
	void CreateMaterials();
	void CreateAudioObjects();
	void CreateWall();
	void CreateTunnel();
	void CreateRoom();
	void CreateSounds();
	void CreateClap();
	void AddSystems();

	// box which is drawn and which sound can't pass through freely
	Entity AddBlock(const std::string& name, const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, const AudioMaterial& audioMaterial, bool isMovable = false);

	// small ball which shows where the sound comes from, the source follows it
	void AddSound(SoundType type, const std::string& material, DirectX::XMFLOAT3 position, std::shared_ptr<AudioClip> clip, float minDistance, float maxDistance);

	// echo and reverb on the source itself, so they have its direction and are blocked with it
	void AddSoundEffects(AudioSource& source);

private: // systems
	void UpdateFlyingSound(float deltaTime);
	void UpdateWall(float deltaTime);
	void UpdateLamp();
	void UpdateClap();

private: // interaction
	void HandleKeys();
	void ToggleSound(SoundType type);
	void ToggleFile(FileType type);
	void ToggleClap();
	void JumpToNextPlace();
	void ToggleOutputMode();
	void SetReflections(bool enabled);

private: // panel
	void DrawPanel();
	void DrawEffects();
	void DrawSoundEffects();

private: // helpers
	// nullptr when the entity of the sound was destroyed
	AudioSource* GetSource(SoundType type);

private:
	// members are destroyed before the audio system, sources of destroyed buses move to the master bus
	std::unique_ptr<AudioBus> m_effectsBus;
	std::unique_ptr<AudioBus> m_musicBus;
	std::unique_ptr<AudioReverbVolume> m_tunnelReverbVolume;

	std::shared_ptr<AudioLowPassEffect> m_lowPass;
	std::shared_ptr<AudioHighPassEffect> m_highPass;
	std::shared_ptr<AudioCompressorEffect> m_compressor;
	std::shared_ptr<AudioDistortionEffect> m_distortion;

	// one of each for every positioned sound, all set by the same controls
	std::vector<std::shared_ptr<AudioEchoEffect>> m_echoes;
	std::vector<std::shared_ptr<AudioReverbEffect>> m_reverbs;

	std::array<std::unique_ptr<AudioSource>, file_count> m_fileSources;

	std::array<Entity, sound_count> m_sounds = {};
	Entity m_wall;
	Entity m_lamp;
	Entity m_clap;

	PlaceType m_place = place_open;

	float m_flightTime = 0.0f;
	float m_wallProgress = 0.0f; // 0 in front of the sound, 1 moved away
	bool m_isWallAway = false;
	bool m_hasReflections = true;
	bool m_duckMusic = false;
};
