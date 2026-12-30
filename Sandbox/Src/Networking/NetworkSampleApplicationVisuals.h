#pragma once
#include "NetworkSampleSession.h"
#include "Audio/AudioSystem.h"

#include <set>

class Graphics;
class Scene;
struct CameraComponent;

// meshes, lights, sounds and labels of the networking sample
// it has to outlive the session, and audio and scene have to outlive it
class NetworkSampleApplicationVisuals : public NetworkSampleVisuals
{
public:
	NetworkSampleApplicationVisuals(const NetworkSampleApplicationVisuals&) = delete;
	NetworkSampleApplicationVisuals& operator=(const NetworkSampleApplicationVisuals&) = delete;

	NetworkSampleApplicationVisuals(Graphics& graphics, Scene& scene, AudioSystem& audio);
	virtual ~NetworkSampleApplicationVisuals() = default;

public: // NetworkSampleVisuals
	virtual void OnEntityCreated(Scene& scene, Entity entity, const NetworkSampleObject& object) override;
	virtual void OnEffect(NetworkSampleEffectKind kind, const DirectX::XMFLOAT3& position, NetworkSampleSound sound, MachineId sender) override;
	virtual void OnChat(MachineId sender, const std::string& name, const std::string& text) override;
	virtual void OnHighlight(Entity entity) override;

public:
	// once per frame, removes what has expired
	void Update(float deltaTime);

	// names of players, chat bubbles, highlights and markers, drawn behind the windows
	void DrawLabels(const std::vector<NetworkSamplePlayerInfo>& players, const CameraComponent& camera);

public: // audio controls
	void DrawAudioPanel();

private:
	struct Marker
	{
		DirectX::XMFLOAT3 position = {};
		std::string text;
		Entity entity; // shape of it, null for text only
		float remaining = 0.0f;
	};

	struct Bubble
	{
		std::string text;
		float remaining = 0.0f;
	};

private:
	// colors are rounded, so the number of materials stays small and equal ones are instanced
	std::string GetMaterial(const DirectX::XMFLOAT3& color);
	void AddMesh(Scene& scene, Entity entity, const PrimitiveDescription& shape, const DirectX::XMFLOAT3& color);
	void PlaySoundAt(const std::shared_ptr<AudioClip>& clip, const DirectX::XMFLOAT3& position);
	void AddMarker(const DirectX::XMFLOAT3& position, std::string text, const DirectX::XMFLOAT3* pColor, float duration);

private:
	Graphics& m_graphics;
	Scene& m_scene;
	AudioSystem& m_audio;

	std::set<std::string> m_materials;

	std::unique_ptr<AudioBus> m_speakersBus;
	std::unique_ptr<AudioBus> m_effectsBus;
	std::unique_ptr<AudioReverbVolume> m_reverbVolume;

	std::array<std::shared_ptr<AudioClip>, static_cast<std::size_t>(NetworkSampleSound::Count)> m_sounds;
	std::shared_ptr<AudioClip> m_shot;
	std::shared_ptr<AudioClip> m_hit;

	float m_soundBudget = 0.0f; // one shots come from the network, so only so many are played

	std::vector<Marker> m_markers;
	std::map<MachineId, Bubble> m_bubbles;
	std::vector<std::pair<Entity, float>> m_highlights; // with the time left

	// values of the audio panel
	float m_masterVolume = 1.0f;
	float m_speakersVolume = 0.6f;
	float m_effectsVolume = 0.8f;
	bool m_isDucking = true;
	bool m_isUnderwater = false;
};
