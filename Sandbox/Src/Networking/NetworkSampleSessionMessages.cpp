#include "NetworkSampleSession.h"

#include "Ecs/Registry.h"
#include "Error/ErrorHandler.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Scene.h"
#include "Scene/Systems/PhysicsSystem.h"

namespace
{
	constexpr std::size_t maxChatLines = 200;
	constexpr std::size_t maxRequests = 100;
	constexpr float maxSlowDelay = 30.0f;

	NetworkSampleRequestState GetRequestState(NetworkRequestStatus status)
	{
		switch (status)
		{
			case NetworkRequestStatus::Confirmed: return NetworkSampleRequestState::Confirmed;
			case NetworkRequestStatus::Rejected: return NetworkSampleRequestState::Rejected;
			case NetworkRequestStatus::TimedOut: return NetworkSampleRequestState::TimedOut;
			case NetworkRequestStatus::ConnectionLost:
			default: return NetworkSampleRequestState::ConnectionLost;
		}
	}
}

void NetworkSampleSession::SetRequestHandlers()
{
	m_endpoint->SetRequestHandler<EchoRequestPacket>([](ConnectionId, const EchoRequestPacket& request, NetworkResponder responder)
		{
			responder.Confirm(EchoConfirmationPacket{ request.timestamp });
		});

	m_endpoint->SetRequestHandler<SlowRequestPacket>([this](ConnectionId, const SlowRequestPacket& request, NetworkResponder responder)
		{
			if (!(request.delay >= 0.0f && request.delay <= maxSlowDelay))
				return responder.Reject(NetworkSampleRejection::BadRequest, "bad delay");

			m_slowAnswers.emplace_back(std::move(responder), request.delay);
		});

	m_endpoint->SetRequestHandler<UnansweredRequestPacket>([this](ConnectionId, const UnansweredRequestPacket&, NetworkResponder)
		{
			Log("dropped a request without an answer");
		});

	// pushes go to the server, or to the owner in peer to peer
	if (m_pServer != nullptr || m_pPeer != nullptr)
	{
		m_endpoint->SetRequestHandler<PushRequestPacket>([this](ConnectionId connection, const PushRequestPacket& request, NetworkResponder responder)
			{
				Remote* pRemote = GetRemote(connection);
				Entity player;

				if (pRemote != nullptr)
				{
					for (const Entity entity : GetObjects(NetworkSampleObjectKind::Player))
						if (m_scene.GetRegistry().Get<NetworkSampleObject>(entity).creator == pRemote->machine)
							player = entity;
				}

				if (player.IsNull())
					return responder.Reject(NetworkSampleRejection::NotJoined, "you have no player here");

				if (!pRemote->effects.Take())
					return responder.Reject(NetworkSampleRejection::RateLimited, "too many pushes");

				const DirectX::XMFLOAT3& direction = request.direction;
				const float lengthSquared = direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;

				if (!(lengthSquared > 0.01f && lengthSquared < 100.0f))
					return responder.Reject(NetworkSampleRejection::BadRequest, "bad direction");

				responder.Confirm(DoPush(player, direction));
			});
	}

	if (m_pServer != nullptr || m_options.role == NetworkSampleRole::PeerHost || m_options.role == NetworkSampleRole::Introducer)
	{
		m_endpoint->SetRequestHandler<JoinRequestPacket>([this](ConnectionId connection, const JoinRequestPacket& request, NetworkResponder responder)
			{
				Remote* pRemote = GetRemote(connection);

				if (pRemote == nullptr || pRemote->hasJoined)
					return responder.Reject(NetworkSampleRejection::NotAllowed, "joined already");

				if (!IsValidSampleText(request.name, maxSampleNameLength) || !IsValidSampleColor(request.color))
					return responder.Reject(NetworkSampleRejection::BadRequest, "bad name or color");

				pRemote->hasJoined = true;

				JoinConfirmationPacket confirmation;
				confirmation.machine = pRemote->machine;
				confirmation.motd = m_options.motd;

				// peers create their players themselves
				if (m_pServer != nullptr)
				{
					NetworkSampleSpawnData data;
					data.kind = NetworkSampleObjectKind::Player;
					data.color = request.color;
					data.creator = pRemote->machine;
					data.name = request.name;

					pRemote->player = SpawnOwned(data, GetSpawnPoint(pRemote->machine));
					confirmation.player = GetId(pRemote->player);

					if (m_options.visibleDistance)
						m_replicator->SetViewer(connection, pRemote->player);
				}

				Log(request.name + " joined as machine " + std::to_string(pRemote->machine.value));
				responder.Confirm(confirmation);
			});
	}

	if (m_pServer == nullptr)
		return;

	m_endpoint->SetRequestHandler<SpawnRequestPacket>([this](ConnectionId connection, const SpawnRequestPacket& request, NetworkResponder responder)
		{
			Remote* pRemote = GetRemote(connection);

			if (pRemote == nullptr || !pRemote->hasJoined)
				return responder.Reject(NetworkSampleRejection::NotJoined, "join first");

			if (!pRemote->spawns.Take())
				return responder.Reject(NetworkSampleRejection::RateLimited, "too many spawns");

			Entity entity;
			std::string error;

			if (const std::uint32_t code = TrySpawn(request.data, request.position, pRemote->machine, entity, error))
				return responder.Reject(code, error);

			responder.Confirm(SpawnConfirmationPacket{ GetId(entity) });
		});

	m_endpoint->SetRequestHandler<RemoveRequestPacket>([this](ConnectionId connection, const RemoveRequestPacket& request, NetworkResponder responder)
		{
			Remote* pRemote = GetRemote(connection);

			if (pRemote == nullptr || !pRemote->hasJoined)
				return responder.Reject(NetworkSampleRejection::NotJoined, "join first");

			std::string error;

			if (const std::uint32_t code = TryRemove(FindEntity(request.id), pRemote->machine, error))
				return responder.Reject(code, error);

			responder.Confirm(RemoveConfirmationPacket{});
		});

	m_endpoint->SetRequestHandler<TeleportRequestPacket>([this](ConnectionId connection, const TeleportRequestPacket& request, NetworkResponder responder)
		{
			Remote* pRemote = GetRemote(connection);

			if (pRemote == nullptr || !pRemote->hasJoined || !m_scene.IsAlive(pRemote->player))
				return responder.Reject(NetworkSampleRejection::NotJoined, "join first");

			if (!IsValidSamplePosition(request.position))
				return responder.Reject(NetworkSampleRejection::BadRequest, "bad position");

			if (!pRemote->effects.Take())
				return responder.Reject(NetworkSampleRejection::RateLimited, "too many teleports");

			PhysicsSystem::Teleport(m_scene.GetRegistry(), pRemote->player, request.position, { 0.0f, 0.0f, 0.0f, 1.0f });
			responder.Confirm(TeleportConfirmationPacket{});
		});
}

