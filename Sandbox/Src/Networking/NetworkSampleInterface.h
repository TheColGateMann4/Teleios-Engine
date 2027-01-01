#pragma once
#include "NetworkSampleOptions.h"
#include "NetworkSampleSession.h"

class NetworkSampleApplicationVisuals;
class NetworkSampleProcesses;

// what the menu sets
struct NetworkSampleSettings
{
	NetworkSampleRole role = NetworkSampleRole::Server;
	std::optional<float> visibleDistance; // of a server, only from the command line
	std::array<char, 128> address = {};
	std::array<char, 2 * NetworkPublicKey::size + 1> serverKey = {}; // of who is connected to, may be empty
	int port = 27015;
	bool isTcp = false;
	std::array<char, maxSampleNameLength + 1> name = {};
	std::array<float, 3> color = { 0.2f, 0.6f, 0.9f };
	bool isBot = false;
	bool hasLocalPlayer = true;
	bool keepsLostSession = false; // instead of going back to the menu
	float loss = 0.0f;
	float duplication = 0.0f;
	float latency = 0.0f; // in milliseconds
	float jitter = 0.0f; // in milliseconds
};

// what the local player looks at
struct NetworkSampleAim
{
	DirectX::XMFLOAT3 direction = { 0.0f, 0.0f, 1.0f }; // from the player, or the camera without one, to the target
	DirectX::XMFLOAT3 target = {}; // the first thing in the middle of the view, or a point far away
	Entity pointed; // prop, lamp, speaker or player near the middle of the view, may be null
};

// things which the keys do too
struct NetworkSampleActions
{
	std::function<void()> start;
	std::function<void()> stop;
	std::function<void(unsigned int)> spawn; // of so many
	std::function<void()> remove; // the pointed one
	std::function<void()> push;
	std::function<void()> teleport;
	std::function<void(NetworkSampleEffectKind, NetworkSampleSound)> effect;
};

// the windows of the networking sample
class NetworkSampleInterface
{
public:
	NetworkSampleInterface(const NetworkSampleInterface&) = delete;
	NetworkSampleInterface& operator=(const NetworkSampleInterface&) = delete;

	NetworkSampleInterface(NetworkSampleSession& session, NetworkSampleApplicationVisuals& visuals, NetworkSampleProcesses& processes,
		NetworkSampleSettings& settings, NetworkSampleActions actions);

public:
	void Update(float deltaTime);
	void Draw(const NetworkSampleAim& aim);

	// shown in the menu, why the last session ended
	void SetNotice(std::string notice);

	// position is left to the caller
	NetworkSampleSpawnDescription GetSpawnDescription() const;

private: // tabs
	void DrawMenu();
	void DrawSession();
	void DrawConnections();
	void DrawChat();
	void DrawSpawn(const NetworkSampleAim& aim);
	void DrawRequests();
	void DrawNetwork();
	void DrawLog();
	void DrawInstances();

private:
	void DrawSimulationSliders();
	// starts another instance with the settings, mode is "-client" and so on
	void Launch(const char* mode, bool isBot);

private:
	NetworkSampleSession& m_session;
	NetworkSampleApplicationVisuals& m_visuals;
	NetworkSampleProcesses& m_processes;
	NetworkSampleSettings& m_settings;
	NetworkSampleActions m_actions;

	std::string m_notice;

	std::map<ConnectionId, std::deque<float>> m_pings; // in milliseconds
	float m_sinceSample = 0.0f;

	std::array<char, maxSampleChatLength + 1> m_chatText = {};
	std::array<char, 64> m_checkFilter = {};
	std::array<char, 64> m_disconnectText = {};

	int m_spawnKind = 0;
	int m_spawnShape = 0;
	int m_spawnSound = 0;
	std::array<float, 3> m_spawnSize = { 0.4f, 0.4f, 0.4f };
	std::array<float, 3> m_spawnColor = { 0.8f, 0.5f, 0.2f };

	int m_target = 0; // of requests, index into the connections, 0 is the default one
	float m_slowDelay = 2.0f;
	float m_slowTimeout = 5.0f;
	int m_blobKilobytes = 256;
	bool m_isBlobUnreliable = false;

	int m_tile = 1; // of the next started instance
};
