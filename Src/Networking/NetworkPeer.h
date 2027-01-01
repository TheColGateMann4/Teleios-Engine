#pragma once
#include "Networking/NetworkEndpoint.h"

// a machine of a peer to peer session, over UDP. One of them hosts and brings the others together,
// after that every two of them have a connection of their own
class NetworkPeer : public NetworkEndpoint
{
public:
	NetworkPeer() = default;
	NetworkPeer(const NetworkPeer&) = delete;
	NetworkPeer& operator=(const NetworkPeer&) = delete;
	NetworkPeer(NetworkPeer&&) = delete;
	NetworkPeer& operator=(NetworkPeer&&) = delete;

public:
	// throws for TCP. Nothing is opened yet
	static std::unique_ptr<NetworkPeer> Create(const NetworkOptions& options = {});

public: // session
	virtual void HostSession() = 0; // throws if in a session or if the port is taken
	// returns at once. Throws if in a session. Failure calls the disconnected handler with the connection to the host
	virtual void JoinSession(const std::string& host, std::uint16_t port) = 0;
	virtual void LeaveSession() = 0; // disconnects everyone

	// connections to other members follow after Joined, each is announced by the connected handler
	virtual NetworkPeerState GetState() const = 0;
	virtual std::uint16_t GetPort() const = 0; // 0 before the first session
	virtual const NetworkPublicKey& GetPublicKey() const = 0; // own one as host, which joining peers need
	virtual NetworkRole GetRole() const override final { return NetworkRole::Peer; }

	// used while hosting, as NetworkServer::SetAdmissionHandler. Members don't ask each other
	virtual void SetAdmissionHandler(AdmissionHandler handler) = 0;

public: // connections
	virtual ConnectionId GetConnection(MachineId machine) const = 0; // an established one
	virtual ConnectionId GetHostConnection() const = 0; // none when hosting or once the host left
	virtual bool IsIntroducerOnly(ConnectionId connection) const = 0; // of a host which is not a player
};
