#pragma once
#include "NetworkSampleSession.h"
#include "HeadlessApplication.h"

#include <stdexcept>

// shared tools of the checks

class NetworkSampleCheckFailure : public std::runtime_error
{
public:
	explicit NetworkSampleCheckFailure(const std::string& what)
		:
		std::runtime_error(what)
	{}
};

// one machine: a headless world with its own session
class NetworkSampleCheckMachine : public HeadlessApplication
{
public:
	NetworkSampleCheckMachine(const NetworkSampleCheckMachine&) = delete;
	NetworkSampleCheckMachine(NetworkSampleVisuals* pVisuals = nullptr);
	virtual ~NetworkSampleCheckMachine() = default;

public:
	bool expectsErrors = false; // of the engine, otherwise a logged one fails the check

	NetworkSampleSession& GetSession();
	Scene& GetScene();
	Registry& GetRegistry();
	PhysicsWorld& GetPhysics();
	AudioSystem& GetAudio();

	// bodies in the world, the static ones too
	std::size_t CountBodies() const;
	DirectX::XMFLOAT3 GetPosition(Entity entity);

protected:
	virtual void OnFixedUpdate(float fixedDeltaTime) override;
	virtual void OnUpdate(float deltaTime) override;

private:
	std::unique_ptr<NetworkSampleSession> m_session;
};

class NetworkSampleCheck
{
public:
	static constexpr float frameTime = 1.0f / 60.0f;

public:
	NetworkSampleCheckMachine& AddMachine(NetworkSampleVisuals* pVisuals = nullptr);

	// runs after the machines in every step
	void AddUpdate(std::function<void(float)> update);

	void Step();
	void Run(float seconds);
	// fails when the condition does not become true in time
	void Wait(const std::string& what, const std::function<bool()>& condition, float timeLimit = 10.0f);
	void Require(bool condition, const std::string& what) const;

	// a server on a free port, without a player of its own
	NetworkSampleCheckMachine& AddServer(NetworkSampleSessionOptions options = {}, NetworkSampleVisuals* pVisuals = nullptr);
	// waits until it joined
	NetworkSampleCheckMachine& AddClient(const NetworkSampleCheckMachine& server, NetworkSampleSessionOptions options = {}, NetworkSampleVisuals* pVisuals = nullptr);
	// hosts on a free port
	NetworkSampleCheckMachine& AddHost(NetworkSampleSessionOptions options = {});
	// waits until it joined
	NetworkSampleCheckMachine& AddPeer(const NetworkSampleCheckMachine& host, NetworkSampleSessionOptions options = {});

	// waits until the request is finished
	NetworkSampleRequestInfo WaitRequest(NetworkSampleCheckMachine& machine, std::uint32_t number, float timeLimit = 10.0f);

	// throws if a session logged an error of the engine
	void RequireNoErrors();
	std::string GetLogTails() const;

private:
	std::vector<std::unique_ptr<NetworkSampleCheckMachine>> m_machines;
	std::vector<std::function<void(float)>> m_updates;
	std::chrono::steady_clock::time_point m_nextFrame = std::chrono::steady_clock::now();
	float m_time = 0.0f;
};

struct NetworkSampleCheckCase
{
	const char* name;
	void (*pFunction)(NetworkSampleCheck&);
};

void AddNetworkSampleConnectionChecks(std::vector<NetworkSampleCheckCase>& checks);
void AddNetworkSampleSceneChecks(std::vector<NetworkSampleCheckCase>& checks);
void AddNetworkSamplePeerChecks(std::vector<NetworkSampleCheckCase>& checks);
