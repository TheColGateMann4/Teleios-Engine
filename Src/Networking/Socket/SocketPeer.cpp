#include "SocketPeer.h"
#include "Networking/Socket/UdpTransport.h"
#include "Macros/ErrorMacros.h"

SocketPeer::SocketPeer(const NetworkOptions& options)
	:
	SocketPeer(WithKeyPair(options), HasKeyPair{})
{

}

SocketPeer::SocketPeer(const NetworkOptions& options, HasKeyPair)
	:
	SocketPeer(options, std::make_unique<UdpTransport>(WithAdmissionRoom(options)))
{

}

SocketPeer::SocketPeer(const NetworkOptions& options, std::unique_ptr<UdpTransport> transport)
	:
	SocketPeer(options, transport.get(), std::move(transport))
{

}

SocketPeer::SocketPeer(const NetworkOptions& options, UdpTransport* pTransport, std::unique_ptr<UdpTransport>&& transport)
	:
	SocketEndpoint(options, std::move(transport), false),
	m_options(options),
	m_pTransport(pTransport)
{
	THROW_INTERNAL_ERROR_IF("Peer to peer needs UDP", options.GetProtocol() != NetworkProtocol::Udp);
	THROW_INTERNAL_ERROR_IF("Max network message size is too small for peer to peer", options.GetMaxMessageSize() < PeerProtocol::minMessageSize);

	m_layer->SetMachineId({});
	m_layer->SetConnectedHandler([this](ConnectionId connection) { HandleConnected(connection); });
	m_layer->SetDisconnectedHandler([this](ConnectionId connection, DisconnectReason reason, const std::string& text)
		{
			HandleDisconnected(connection, reason, text);
		});

	SetSessionHandler(&SocketPeer::HandleJoin);
	SetSessionHandler(&SocketPeer::HandleSessionInfo);
	SetSessionHandler(&SocketPeer::HandleIntroduction);
}

void SocketPeer::Update(float deltaTime)
{
	m_layer->Update(deltaTime);

	// something which is not the host of a session would never answer
	if (m_state == NetworkPeerState::Joining && m_layer->IsEstablished(m_hostConnection))
	{
		m_joinWait += deltaTime;

		if (m_joinWait >= m_options.GetTimeout())
			m_layer->Close(m_hostConnection, DisconnectReason::Timeout, "the host did not answer as a session");
	}
}

void SocketPeer::SetConnectedHandler(ConnectedHandler handler)
{
	m_connectedHandler = handler ? std::make_shared<const ConnectedHandler>(std::move(handler)) : nullptr;
}

void SocketPeer::SetDisconnectedHandler(DisconnectedHandler handler)
{
	m_disconnectedHandler = handler ? std::make_shared<const DisconnectedHandler>(std::move(handler)) : nullptr;
}

void SocketPeer::SetAdmissionHandler(AdmissionHandler handler)
{
	m_layer->SetAdmissionHandler(std::move(handler));
}

void SocketPeer::HostSession()
{
	THROW_OBJECT_STATE_ERROR_IF("Network peer is already in a session", m_state != NetworkPeerState::None);

	m_pTransport->Listen(m_options.GetListenPort());

	ResetSession();
	m_layer->SetMachineId(serverMachineId);
	m_state = NetworkPeerState::Hosting;
}

void SocketPeer::JoinSession(const std::string& host, std::uint16_t port)
{
	THROW_OBJECT_STATE_ERROR_IF("Network peer is already in a session", m_state != NetworkPeerState::None);
	THROW_OBJECT_STATE_ERROR_IF("Joining needs the key of the host, or unknown servers have to be allowed", !CanConnect(m_options));

	m_pTransport->Open(m_options.GetListenPort());

	ResetSession();
	m_hostConnection = m_layer->Connect(host, port);
	m_state = NetworkPeerState::Joining;
}

void SocketPeer::LeaveSession()
{
	if (m_state == NetworkPeerState::None)
		return;

	m_pTransport->StopListening();

	// the application only knows about established ones
	for (const ConnectionId connection : m_layer->GetAllConnections())
		if (m_layer->IsEstablished(connection) && !(m_state == NetworkPeerState::Joining && connection == m_hostConnection))
			m_layer->Disconnect(connection, {});
		else
			m_layer->Discard(connection);

	ResetSession();
}

NetworkPeerState SocketPeer::GetState() const
{
	return m_state;
}

std::uint16_t SocketPeer::GetPort() const
{
	return m_layer->GetPort();
}

const NetworkPublicKey& SocketPeer::GetPublicKey() const
{
	return m_options.GetKeyPair()->GetPublicKey();
}

ConnectionId SocketPeer::GetConnection(MachineId machine) const
{
	for (const ConnectionId connection : m_layer->GetConnections())
		if (m_layer->GetMachineId(connection) == machine)
			return connection;

	return {};
}

ConnectionId SocketPeer::GetHostConnection() const
{
	return m_state == NetworkPeerState::Joined && m_layer->IsEstablished(m_hostConnection) ? m_hostConnection : ConnectionId{};
}

