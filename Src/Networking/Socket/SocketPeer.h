#pragma once
#include "Networking/NetworkPeer.h"
#include "Networking/Socket/PeerProtocol.h"
#include "Networking/Socket/SocketEndpoint.h"

class UdpTransport;

class SocketPeer : public SocketEndpoint<NetworkPeer>
{
public:
	explicit SocketPeer(const NetworkOptions& options);
	SocketPeer(const SocketPeer&) = delete;
	SocketPeer& operator=(const SocketPeer&) = delete;
	SocketPeer(SocketPeer&&) = delete;
	SocketPeer& operator=(SocketPeer&&) = delete;

public:
	virtual void Update(float deltaTime) override;
	virtual void SetConnectedHandler(ConnectedHandler handler) override;
	virtual void SetDisconnectedHandler(DisconnectedHandler handler) override;

	virtual void HostSession() override;
	virtual void JoinSession(const std::string& host, std::uint16_t port) override;
	virtual void LeaveSession() override;
	virtual NetworkPeerState GetState() const override;
	virtual std::uint16_t GetPort() const override;
	virtual const NetworkPublicKey& GetPublicKey() const override;
	virtual void SetAdmissionHandler(AdmissionHandler handler) override;

	virtual ConnectionId GetConnection(MachineId machine) const override;
	virtual ConnectionId GetHostConnection() const override;
	virtual bool IsIntroducerOnly(ConnectionId connection) const override;

private:
	// what the host knows about a member, to introduce it to the others
	struct Member
	{
		IpAddress observedAddress;
		std::vector<IpAddress> localAddresses;
	};

private:
	// so the transport and the peer get the same key pair
	struct HasKeyPair {};
	SocketPeer(const NetworkOptions& options, HasKeyPair);
	SocketPeer(const NetworkOptions& options, UdpTransport* pTransport, std::unique_ptr<UdpTransport>&& transport);
	SocketPeer(const NetworkOptions& options, std::unique_ptr<UdpTransport> transport);

	void HandleConnected(ConnectionId connection);
	void HandleDisconnected(ConnectionId connection, DisconnectReason reason, const std::string& text);
	void HandleJoin(ConnectionId connection, const PeerProtocol::Join& join);
	void HandleSessionInfo(ConnectionId connection, const PeerProtocol::SessionInfo& info);
	void HandleIntroduction(ConnectionId connection, const PeerProtocol::Introduction& introduction);
	void Introduce(ConnectionId to, ConnectionId other, const CryptoKey& secret);
	void CallConnectedHandler(ConnectionId connection);
	void ResetSession();

	// reserved packets, which the public functions don't allow
	template<typename T>
	void SetSessionHandler(void (SocketPeer::*handler)(ConnectionId, const T&))
	{
		m_layer->SetIndicationFunction(T::packetId, [this, handler](ConnectionId connection, std::span<const std::byte> body)
			{
				PacketReader reader(body);
				T packet;
				packet.Read(reader);

				if (!reader.IsValid() || !reader.IsAtEnd())
					return false;

				(this->*handler)(connection, packet);
				return true;
			});
	}

	template<typename T>
	void SendSessionPacket(ConnectionId connection, const T& packet)
	{
		PacketWriter writer;
		packet.Write(writer);
		m_layer->Send(connection, T::packetId, writer.GetData(), NetworkDelivery::Reliable);
	}

private:
	NetworkOptions m_options;
	UdpTransport* m_pTransport = nullptr; // owned by the layer

	NetworkPeerState m_state = NetworkPeerState::None;
	ConnectionId m_hostConnection; // kept after the host left
	bool m_isHostIntroducerOnly = false;
	float m_joinWait = 0.0f; // for the host to answer, once connected

	std::map<ConnectionId, Member> m_members; // of the host
	std::map<ConnectionId, MachineId> m_peers; // which the host introduced, also those still connecting

	std::shared_ptr<const ConnectedHandler> m_connectedHandler;
	std::shared_ptr<const DisconnectedHandler> m_disconnectedHandler;
};
