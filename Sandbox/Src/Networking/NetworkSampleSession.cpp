#include "NetworkSampleSession.h"

#include "Ecs/Registry.h"
#include "Error/ErrorHandler.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Scene.h"

namespace
{
	constexpr float inputInterval = 1.0f / 60.0f;
	constexpr float inputLifetime = 0.5f; // a player stops when no input arrives anymore
	constexpr float statisticsInterval = 0.5f;
	constexpr std::size_t maxLogLines = 500;
}

const char* GetDisconnectReasonName(DisconnectReason reason)
{
	switch (reason)
	{
		case DisconnectReason::LocalRequest: return "local request";
		case DisconnectReason::RemoteRequest: return "remote request";
		case DisconnectReason::Timeout: return "timeout";
		case DisconnectReason::ConnectionFailed: return "connection failed";
		case DisconnectReason::ServerFull: return "server full";
		case DisconnectReason::VersionMismatch: return "version mismatch";
		case DisconnectReason::ProtocolError: return "protocol error";
		case DisconnectReason::QueueFull: return "queue full";
		case DisconnectReason::Unreachable: return "unreachable";
		case DisconnectReason::Refused: return "refused";
		default: return "unknown";
	}
}

namespace
{
	// a game would ask for something of the player, not one password for everyone
	NetworkEndpoint::AdmissionHandler MakePasswordCheck(const std::string& password)
	{
		return [password](NetworkAdmission admission)
			{
				const std::span<const std::byte> expected = std::as_bytes(std::span(password));
				const std::span<const std::byte> sent = admission.GetCredentials();

				if (std::equal(sent.begin(), sent.end(), expected.begin(), expected.end()))
					admission.Accept();
				else
					admission.Refuse("wrong password");
			};
	}
}

bool NetworkSampleSession::Bucket::Take()
{
	if (tokens < 1.0f)
		return false;

	tokens -= 1.0f;
	return true;
}

void NetworkSampleSession::Bucket::Refill(float deltaTime)
{
	tokens = (std::min)(capacity, tokens + rate * deltaTime);
}

NetworkSampleSession::NetworkSampleSession(Scene& scene, PhysicsWorld& physics, NetworkSampleVisuals* pVisuals)
	:
	m_scene(scene),
	m_physics(physics),
	m_pVisuals(pVisuals)
{
	BuildWorld();
}

NetworkSampleSession::~NetworkSampleSession()
{
	StopNow();

	for (const Entity entity : m_world)
		if (m_scene.IsAlive(entity))
			m_scene.DestroyEntity(entity);
}

bool NetworkSampleSession::Start(const NetworkSampleSessionOptions& options)
{
	if (m_isUpdating)
	{
		m_pendingStart = options;
		m_isStopPending = false;
		return true;
	}

	return StartNow(options);
}

void NetworkSampleSession::Stop()
{
	if (m_isUpdating)
	{
		m_isStopPending = true;
		m_pendingStart.reset();
		return;
	}

	StopNow();
}