std::uint32_t NetworkSampleSession::AddRequest(const std::string& kind)
{
	NetworkSampleRequestInfo request;
	request.number = ++m_requestNumber;
	request.kind = kind;
	request.startTime = m_time;

	m_requests.push_back(std::move(request));

	while (m_requests.size() > maxRequests)
		m_requests.pop_front();

	return m_requestNumber;
}

NetworkSampleRequestInfo* NetworkSampleSession::FindRequest(std::uint32_t number)
{
	for (NetworkSampleRequestInfo& request : m_requests)
		if (request.number == number)
			return &request;

	return nullptr;
}

void NetworkSampleSession::FinishRequest(std::uint32_t number, NetworkSampleRequestState state, std::uint32_t code, const std::string& text)
{
	NetworkSampleRequestInfo* pRequest = FindRequest(number);

	if (pRequest == nullptr)
		return;

	pRequest->state = state;
	pRequest->code = code;

	// a confirmation may have written one already
	if (!text.empty())
		pRequest->text = text;
	pRequest->duration = static_cast<float>(m_time - pRequest->startTime);

	if (state == NetworkSampleRequestState::Rejected || state == NetworkSampleRequestState::TimedOut || state == NetworkSampleRequestState::ConnectionLost)
		Log("request " + pRequest->kind + " failed: " + (state == NetworkSampleRequestState::Rejected ? "rejected " + text
			: state == NetworkSampleRequestState::TimedOut ? std::string("timed out") : std::string("connection lost")));
}