bool SocketPeer::IsIntroducerOnly(ConnectionId connection) const
{
	return connection && connection == m_hostConnection && m_isHostIntroducerOnly;
}

void SocketPeer::HandleConnected(ConnectionId connection)
{
	if (m_state == NetworkPeerState::Joining && connection == m_hostConnection)
	{
		PeerProtocol::Join join;

		for (const SocketAddress& address : GetLocalAddresses(m_pTransport->GetPort()))
			join.localAddresses.push_back(address.GetIp());

		// the host filters again and knows whether loopback makes sense
		join.localAddresses = PeerProtocol::FilterLocalAddresses(join.localAddresses, true);

		// announced to the application once the host has answered
		SendSessionPacket(connection, join);
		return;
	}

	// the first thing a member hears, so it knows what the host is when it announces it
	if (m_state == NetworkPeerState::Hosting)
		SendSessionPacket(connection, PeerProtocol::SessionInfo{ m_options.IsIntroducerOnly() });

	CallConnectedHandler(connection);
}

void SocketPeer::HandleDisconnected(ConnectionId connection, DisconnectReason reason, const std::string& text)
{
	m_members.erase(connection);
	m_peers.erase(connection);

	if (m_state == NetworkPeerState::Joining && connection == m_hostConnection)
	{
		// so the handler can try again
		ResetSession();
	}

	if (const auto handler = m_disconnectedHandler)
		(*handler)(connection, reason, text);
}

void SocketPeer::HandleJoin(ConnectionId connection, const PeerProtocol::Join& join)
{
	if (m_state != NetworkPeerState::Hosting || m_members.contains(connection))
	{
		m_layer->Fail(connection, "received a join which was not expected");
		return;
	}

	const SocketAddress address = m_pTransport->GetSocketAddress(connection);

	Member& member = m_members[connection];
	member.observedAddress = address.GetIp();
	member.localAddresses = PeerProtocol::FilterLocalAddresses(join.localAddresses, address.GetScope() == AddressScope::Loopback);

	for (const auto& [other, data] : m_members)
	{
		if (other == connection || !m_layer->IsEstablished(other))
			continue;

		const CryptoKey secret = CryptoKey::Random();

		Introduce(connection, other, secret);
		Introduce(other, connection, secret);
	}
}

void SocketPeer::Introduce(ConnectionId to, ConnectionId other, const CryptoKey& secret)
{
	const Member& member = m_members.at(other);

	PeerProtocol::Introduction introduction;
	introduction.machine = m_layer->GetMachineId(other);
	introduction.observedAddress = member.observedAddress;
	introduction.localAddresses = member.localAddresses;
	introduction.secret = secret;

	SendSessionPacket(to, introduction);
}

void SocketPeer::HandleSessionInfo(ConnectionId connection, const PeerProtocol::SessionInfo& info)
{
	if (m_state != NetworkPeerState::Joining || connection != m_hostConnection)
	{
		m_layer->Fail(connection, "received session information which was not expected");
		return;
	}

	m_isHostIntroducerOnly = info.isIntroducerOnly;
	m_state = NetworkPeerState::Joined;
	CallConnectedHandler(connection);
}

void SocketPeer::HandleIntroduction(ConnectionId connection, const PeerProtocol::Introduction& introduction)
{
	const MachineId machine = introduction.machine;

	const bool isKnown = std::any_of(m_peers.begin(), m_peers.end(), [machine](const auto& peer) { return peer.second == machine; });

	if (m_state != NetworkPeerState::Joined || connection != m_hostConnection
		|| !machine || machine == serverMachineId || machine == m_layer->GetMachineId() || isKnown)
	{
		m_layer->Fail(connection, "received an introduction which was not expected");
		return;
	}

	// one connection is the one to the host
	if (m_peers.size() + 1 >= m_options.GetMaxConnections())
		return;

	const SocketAddress observed = SocketAddress::FromIp(introduction.observedAddress);
	std::vector<SocketAddress> candidates;

	if (observed.GetScope() != AddressScope::Invalid && introduction.observedAddress.port != 0)
		candidates.push_back(observed);

	for (const IpAddress& address : PeerProtocol::FilterLocalAddresses(introduction.localAddresses, observed.GetScope() == AddressScope::Loopback))
	{
		const SocketAddress candidate = SocketAddress::FromIp(address);

		if (std::find(candidates.begin(), candidates.end(), candidate) == candidates.end())
			candidates.push_back(candidate);
	}

	const ConnectionId peer = m_pTransport->StartPunching(introduction.secret, std::move(candidates), m_layer->GetMachineId(), machine);
	m_layer->AddConnection(peer, machine);
	m_peers.emplace(peer, machine);
}

void SocketPeer::CallConnectedHandler(ConnectionId connection)
{
	// a copy, so the handler can replace itself while it runs
	if (const auto handler = m_connectedHandler)
		(*handler)(connection);
}

void SocketPeer::ResetSession()
{
	m_layer->SetMachineId({});
	m_state = NetworkPeerState::None;
	m_hostConnection = {};
	m_isHostIntroducerOnly = false;
	m_joinWait = 0.0f;
	m_members.clear();
	m_peers.clear();
}