bool NetworkSampleSession::StartNow(const NetworkSampleSessionOptions& options)
{
	StopNow();

	m_options = options;
	m_lastError.clear();
	m_lastDisconnectReason.reset();
	m_lastDisconnectText.clear();

	try
	{
		NetworkOptions network = options.network;
		network.SetApplicationVersion(options.version);
		network.SetMaxMessageSize(maxSampleMessageSize);
		network.SetIntroducerOnly(options.role == NetworkSampleRole::Introducer);
		network.SetListenPort(options.role == NetworkSampleRole::Server || options.role == NetworkSampleRole::PeerHost
			|| options.role == NetworkSampleRole::Introducer ? options.port : std::uint16_t{ 0 });

		const bool isConnecting = options.role == NetworkSampleRole::Client || options.role == NetworkSampleRole::PeerJoin;
		const bool isWithoutKey = isConnecting && !network.GetServerKey();

		// the sample is for trying things out, a game would ship the key
		if (isWithoutKey)
			network.SetUnknownServersAllowed(true);

		if (isConnecting)
			network.SetCredentials(std::as_bytes(std::span(options.password)));

		switch (options.role)
		{
			case NetworkSampleRole::Server:
			{
				std::unique_ptr<NetworkServer> server = NetworkServer::Create(network);
				if (!options.password.empty())
					server->SetAdmissionHandler(MakePasswordCheck(options.password));

				m_pServer = server.get();
				m_endpoint = std::move(server);
				break;
			}
			case NetworkSampleRole::Client:
			{
				std::unique_ptr<NetworkClient> client = NetworkClient::Create(network);
				m_pClient = client.get();
				m_endpoint = std::move(client);
				break;
			}
			case NetworkSampleRole::PeerHost:
			case NetworkSampleRole::PeerJoin:
			case NetworkSampleRole::Introducer:
			{
				std::unique_ptr<NetworkPeer> peer = NetworkPeer::Create(network);
				// used while hosting
				if (!isConnecting && !options.password.empty())
					peer->SetAdmissionHandler(MakePasswordCheck(options.password));

				m_pPeer = peer.get();
				m_endpoint = std::move(peer);
				break;
			}
			case NetworkSampleRole::Offline:
			default:
				break;
		}

		if (m_endpoint)
		{
			EntityReplicatorOptions replication;

			if (options.visibleDistance)
				replication.SetVisibleDistance(*options.visibleDistance);

			m_replicator = EntityReplicator::Create(m_scene, *m_endpoint, replication);
			RegisterPrefabs();
			SetHandlers();
			SetRequestHandlers();
		}

		m_isRunning = true;

		if (isWithoutKey)
			Log("no server key given (-key), so someone in between could pretend to be the server");

		if (m_pClient != nullptr)
		{
			m_pClient->Connect(options.address, options.port);
			Log("connecting to " + options.address + ":" + std::to_string(options.port));
		}
		else if (options.role == NetworkSampleRole::PeerJoin)
		{
			m_pPeer->JoinSession(options.address, options.port);
			Log("joining " + options.address + ":" + std::to_string(options.port));
		}
		else if (m_pPeer != nullptr)
		{
			m_pPeer->HostSession();
			Log("hosting a session on port " + std::to_string(GetPort()));
		}
		else if (m_pServer != nullptr)
			Log("server listens on port " + std::to_string(GetPort()));
		else
			Log("started offline");

		if (const std::optional<NetworkPublicKey> key = GetPublicKey())
			Log("key for others (-key): " + key->ToString());

		const bool isOwnerOfWorld = options.role == NetworkSampleRole::Offline || options.role == NetworkSampleRole::Server
			|| options.role == NetworkSampleRole::PeerHost;

		if (isOwnerOfWorld && options.hasLift)
		{
			NetworkSampleSpawnData data;
			data.kind = NetworkSampleObjectKind::Lift;
			data.color = { 0.9f, 0.8f, 0.2f };
			m_lift = SpawnOwned(data, { 12.0f, 0.2f, 3.0f });
		}

		if (isOwnerOfWorld && options.hasLocalPlayer)
			SpawnLocalPlayer();

		return true;
	}
	catch (ErrorHandler::Exception& exception)
	{
		ReportError(exception.what());
	}
	catch (std::exception& exception)
	{
		ReportError(exception.what());
	}

	StopNow();
	return false;
}

void NetworkSampleSession::StopNow()
{
	m_isStopPending = false;

	const bool wasRunning = m_isRunning;

	// the replicator has to go first
	m_replicator.reset();
	m_endpoint.reset();
	m_pClient = nullptr;
	m_pServer = nullptr;
	m_pPeer = nullptr;
	m_isRunning = false;

	// callbacks of the endpoint are not called anymore
	m_slowAnswers.clear();

	for (NetworkSampleRequestInfo& request : m_requests)
		if (request.state == NetworkSampleRequestState::Pending)
			FinishRequest(request.number, NetworkSampleRequestState::Cancelled);

	std::vector<Entity> objects;

	m_scene.GetRegistry().ForEach<NetworkSampleObject>([&](Entity entity, const NetworkSampleObject& object)
		{
			if (!object.isStatic && m_scene.IsAlive(entity))
				objects.push_back(entity);
		});

	for (const Entity entity : objects)
		m_scene.DestroyEntity(entity);

	m_remotes.clear();
	m_scores.clear();
	m_input = {};
	m_inputSequence = 0;
	m_sinceInput = 0.0f;
	m_isJoinConfirmed = false;
	m_motd.clear();
	m_lift = {};
	m_liftTime = 0.0;

	if (wasRunning)
		Log("session stopped");
}