template<NetworkPacket TConfirmation, NetworkPacket TRequest>
void NetworkSampleSession::Request(std::uint32_t number, ConnectionId target, const TRequest& request, float timeout,
	std::function<void(const TConfirmation&, NetworkSampleRequestInfo&)> onConfirmed)
{
	if (!m_endpoint)
		return FinishRequest(number, NetworkSampleRequestState::Rejected, 0, "there is nobody to ask");

	m_endpoint->SendRequest<TConfirmation>(target, request,
		[this, number, onConfirmed = std::move(onConfirmed)](const NetworkResult<TConfirmation>& result)
		{
			NetworkSampleRequestInfo* pRequest = FindRequest(number);

			if (result.IsConfirmed() && onConfirmed && pRequest != nullptr)
				onConfirmed(result.value, *pRequest);

			FinishRequest(number, GetRequestState(result.status), result.rejectionCode, result.text);
		}, timeout);
}

ConnectionId NetworkSampleSession::GetDefaultTarget() const
{
	if (!m_endpoint)
		return {};

	if (m_pClient != nullptr)
		return m_pClient->GetConnection();

	if (m_pPeer != nullptr && m_pPeer->GetHostConnection())
		return m_pPeer->GetHostConnection();

	return m_endpoint->GetConnections().empty() ? ConnectionId{} : m_endpoint->GetConnections().front();
}

void NetworkSampleSession::RequestJoin(ConnectionId connection)
{
	const std::uint32_t number = AddRequest("join");

	Request<JoinConfirmationPacket>(number, connection, JoinRequestPacket{ m_options.name, m_options.color }, 10.0f,
		[this](const JoinConfirmationPacket& confirmation, NetworkSampleRequestInfo& info)
		{
			info.entity = confirmation.player;
			m_isJoinConfirmed = true;
			m_motd = confirmation.motd;

			Log("joined as machine " + std::to_string(confirmation.machine.value) + ": " + m_motd);
		});
}

std::uint32_t NetworkSampleSession::Spawn(const NetworkSampleSpawnDescription& description)
{
	const std::uint32_t number = AddRequest("spawn");

	NetworkSampleSpawnData data;
	data.kind = description.kind;
	data.shape = static_cast<std::uint8_t>(description.shape);
	data.size = description.size;
	data.color = description.color;
	data.sound = description.sound;

	if (!IsReady() || m_options.role == NetworkSampleRole::Introducer)
	{
		FinishRequest(number, NetworkSampleRequestState::Rejected, NetworkSampleRejection::NotJoined, "not in a session as a player");
	}
	else if (m_pClient != nullptr)
	{
		Request<SpawnConfirmationPacket>(number, GetDefaultTarget(), SpawnRequestPacket{ data, description.position }, 10.0f,
			[](const SpawnConfirmationPacket& confirmation, NetworkSampleRequestInfo& info) { info.entity = confirmation.id; });
	}
	else
	{
		Entity entity;
		std::string error;
		const std::uint32_t code = TrySpawn(data, description.position, GetMachineId(), entity, error);

		if (code == 0)
			FindRequest(number)->entity = GetId(entity);

		FinishRequest(number, code == 0 ? NetworkSampleRequestState::Confirmed : NetworkSampleRequestState::Rejected, code, error);
	}

	return number;
}

