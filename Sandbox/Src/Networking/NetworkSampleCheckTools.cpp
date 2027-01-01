#include "NetworkSampleCheckTools.h"

#include "Ecs/Registry.h"
#include "Physics/PhysicsBody.h"
#include "Scene/Components/TransformComponent.h"

#include <thread>

namespace
{
	constexpr float checkTimeLimit = 90.0f;
}

NetworkSampleCheckMachine::NetworkSampleCheckMachine(NetworkSampleVisuals* pVisuals)
	:
	HeadlessApplication()
{
	m_session = std::make_unique<NetworkSampleSession>(scene, *physics, pVisuals);
}

NetworkSampleSession& NetworkSampleCheckMachine::GetSession()
{
	return *m_session;
}

Scene& NetworkSampleCheckMachine::GetScene()
{
	return scene;
}

Registry& NetworkSampleCheckMachine::GetRegistry()
{
	return scene.GetRegistry();
}

PhysicsWorld& NetworkSampleCheckMachine::GetPhysics()
{
	return *physics;
}

AudioSystem& NetworkSampleCheckMachine::GetAudio()
{
	return *audio;
}

std::size_t NetworkSampleCheckMachine::CountBodies() const
{
	PhysicsQueryFilter filter;
	filter.includeTriggers = true;

	return physics->OverlapBox({ 0.0f, 0.0f, 0.0f }, { 1000.0f, 1000.0f, 1000.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, filter).size();
}

DirectX::XMFLOAT3 NetworkSampleCheckMachine::GetPosition(Entity entity)
{
	if (!scene.IsAlive(entity))
		throw NetworkSampleCheckFailure("an expected entity is not there");

	return scene.GetRegistry().Get<TransformComponent>(entity).GetPosition();
}

void NetworkSampleCheckMachine::OnFixedUpdate(float fixedDeltaTime)
{
	m_session->FixedUpdate(fixedDeltaTime);
}

void NetworkSampleCheckMachine::OnUpdate(float deltaTime)
{
	m_session->Update(deltaTime);
}

NetworkSampleCheckMachine& NetworkSampleCheck::AddMachine(NetworkSampleVisuals* pVisuals)
{
	m_machines.push_back(std::make_unique<NetworkSampleCheckMachine>(pVisuals));
	m_machines.back()->Initialize();

	return *m_machines.back();
}

void NetworkSampleCheck::AddUpdate(std::function<void(float)> update)
{
	m_updates.push_back(std::move(update));
}

void NetworkSampleCheck::Step()
{
	m_time += frameTime;

	if (m_time > checkTimeLimit)
		throw NetworkSampleCheckFailure("the time limit of the whole check is over");

	for (const auto& machine : m_machines)
		machine->Step(frameTime);

	for (const auto& update : m_updates)
		update(frameTime);

	// real time, since timeouts and simulated latency count in it
	const auto frame = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<float>(frameTime));
	m_nextFrame = (std::max)(m_nextFrame + frame, std::chrono::steady_clock::now());

	std::this_thread::sleep_until(m_nextFrame);
}

void NetworkSampleCheck::Run(float seconds)
{
	for (float time = 0.0f; time < seconds; time += frameTime)
		Step();
}

void NetworkSampleCheck::Wait(const std::string& what, const std::function<bool()>& condition, float timeLimit)
{
	for (float time = 0.0f; !condition(); time += frameTime)
	{
		if (time > timeLimit)
			throw NetworkSampleCheckFailure("timed out waiting until " + what);

		Step();
	}
}

void NetworkSampleCheck::Require(bool condition, const std::string& what) const
{
	if (!condition)
		throw NetworkSampleCheckFailure(what);
}

NetworkSampleCheckMachine& NetworkSampleCheck::AddServer(NetworkSampleSessionOptions options, NetworkSampleVisuals* pVisuals)
{
	NetworkSampleCheckMachine& server = AddMachine(pVisuals);

	options.role = NetworkSampleRole::Server;
	options.port = 0;
	options.hasLocalPlayer = false; // so players are only those of clients

	Require(server.GetSession().Start(options), "the server did not start: " + server.GetSession().GetLastError());

	return server;
}

NetworkSampleCheckMachine& NetworkSampleCheck::AddClient(const NetworkSampleCheckMachine& server, NetworkSampleSessionOptions options,
	NetworkSampleVisuals* pVisuals)
{
	NetworkSampleCheckMachine& client = AddMachine(pVisuals);

	options.role = NetworkSampleRole::Client;
	options.port = const_cast<NetworkSampleCheckMachine&>(server).GetSession().GetPort();
	options.network.SetServerKey(*const_cast<NetworkSampleCheckMachine&>(server).GetSession().GetPublicKey());

	Require(client.GetSession().Start(options), "the client did not start: " + client.GetSession().GetLastError());
	Wait("the client joined", [&] { return client.GetSession().IsReady() && !client.GetSession().GetLocalPlayer().IsNull(); });

	return client;
}

NetworkSampleCheckMachine& NetworkSampleCheck::AddHost(NetworkSampleSessionOptions options)
{
	NetworkSampleCheckMachine& host = AddMachine();

	if (options.role != NetworkSampleRole::Introducer)
		options.role = NetworkSampleRole::PeerHost;

	options.port = 0;

	Require(host.GetSession().Start(options), "the host did not start: " + host.GetSession().GetLastError());

	return host;
}

NetworkSampleCheckMachine& NetworkSampleCheck::AddPeer(const NetworkSampleCheckMachine& host, NetworkSampleSessionOptions options)
{
	NetworkSampleCheckMachine& peer = AddMachine();

	options.role = NetworkSampleRole::PeerJoin;
	options.port = const_cast<NetworkSampleCheckMachine&>(host).GetSession().GetPort();
	options.network.SetServerKey(*const_cast<NetworkSampleCheckMachine&>(host).GetSession().GetPublicKey());

	Require(peer.GetSession().Start(options), "the peer did not start: " + peer.GetSession().GetLastError());
	Wait("the peer joined", [&] { return peer.GetSession().IsReady() && !peer.GetSession().GetLocalPlayer().IsNull(); });

	return peer;
}

NetworkSampleRequestInfo NetworkSampleCheck::WaitRequest(NetworkSampleCheckMachine& machine, std::uint32_t number, float timeLimit)
{
	Wait("request " + std::to_string(number) + " finished", [&]
		{
			const NetworkSampleRequestInfo* pRequest = machine.GetSession().GetRequest(number);

			return pRequest != nullptr && pRequest->state != NetworkSampleRequestState::Pending;
		}, timeLimit);

	return *machine.GetSession().GetRequest(number);
}

void NetworkSampleCheck::RequireNoErrors()
{
	for (const auto& machine : m_machines)
		Require(machine->expectsErrors || machine->GetSession().GetCounters().errors == 0, "a session logged an error: " + machine->GetSession().GetLastError());
}

std::string NetworkSampleCheck::GetLogTails() const
{
	std::string tails;

	for (std::size_t i = 0; i < m_machines.size(); i++)
	{
		const std::deque<NetworkSampleLogLine>& log = m_machines[i]->GetSession().GetLog();
		const std::size_t first = log.size() > 6 ? log.size() - 6 : 0;

		for (std::size_t line = first; line < log.size(); line++)
			tails += "\n    machine " + std::to_string(i) + ": " + log[line].text;
	}

	return tails;
}