bool NetworkSampleSession::Reconnect()
{
	if (m_pClient == nullptr || m_pClient->GetState() != NetworkClientState::Disconnected)
		return false;

	try
	{
		m_pClient->Connect(m_options.address, m_options.port);
		return true;
	}
	catch (ErrorHandler::Exception& exception)
	{
		ReportError(exception.what());
	}

	return false;
}

void NetworkSampleSession::RunPending()
{
	if (m_pendingStart)
	{
		const NetworkSampleSessionOptions options = std::move(*m_pendingStart);
		m_pendingStart.reset();
		StartNow(options);
	}
	else if (m_isStopPending)
		StopNow();
}

void NetworkSampleSession::ReportError(const std::string& text)
{
	m_counters.errors++;
	m_lastError = text;
	Log("error: " + text);
}

void NetworkSampleSession::Update(float deltaTime)
{
	RunPending();

	if (!m_isRunning)
		return;

	m_isUpdating = true;

	try
	{
		m_time += deltaTime;

		if (m_endpoint)
		{
			m_endpoint->Update(deltaTime);
			m_replicator->Update(deltaTime);
		}

		if (!m_isStopPending && !m_pendingStart)
		{
			for (auto& [connection, remote] : m_remotes)
			{
				remote.chat.Refill(deltaTime);
				remote.effects.Refill(deltaTime);
				remote.spawns.Refill(deltaTime);

				remote.inputAge += deltaTime;

				if (remote.inputAge > inputLifetime)
					remote.input = {};
			}

			// peers get their machine id only once they are in the session
			const bool wantsPlayer = (m_options.role == NetworkSampleRole::PeerJoin
				|| (m_options.role == NetworkSampleRole::PeerHost && m_options.hasLocalPlayer));

			if (wantsPlayer && IsReady() && GetLocalPlayer().IsNull())
				SpawnLocalPlayer();

			UpdateClientInput(deltaTime);

			for (auto iterator = m_slowAnswers.begin(); iterator != m_slowAnswers.end();)
			{
				auto& [responder, remaining] = *iterator;
				remaining -= deltaTime;

				if (remaining > 0.0f)
				{
					++iterator;
					continue;
				}

				if (responder.CanAnswer())
					responder.Confirm(SlowConfirmationPacket{});

				iterator = m_slowAnswers.erase(iterator);
			}

			UpdateStatistics(deltaTime);

			if (m_endpoint)
				m_endpoint->Flush();
		}
	}
	catch (ErrorHandler::Exception& exception)
	{
		ReportError(exception.what());
		m_isStopPending = true;
	}
	catch (std::exception& exception)
	{
		ReportError(exception.what());
		m_isStopPending = true;
	}

	m_isUpdating = false;

	RunPending();
}

void NetworkSampleSession::UpdateClientInput(float deltaTime)
{
	if (m_pClient == nullptr || !IsReady())
		return;

	m_sinceInput += deltaTime;

	// at most 60 times per second, with a little tolerance for rounding
	if (m_sinceInput < inputInterval - 0.0001f)
		return;

	m_sinceInput = (std::min)((std::max)(m_sinceInput - inputInterval, 0.0f), inputInterval);

	const NetworkSampleInput input = m_options.isBot ? GetBotInput() : m_input;

	PlayerInputPacket packet;
	packet.sequence = ++m_inputSequence;
	packet.moveX = input.moveX;
	packet.moveZ = input.moveZ;
	packet.yaw = input.yaw;
	packet.buttons = input.buttons;

	m_pClient->Send(packet, NetworkDelivery::Unreliable);
}