std::uint32_t NetworkSampleSession::Remove(Entity entity)
{
	const std::uint32_t number = AddRequest("remove");

	if (!IsReady())
		FinishRequest(number, NetworkSampleRequestState::Rejected, NetworkSampleRejection::NotJoined, "not in a session");
	else if (m_pClient != nullptr)
		Request<RemoveConfirmationPacket>(number, GetDefaultTarget(), RemoveRequestPacket{ GetId(entity) });
	else
	{
		std::string error;
		const std::uint32_t code = TryRemove(entity, GetMachineId(), error);

		FinishRequest(number, code == 0 ? NetworkSampleRequestState::Confirmed : NetworkSampleRequestState::Rejected, code, error);
	}

	return number;
}

std::uint32_t NetworkSampleSession::Push(const DirectX::XMFLOAT3& direction)
{
	const std::uint32_t number = AddRequest("push");

	const auto onConfirmed = [](const PushConfirmationPacket& confirmation, NetworkSampleRequestInfo& info)
		{
			info.entity = confirmation.id;
			info.distance = confirmation.distance;
			info.text = confirmation.isHit ? "hit" : "miss";
		};

	if (!IsReady() || (m_pClient == nullptr && GetLocalPlayer().IsNull()))
		FinishRequest(number, NetworkSampleRequestState::Rejected, NetworkSampleRejection::NotJoined, "there is no player");
	else if (m_pClient != nullptr)
		Request<PushConfirmationPacket>(number, GetDefaultTarget(), PushRequestPacket{ direction }, 10.0f, onConfirmed);
	else
	{
		const PushConfirmationPacket result = DoPush(GetLocalPlayer(), direction);
		const Entity target = FindEntity(result.id);
		const NetworkSampleObject* pObject = m_scene.GetRegistry().TryGet<NetworkSampleObject>(target);

		// only the owner can move what was hit
		if (m_pPeer != nullptr && pObject != nullptr && pObject->isReplica && pObject->kind == NetworkSampleObjectKind::Prop)
			Request<PushConfirmationPacket>(number, m_pPeer->GetConnection(pObject->creator), PushRequestPacket{ direction }, 10.0f, onConfirmed);
		else
		{
			onConfirmed(result, *FindRequest(number));
			FinishRequest(number, NetworkSampleRequestState::Confirmed, 0, result.isHit ? "hit" : "miss");
		}
	}

	return number;
}

std::uint32_t NetworkSampleSession::Teleport(const DirectX::XMFLOAT3& position)
{
	const std::uint32_t number = AddRequest("teleport");

	if (!IsReady() || (m_pClient == nullptr && GetLocalPlayer().IsNull()))
		FinishRequest(number, NetworkSampleRequestState::Rejected, NetworkSampleRejection::NotJoined, "there is no player");
	else if (m_pClient != nullptr)
		Request<TeleportConfirmationPacket>(number, GetDefaultTarget(), TeleportRequestPacket{ position });
	else if (!IsValidSamplePosition(position))
		FinishRequest(number, NetworkSampleRequestState::Rejected, NetworkSampleRejection::BadRequest, "bad position");
	else
	{
		PhysicsSystem::Teleport(m_scene.GetRegistry(), GetLocalPlayer(), position, { 0.0f, 0.0f, 0.0f, 1.0f });
		FinishRequest(number, NetworkSampleRequestState::Confirmed);
	}

	return number;
}

std::uint32_t NetworkSampleSession::SendEcho(ConnectionId target)
{
	const std::uint32_t number = AddRequest("echo");

	Request<EchoConfirmationPacket>(number, target ? target : GetDefaultTarget(), EchoRequestPacket{ m_time });

	return number;
}

std::uint32_t NetworkSampleSession::SendSlow(float delay, float timeout, ConnectionId target)
{
	const std::uint32_t number = AddRequest("slow");

	Request<SlowConfirmationPacket>(number, target ? target : GetDefaultTarget(), SlowRequestPacket{ delay }, timeout);

	return number;
}

std::uint32_t NetworkSampleSession::SendUnanswered(ConnectionId target)
{
	const std::uint32_t number = AddRequest("unanswered");

	Request<SlowConfirmationPacket>(number, target ? target : GetDefaultTarget(), UnansweredRequestPacket{});

	return number;
}