void NetworkSampleSession::UpdateStatistics(float deltaTime)
{
	m_sinceStatistics += deltaTime;

	if (m_sinceStatistics < statisticsInterval || !m_endpoint)
		return;

	for (auto& [connection, remote] : m_remotes)
	{
		const NetworkStatistics statistics = m_endpoint->GetStatistics(connection);

		// zeros when the connection is gone
		remote.sendRate = statistics.bytesSent >= remote.lastBytesSent ? static_cast<float>(statistics.bytesSent - remote.lastBytesSent) / m_sinceStatistics : 0.0f;
		remote.receiveRate = statistics.bytesReceived >= remote.lastBytesReceived ? static_cast<float>(statistics.bytesReceived - remote.lastBytesReceived) / m_sinceStatistics : 0.0f;
		remote.lastBytesSent = statistics.bytesSent;
		remote.lastBytesReceived = statistics.bytesReceived;
	}

	m_sinceStatistics = 0.0f;
}

void NetworkSampleSession::SetHandlers()
{
	m_endpoint->SetConnectedHandler([this](ConnectionId connection) { HandleConnected(connection); });

	m_endpoint->SetDisconnectedHandler([this](ConnectionId connection, DisconnectReason reason, const std::string& text)
		{
			HandleDisconnected(connection, reason, text);
		});

	const bool isServer = m_pServer != nullptr;
	const bool isPeer = m_pPeer != nullptr;

	if (isServer)
	{
		m_endpoint->SetIndicationHandler<PlayerInputPacket>([this](ConnectionId connection, const PlayerInputPacket& packet)
			{
				Remote* pRemote = GetRemote(connection);

				if (pRemote == nullptr || !pRemote->hasJoined)
					return Ignore();

				m_counters.inputsReceived++;

				// wrap safe
				if (static_cast<std::int32_t>(packet.sequence - pRemote->inputSequence) <= 0)
				{
					m_counters.oldInputs++;
					return;
				}

				if (!(std::abs(packet.moveX) <= 1.01f) || !(std::abs(packet.moveZ) <= 1.01f) || !(std::abs(packet.yaw) <= 1000.0f))
					return Ignore();

				pRemote->inputSequence = packet.sequence;
				pRemote->input = { packet.moveX, packet.moveZ, packet.yaw, packet.buttons };
				pRemote->inputAge = 0.0f;
			});
	}

	m_endpoint->SetIndicationHandler<ChatPacket>([this](ConnectionId connection, const ChatPacket& packet)
		{
			Remote* pRemote = GetRemote(connection);

			if (pRemote == nullptr || !IsValidSampleText(packet.text, maxSampleChatLength))
				return Ignore();

			// a server relays, so only it says who wrote the message
			if (m_pClient != nullptr)
				return ReceiveChat(packet.sender, packet.text);

			if ((m_pServer != nullptr && !pRemote->hasJoined) || !pRemote->chat.Take())
				return Ignore();

			const MachineId sender = pRemote->machine;
			ReceiveChat(sender, packet.text);

			if (m_pServer != nullptr)
				SendToAll(ChatPacket{ sender, packet.text }, NetworkDelivery::Reliable, connection);
		});

	m_endpoint->SetIndicationHandler<EffectPacket>([this](ConnectionId connection, const EffectPacket& packet)
		{
			Remote* pRemote = GetRemote(connection);

			if (pRemote == nullptr || packet.kind >= NetworkSampleEffectKind::Count || packet.sound >= NetworkSampleSound::Count
				|| !IsValidSamplePosition(packet.position))
				return Ignore();

			EffectPacket effect = packet;

			if (m_pClient == nullptr)
			{
				const bool isOfAuthority = effect.kind == NetworkSampleEffectKind::Shot || effect.kind == NetworkSampleEffectKind::Hit;

				if ((m_pServer != nullptr && (isOfAuthority || !pRemote->hasJoined)) || !pRemote->effects.Take())
					return Ignore();

				effect.sender = pRemote->machine;
			}

			if (m_pServer != nullptr)
				SendToAll(effect, NetworkDelivery::Unreliable, connection);

			EmitEffect(effect);
		});

	m_endpoint->SetIndicationHandler<HighlightPacket>([this](ConnectionId connection, const HighlightPacket& packet)
		{
			Remote* pRemote = GetRemote(connection);

			if (pRemote == nullptr || packet.id.IsNull() || (m_pClient == nullptr && !pRemote->effects.Take()))
				return Ignore();

			if (m_pServer != nullptr)
				SendToAll(packet, NetworkDelivery::Reliable, connection);

			const Entity entity = FindEntity(packet.id);

			if (entity.IsNull())
				return;

			m_counters.highlights++;

			if (m_pVisuals != nullptr)
				m_pVisuals->OnHighlight(entity);
		});

	m_endpoint->SetIndicationHandler<BlobPacket>([this](ConnectionId connection, const BlobPacket& packet)
		{
			if (packet.data.size() > maxSampleBlobSize)
				return Ignore();

			const bool isIntact = GetSampleChecksum(packet.data) == packet.checksum;

			m_counters.blobsReceived++;

			if (!isIntact)
				m_counters.damagedBlobs++;

			Log("received a blob of " + std::to_string(packet.data.size()) + " bytes, " + (isIntact ? "intact" : "damaged"));

			m_endpoint->Send(connection, BlobReceiptPacket{ packet.number, static_cast<std::uint32_t>(packet.data.size()), isIntact });
		});

	m_endpoint->SetIndicationHandler<BlobReceiptPacket>([this](ConnectionId, const BlobReceiptPacket& packet)
		{
			if (packet.isIntact)
				m_counters.blobReceipts++;

			Log("blob " + std::to_string(packet.number) + " of " + std::to_string(packet.size) + " bytes arrived "
				+ (packet.isIntact ? "intact" : "damaged"));
		});

	if (m_pClient != nullptr)
	{
		m_endpoint->SetIndicationHandler<ScoreUpdatePacket>([this](ConnectionId, const ScoreUpdatePacket& packet)
			{
				m_scores[packet.machine] = packet.score;
			});
	}

	if (isPeer)
	{
		m_endpoint->SetIndicationHandler<ScoreUpdatePacket>([this](ConnectionId connection, const ScoreUpdatePacket& packet)
			{
				if (packet.machine != m_endpoint->GetMachineId(connection))
					return Ignore();

				m_scores[packet.machine] = packet.score;
			});

		m_endpoint->SetIndicationHandler<ImpulsePacket>([this](ConnectionId connection, const ImpulsePacket& packet)
			{
				Remote* pRemote = GetRemote(connection);
				const Entity entity = FindEntity(packet.id);
				const NetworkSampleObject* pObject = m_scene.GetRegistry().TryGet<NetworkSampleObject>(entity);
				const DirectX::XMFLOAT3& impulse = packet.impulse;
				const float lengthSquared = impulse.x * impulse.x + impulse.y * impulse.y + impulse.z * impulse.z;

				if (pRemote == nullptr || pObject == nullptr || pObject->isReplica || pObject->kind != NetworkSampleObjectKind::Prop
					|| !(lengthSquared <= 400.0f) || !pRemote->effects.Take())
					return Ignore();

				ApplyImpulse(entity, impulse);
			});
	}
}

void NetworkSampleSession::HandleConnected(ConnectionId connection)
{
	Remote& remote = m_remotes[connection];
	remote = {};
	remote.machine = m_endpoint->GetMachineId(connection);
	remote.chat = { 64.0f, 64.0f, 20.0f };
	remote.effects = { 64.0f, 64.0f, 30.0f };
	remote.spawns = { 20.0f, 20.0f, m_options.spawnsPerSecond };

	Log("connected to " + m_endpoint->GetAddress(connection) + ", machine " + std::to_string(remote.machine.value));

	if (m_pServer != nullptr)
	{
		// until it has a player, so that it is never sent everything
		if (m_options.visibleDistance)
			m_replicator->SetViewPosition(connection, GetSpawnPoint(remote.machine));

		for (const auto& [machine, score] : m_scores)
			m_endpoint->Send(connection, ScoreUpdatePacket{ machine, score });
	}
	else if (m_pClient != nullptr)
		RequestJoin(connection);
	else
	{
		const MachineId own = m_endpoint->GetMachineId();

		if (m_scores.contains(own))
			m_endpoint->Send(connection, ScoreUpdatePacket{ own, m_scores.at(own) });

		if (m_options.role == NetworkSampleRole::PeerJoin && connection == m_pPeer->GetHostConnection())
			RequestJoin(connection);
	}
}