std::uint32_t NetworkSampleSession::SendUnhandled(ConnectionId target)
{
	const std::uint32_t number = AddRequest("unhandled");

	Request<SlowConfirmationPacket>(number, target ? target : GetDefaultTarget(), UnhandledRequestPacket{});

	return number;
}

void NetworkSampleSession::ReceiveChat(MachineId sender, const std::string& text)
{
	std::string name = "machine " + std::to_string(sender.value);

	for (const Entity entity : GetObjects(NetworkSampleObjectKind::Player))
	{
		const NetworkSampleObject& object = m_scene.GetRegistry().Get<NetworkSampleObject>(entity);

		if (object.creator == sender)
			name = object.name;
	}

	m_chat.push_back({ m_time, sender, name, text });

	while (m_chat.size() > maxChatLines)
		m_chat.pop_front();

	m_counters.chatsReceived++;
	Log("<" + name + "> " + text);

	if (m_pVisuals != nullptr)
		m_pVisuals->OnChat(sender, name, text);
}

bool NetworkSampleSession::SendChat(const std::string& text)
{
	if (!IsReady() || !IsValidSampleText(text, maxSampleChatLength))
		return false;

	const MachineId own = GetMachineId();

	if (m_pClient != nullptr)
		m_pClient->Send(ChatPacket{ own, text });
	else
		SendToAll(ChatPacket{ own, text });

	ReceiveChat(own, text);

	return true;
}

void NetworkSampleSession::EmitEffect(const EffectPacket& packet)
{
	m_counters.effects++;

	if (m_pVisuals != nullptr)
		m_pVisuals->OnEffect(packet.kind, packet.position, packet.sound, packet.sender);
}

void NetworkSampleSession::SendEffect(NetworkSampleEffectKind kind, const DirectX::XMFLOAT3& position, NetworkSampleSound sound)
{
	// shots and hits come from the simulation
	if (!IsReady() || kind == NetworkSampleEffectKind::Shot || kind == NetworkSampleEffectKind::Hit || !IsValidSamplePosition(position))
		return;

	const EffectPacket effect{ kind, sound, GetMachineId(), position };

	if (m_pClient != nullptr)
		m_pClient->Send(effect, NetworkDelivery::Unreliable);
	else
		SendToAll(effect, NetworkDelivery::Unreliable);

	EmitEffect(effect);
}

void NetworkSampleSession::SendHighlight(Entity entity)
{
	const HighlightPacket packet{ GetId(entity) };

	if (!IsReady() || packet.id.IsNull())
		return;

	if (m_pClient != nullptr)
		m_pClient->Send(packet);
	else
		SendToAll(packet);

	m_counters.highlights++;

	if (m_pVisuals != nullptr)
		m_pVisuals->OnHighlight(entity);
}

bool NetworkSampleSession::SendBlob(std::size_t size, NetworkDelivery delivery)
{
	if (!m_endpoint)
		return false;

	BlobPacket packet;
	packet.number = ++m_blobNumber;
	packet.data.resize(size);

	for (std::size_t i = 0; i < size; i++)
		packet.data[i] = static_cast<std::byte>((i * 31 + packet.number) & 0xFF);

	packet.checksum = GetSampleChecksum(packet.data);

	try
	{
		m_endpoint->Broadcast(packet, delivery);
		return true;
	}
	catch (ErrorHandler::Exception& exception)
	{
		// too large for the engine, which is expected from tests of the limits
		m_lastError = exception.what();
		Log("a blob of " + std::to_string(size) + " bytes was refused: " + m_lastError);
	}

	return false;
}

void NetworkSampleSession::Disconnect(ConnectionId connection, const std::string& text)
{
	if (m_endpoint)
		m_endpoint->Disconnect(connection, text);
}

void NetworkSampleSession::AddScore(MachineId machine, std::uint32_t score)
{
	m_scores[machine] += score;

	SendToAll(ScoreUpdatePacket{ machine, m_scores[machine] });
}