void NetworkSampleSession::HandleDisconnected(ConnectionId connection, DisconnectReason reason, const std::string& text)
{
	m_lastDisconnectReason = reason;
	m_lastDisconnectText = text;

	Log(std::string("disconnected: ") + GetDisconnectReasonName(reason) + (text.empty() ? "" : " (" + text + ")"));

	if (m_pClient != nullptr)
		m_isJoinConfirmed = false;

	const auto remote = m_remotes.find(connection);

	if (remote == m_remotes.end())
		return;

	const MachineId machine = remote->second.machine;

	// the server removes everything of the one who left
	if (m_pServer != nullptr && machine)
	{
		std::vector<Entity> objects;

		m_scene.GetRegistry().ForEach<NetworkSampleObject>([&](Entity entity, const NetworkSampleObject& object)
			{
				if (object.creator == machine && !object.isStatic && m_scene.IsAlive(entity))
					objects.push_back(entity);
			});

		for (const Entity entity : objects)
			m_scene.DestroyEntity(entity);
	}

	m_scores.erase(machine);
	m_remotes.erase(remote);
}

bool NetworkSampleSession::IsRunning() const
{
	return m_isRunning;
}

bool NetworkSampleSession::HasLostSession() const
{
	if (!m_isRunning)
		return false;

	if (m_pClient != nullptr)
		return m_pClient->GetState() == NetworkClientState::Disconnected;

	return m_pPeer != nullptr && m_pPeer->GetState() == NetworkPeerState::None;
}

NetworkSampleRole NetworkSampleSession::GetRole() const
{
	return m_isRunning ? m_options.role : NetworkSampleRole::Offline;
}

const NetworkSampleSessionOptions& NetworkSampleSession::GetOptions() const
{
	return m_options;
}

bool NetworkSampleSession::IsReady() const
{
	if (!m_isRunning)
		return false;

	if (m_pClient != nullptr)
		return m_pClient->GetState() == NetworkClientState::Connected && m_isJoinConfirmed;

	if (m_pPeer != nullptr)
		return m_pPeer->GetState() == NetworkPeerState::Hosting || m_pPeer->GetState() == NetworkPeerState::Joined;

	return true;
}

std::string NetworkSampleSession::GetStatus() const
{
	if (!m_isRunning)
		return m_lastError.empty() ? "stopped" : "failed: " + m_lastError;

	const std::string disconnect = m_lastDisconnectReason
		? std::string(": ") + GetDisconnectReasonName(*m_lastDisconnectReason) + (m_lastDisconnectText.empty() ? "" : " (" + m_lastDisconnectText + ")")
		: "";

	if (m_pClient != nullptr)
	{
		switch (m_pClient->GetState())
		{
			case NetworkClientState::Connecting: return "connecting";
			case NetworkClientState::Connected: return m_isJoinConfirmed ? "joined" : "connected";
			case NetworkClientState::Disconnected:
			default: return "disconnected" + disconnect;
		}
	}

	if (m_pPeer != nullptr)
	{
		switch (m_pPeer->GetState())
		{
			case NetworkPeerState::Joining: return "joining";
			case NetworkPeerState::Joined: return "joined";
			case NetworkPeerState::Hosting: return "hosting on port " + std::to_string(m_pPeer->GetPort());
			case NetworkPeerState::None:
			default: return "not in a session" + disconnect;
		}
	}

	if (m_pServer != nullptr)
		return "listening on port " + std::to_string(m_pServer->GetPort());

	return "offline";
}

MachineId NetworkSampleSession::GetMachineId() const
{
	if (m_endpoint)
		return m_endpoint->GetMachineId();

	return m_isRunning ? serverMachineId : MachineId{};
}

std::uint16_t NetworkSampleSession::GetPort() const
{
	if (m_pServer != nullptr)
		return m_pServer->GetPort();

	return m_pPeer != nullptr ? m_pPeer->GetPort() : std::uint16_t{ 0 };
}

std::optional<NetworkPublicKey> NetworkSampleSession::GetPublicKey() const
{
	if (m_pServer != nullptr)
		return m_pServer->GetPublicKey();

	if (m_pPeer != nullptr && m_options.role != NetworkSampleRole::PeerJoin)
		return m_pPeer->GetPublicKey();

	return {};
}

const std::string& NetworkSampleSession::GetMotd() const
{
	return m_motd;
}

const std::string& NetworkSampleSession::GetLastError() const
{
	return m_lastError;
}

std::optional<DisconnectReason> NetworkSampleSession::GetLastDisconnectReason() const
{
	return m_lastDisconnectReason;
}

const std::string& NetworkSampleSession::GetLastDisconnectText() const
{
	return m_lastDisconnectText;
}

std::vector<NetworkSampleConnectionInfo> NetworkSampleSession::GetConnections() const
{
	std::vector<NetworkSampleConnectionInfo> connections;

	if (!m_endpoint)
		return connections;

	for (const ConnectionId connection : m_endpoint->GetConnections())
	{
		NetworkSampleConnectionInfo info;
		info.connection = connection;
		info.machine = m_endpoint->GetMachineId(connection);
		info.address = m_endpoint->GetAddress(connection);
		info.statistics = m_endpoint->GetStatistics(connection);

		if (const auto remote = m_remotes.find(connection); remote != m_remotes.end())
		{
			info.sendRate = remote->second.sendRate;
			info.receiveRate = remote->second.receiveRate;
		}

		connections.push_back(std::move(info));
	}

	return connections;
}

std::vector<NetworkSamplePlayerInfo> NetworkSampleSession::GetPlayers() const
{
	std::vector<NetworkSamplePlayerInfo> players;
	const MachineId own = GetMachineId();

	for (const Entity entity : GetObjects(NetworkSampleObjectKind::Player))
	{
		const NetworkSampleObject& object = m_scene.GetRegistry().Get<NetworkSampleObject>(entity);

		NetworkSamplePlayerInfo info;
		info.machine = object.creator;
		info.name = object.name;
		info.color = object.color;
		info.entity = entity;
		info.id = GetId(entity);
		info.isLocal = object.creator == own;

		if (const auto score = m_scores.find(object.creator); score != m_scores.end())
			info.score = score->second;

		for (const auto& [connection, remote] : m_remotes)
			if (remote.machine == object.creator)
				info.connection = connection;

		players.push_back(std::move(info));
	}

	std::sort(players.begin(), players.end(), [](const auto& left, const auto& right) { return left.machine < right.machine; });

	return players;
}

const std::deque<NetworkSampleChatLine>& NetworkSampleSession::GetChat() const
{
	return m_chat;
}

const std::deque<NetworkSampleLogLine>& NetworkSampleSession::GetLog() const
{
	return m_log;
}

const std::deque<NetworkSampleRequestInfo>& NetworkSampleSession::GetRequests() const
{
	return m_requests;
}

const NetworkSampleRequestInfo* NetworkSampleSession::GetRequest(std::uint32_t number) const
{
	for (const NetworkSampleRequestInfo& request : m_requests)
		if (request.number == number)
			return &request;

	return nullptr;
}

const NetworkSampleCounters& NetworkSampleSession::GetCounters() const
{
	return m_counters;
}

void NetworkSampleSession::SetLogSink(std::function<void(const std::string&)> sink)
{
	m_logSink = std::move(sink);
}

NetworkSampleSession::Remote* NetworkSampleSession::GetRemote(ConnectionId connection)
{
	const auto remote = m_remotes.find(connection);

	return remote != m_remotes.end() ? &remote->second : nullptr;
}

void NetworkSampleSession::Ignore()
{
	m_counters.ignoredPackets++;
}

void NetworkSampleSession::Log(const std::string& text)
{
	m_log.push_back({ m_time, text });

	while (m_log.size() > maxLogLines)
		m_log.pop_front();

	if (m_logSink)
		m_logSink(text);
}
