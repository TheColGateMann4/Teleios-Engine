// peer to peer sessions, hole punching and what servers and clients share with them
#include "NetworkTestTools.h"

#include "Networking/NetworkPeer.h"
#include "Networking/Socket/SocketPeer.h"
#include "Networking/Socket/UdpTransport.h"

#include <doctest/doctest.h>

#include <set>

using namespace NetworkTestTools;

namespace
{
	struct NotePacket
	{
		static constexpr std::uint16_t packetId = 30;
		std::uint32_t number = 0;

		void Write(PacketWriter& writer) const { writer.Write(number); }
		void Read(PacketReader& reader) { number = reader.Read<std::uint32_t>(); }
	};

	struct QuestionPacket
	{
		static constexpr std::uint16_t packetId = 31;
		std::uint32_t number = 0;

		void Write(PacketWriter& writer) const { writer.Write(number); }
		void Read(PacketReader& reader) { number = reader.Read<std::uint32_t>(); }
	};

	struct AnswerPacket
	{
		static constexpr std::uint16_t packetId = 32;
		std::uint32_t number = 0;

		void Write(PacketWriter& writer) const { writer.Write(number); }
		void Read(PacketReader& reader) { number = reader.Read<std::uint32_t>(); }
	};

	// lets tests send what only the engine may send
	class TestPeer : public SocketPeer
	{
	public:
		explicit TestPeer(const NetworkOptions& options) : SocketPeer(options) {}
		TestPeer(const TestPeer&) = delete;
		TestPeer& operator=(const TestPeer&) = delete;
		TestPeer(TestPeer&&) = delete;
		TestPeer& operator=(TestPeer&&) = delete;

		using SocketPeer::SendBytes;

		template<typename T>
		void SendReserved(ConnectionId connection, const T& packet)
		{
			PacketWriter writer;
			packet.Write(writer);
			SendBytes(connection, T::packetId, writer.GetData(), NetworkDelivery::Reliable);
		}
	};

	struct Node
	{
		struct Ended
		{
			ConnectionId connection;
			DisconnectReason reason = DisconnectReason::LocalRequest;
			MachineId machine;
		};

		TestPeer peer;
		std::vector<ConnectionId> connected;
		std::vector<Ended> ended;
		std::multiset<std::pair<std::uint32_t, std::uint32_t>> notes; // sender and number

		explicit Node(const NetworkOptions& options = {})
			:
			peer(options)
		{
			peer.SetConnectedHandler([this](ConnectionId connection) { connected.push_back(connection); });
			peer.SetDisconnectedHandler([this](ConnectionId connection, DisconnectReason reason, const std::string&)
				{
					ended.push_back({ connection, reason, peer.GetMachineId(connection) });
				});
			peer.SetIndicationHandler<NotePacket>([this](ConnectionId connection, const NotePacket& note)
				{
					notes.emplace(peer.GetMachineId(connection).value, note.number);
				});
			peer.SetRequestHandler<QuestionPacket>([](ConnectionId, const QuestionPacket& question, NetworkResponder responder)
				{
					if (question.number % 2 == 0)
						responder.Confirm(AnswerPacket{ question.number + 1 });
					else
						responder.Reject(question.number, "odd");
				});
		}

		bool HasEnded(DisconnectReason reason) const
		{
			return std::any_of(ended.begin(), ended.end(), [reason](const Ended& entry) { return entry.reason == reason; });
		}
	};

	using Nodes = std::vector<std::unique_ptr<Node>>;

	template<typename TCondition>
	bool PumpNodes(const Nodes& nodes, TCondition isDone, float deadline = 15.0f)
	{
		using Clock = std::chrono::steady_clock;

		const Clock::time_point start = Clock::now();
		Clock::time_point last = start;

		while (!isDone())
		{
			const Clock::time_point now = Clock::now();
			const float deltaTime = std::chrono::duration<float>(now - last).count();
			last = now;

			for (const auto& node : nodes)
				node->peer.Update(deltaTime);

			if (std::chrono::duration<float>(now - start).count() > deadline)
				return false;

			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}

		return true;
	}

	bool IsMesh(const Nodes& nodes)
	{
		return std::all_of(nodes.begin(), nodes.end(), [&](const auto& node)
			{
				return node->peer.GetState() != NetworkPeerState::None && node->connected.size() + 1 >= nodes.size()
					&& node->peer.GetConnections().size() == nodes.size() - 1;
			});
	}

	// the first node is the host
	void Join(Nodes& nodes, NetworkOptions options = {})
	{
		options.SetServerKey(nodes.front()->peer.GetPublicKey());
		nodes.push_back(std::make_unique<Node>(options));
		nodes.back()->peer.JoinSession("127.0.0.1", nodes.front()->peer.GetPort());
	}

	// a host and members, one after another so machine ids follow the order
	bool Form(Nodes& nodes, std::size_t count, const NetworkOptions& options = {})
	{
		nodes.push_back(std::make_unique<Node>(options));
		nodes.back()->peer.HostSession();

		while (nodes.size() < count)
		{
			Join(nodes, options);

			if (!PumpNodes(nodes, [&]() { return nodes.back()->peer.GetState() == NetworkPeerState::Joined; }))
				return false;
		}

		return PumpNodes(nodes, [&]() { return IsMesh(nodes); });
	}

	void CheckMachines(const Nodes& nodes)
	{
		std::set<std::uint32_t> machines;

		for (const auto& node : nodes)
			machines.insert(node->peer.GetMachineId().value);

		CHECK(machines.size() == nodes.size());

		for (const auto& node : nodes)
			for (const auto& other : nodes)
			{
				if (node == other)
					continue;

				const ConnectionId connection = node->peer.GetConnection(other->peer.GetMachineId());
				CHECK(connection);
				CHECK(node->peer.GetMachineId(connection) == other->peer.GetMachineId());
			}
	}

	// every node sends a note to all others
	bool CanAllTalk(const Nodes& nodes, std::uint32_t number)
	{
		for (const auto& node : nodes)
			node->peer.Broadcast(NotePacket{ number });

		return PumpNodes(nodes, [&]()
			{
				for (const auto& node : nodes)
					for (const auto& other : nodes)
						if (node != other && !node->notes.contains({ other->peer.GetMachineId().value, number }))
							return false;

				return true;
			});
	}

	// indication, request, confirmation and rejection between two members
	void CheckMessages(const Nodes& nodes, Node& first, Node& second)
	{
		const ConnectionId connection = first.peer.GetConnection(second.peer.GetMachineId());
		first.peer.Send(connection, NotePacket{ 500 });

		std::vector<NetworkResult<AnswerPacket>> results;
		const auto keep = [&results](const NetworkResult<AnswerPacket>& result) { results.push_back(result); };

		first.peer.SendRequest<AnswerPacket>(connection, QuestionPacket{ 4 }, keep);
		first.peer.SendRequest<AnswerPacket>(connection, QuestionPacket{ 7 }, keep);

		REQUIRE(PumpNodes(nodes, [&]() { return results.size() == 2 && second.notes.contains({ first.peer.GetMachineId().value, 500 }); }));
		CHECK(results[0].IsConfirmed());
		CHECK(results[0].value.number == 5);
		CHECK(results[1].status == NetworkRequestStatus::Rejected);
		CHECK(results[1].rejectionCode == 7);
	}

	SocketAddress Loopback(std::uint16_t port)
	{
		return SocketAddress::FromIp({ false, { 127, 0, 0, 1 }, port });
	}

	struct Recorder : NetworkTransportListener
	{
		unsigned int connected = 0;

		virtual void OnConnected(ConnectionId, MachineId, MachineId) override { connected++; }
		virtual void OnMessage(ConnectionId, std::vector<std::byte>) override {}
		virtual void OnDisconnected(ConnectionId, DisconnectReason, const std::string&) override {}
	};
}

TEST_SUITE("Network")
{
	TEST_CASE("Peers form a full mesh and talk")
	{
		Nodes nodes;
		REQUIRE(Form(nodes, 4));
		CheckMachines(nodes);

		Node& host = *nodes[0];
		CHECK(host.peer.GetState() == NetworkPeerState::Hosting);
		CHECK(host.peer.GetMachineId() == serverMachineId);
		CHECK_FALSE(host.peer.GetHostConnection());

		for (std::size_t i = 1; i < nodes.size(); i++)
		{
			CHECK(nodes[i]->peer.GetState() == NetworkPeerState::Joined);
			CHECK(nodes[i]->peer.GetMachineId(nodes[i]->peer.GetHostConnection()) == serverMachineId);
			CHECK_FALSE(nodes[i]->peer.IsIntroducerOnly(nodes[i]->peer.GetHostConnection()));
			CHECK(nodes[i]->connected.size() == 3);
		}

		CheckMessages(nodes, *nodes[1], *nodes[3]);
		CHECK(CanAllTalk(nodes, 1));
		CHECK_THROWS(host.peer.HostSession());
		CHECK_THROWS(nodes[1]->peer.JoinSession("127.0.0.1", host.peer.GetPort()));
	}

	TEST_CASE("Peers form a mesh over a bad network")
	{
		Nodes nodes;

		for (std::uint32_t i = 0; i < 4; i++)
		{
			NetworkOptions options;
			options.SetSimulation({ 0.2f, 0.0f, 0.05f, 0.03f, 100 + i });

			if (i > 0)
				options.SetServerKey(nodes[0]->peer.GetPublicKey());

			nodes.push_back(std::make_unique<Node>(options));
		}

		nodes[0]->peer.HostSession();

		for (std::size_t i = 1; i < nodes.size(); i++)
			nodes[i]->peer.JoinSession("127.0.0.1", nodes[0]->peer.GetPort());

		REQUIRE(PumpNodes(nodes, [&]() { return IsMesh(nodes); }, 20.0f));
		CheckMachines(nodes);
		CheckMessages(nodes, *nodes[2], *nodes[3]);
		CHECK(CanAllTalk(nodes, 1));
	}

	TEST_CASE("Peers come and go")
	{
		Nodes nodes;
		REQUIRE(Form(nodes, 3));

		// a late joiner connects to everyone
		Join(nodes);
		REQUIRE(PumpNodes(nodes, [&]() { return IsMesh(nodes); }));
		CheckMachines(nodes);

		const MachineId leaving = nodes[3]->peer.GetMachineId();
		nodes[3]->peer.LeaveSession();
		CHECK(nodes[3]->peer.GetState() == NetworkPeerState::None);

		REQUIRE(PumpNodes(nodes, [&]()
			{
				return nodes[3]->ended.size() == 3 && std::all_of(nodes.begin(), nodes.begin() + 3, [](const auto& node) { return node->ended.size() == 1; });
			}));

		for (std::size_t i = 0; i < 3; i++)
		{
			CHECK(nodes[i]->ended[0].reason == DisconnectReason::RemoteRequest);
			CHECK(nodes[i]->ended[0].machine == leaving);
		}

		std::unique_ptr<Node> left = std::move(nodes.back());
		nodes.pop_back();

		const std::uint16_t port = nodes[0]->peer.GetPort();
		nodes[0]->peer.LeaveSession();
		REQUIRE(PumpNodes(nodes, [&]() { return nodes[1]->ended.size() == 2 && nodes[2]->ended.size() == 2; }));

		std::unique_ptr<Node> host = std::move(nodes.front());
		nodes.erase(nodes.begin());

		for (const auto& node : nodes)
		{
			CHECK(node->peer.GetState() == NetworkPeerState::Joined);
			CHECK_FALSE(node->peer.GetHostConnection());
		}

		CHECK(CanAllTalk(nodes, 2));

		// both can start a new session
		host->peer.HostSession();
		CHECK(host->peer.GetPort() == port);
		left->peer.JoinSession("127.0.0.1", port);

		nodes.clear();
		nodes.push_back(std::move(host));
		nodes.push_back(std::move(left));
		CHECK(PumpNodes(nodes, [&]() { return nodes[1]->peer.GetState() == NetworkPeerState::Joined && nodes[0]->peer.GetConnections().size() == 1; }));
	}

	TEST_CASE("Peer host which only introduces, and a full session")
	{
		NetworkOptions hostOptions;
		hostOptions.SetIntroducerOnly(true);
		hostOptions.SetMaxConnections(2);

		Nodes nodes;
		nodes.push_back(std::make_unique<Node>(hostOptions));
		nodes[0]->peer.HostSession();
		Join(nodes);
		Join(nodes);
		REQUIRE(PumpNodes(nodes, [&]() { return IsMesh(nodes); }));

		for (std::size_t i = 1; i < 3; i++)
		{
			const ConnectionId hostConnection = nodes[i]->peer.GetHostConnection();
			CHECK(nodes[i]->peer.IsIntroducerOnly(hostConnection));

			for (const ConnectionId connection : nodes[i]->peer.GetConnections())
				if (connection != hostConnection)
					CHECK_FALSE(nodes[i]->peer.IsIntroducerOnly(connection));
		}

		Join(nodes);
		Node& refused = *nodes.back();
		REQUIRE(PumpNodes(nodes, [&]() { return !refused.ended.empty(); }));
		CHECK(refused.ended[0].reason == DisconnectReason::ServerFull);
		CHECK(refused.peer.GetState() == NetworkPeerState::None);
		CHECK(refused.connected.empty());
	}

	TEST_CASE("Failed join of a peer, then a successful one")
	{
		NetworkOptions options;
		options.SetTimeout(1.0f);
		// it joins several things one after another
		options.SetUnknownServersAllowed(true);

		// takes the datagrams and answers none of them
		const UdpSocket silent = UdpSocket::Open(0);

		Nodes nodes;
		nodes.push_back(std::make_unique<Node>(options));
		Node& node = *nodes[0];

		node.peer.JoinSession("127.0.0.1", silent.GetLocalPort());
		CHECK(node.peer.GetState() == NetworkPeerState::Joining);
		REQUIRE(PumpNodes(nodes, [&]() { return !node.ended.empty(); }));
		CHECK(node.ended[0].reason == DisconnectReason::Timeout);
		CHECK(node.peer.GetState() == NetworkPeerState::None);
		CHECK_FALSE(node.peer.GetMachineId());

		// a plain server accepts the connection, but is no session
		const std::unique_ptr<NetworkServer> server = NetworkServer::Create(options);
		node.peer.JoinSession("127.0.0.1", server->GetPort());
		REQUIRE(PumpNodes(nodes, [&]() { server->Update(0.001f); return node.ended.size() == 2; }));
		CHECK(node.ended[1].reason == DisconnectReason::Timeout);
		CHECK(node.peer.GetState() == NetworkPeerState::None);
		CHECK(node.connected.empty());

		Nodes session;
		REQUIRE(Form(session, 1, options));
		node.peer.JoinSession("127.0.0.1", session[0]->peer.GetPort());
		session.push_back(std::move(nodes[0]));
		CHECK(PumpNodes(session, [&]() { return IsMesh(session) && node.peer.GetState() == NetworkPeerState::Joined; }));

		NetworkOptions tcp;
		tcp.SetProtocol(NetworkProtocol::Tcp);
		CHECK_THROWS(NetworkPeer::Create(tcp));
	}

	TEST_CASE("Peers which can't reach each other stay in the session")
	{
		NetworkOptions options;
		options.SetTimeout(2.0f);

		NetworkOptions blockedOptions = options;
		NetworkSimulation simulation;
		simulation.loseHolePunching = true;
		blockedOptions.SetSimulation(simulation);

		Nodes nodes;
		REQUIRE(Form(nodes, 2, options));
		Join(nodes, blockedOptions);

		REQUIRE(PumpNodes(nodes, [&]() { return !nodes[1]->ended.empty() && !nodes[2]->ended.empty(); }));
		CHECK(nodes[1]->ended[0].reason == DisconnectReason::Unreachable);
		CHECK(nodes[1]->ended[0].machine == nodes[2]->peer.GetMachineId());
		CHECK(nodes[2]->ended[0].reason == DisconnectReason::Unreachable);
		CHECK(nodes[2]->ended[0].machine == nodes[1]->peer.GetMachineId());

		for (std::size_t i = 1; i < 3; i++)
		{
			CHECK(nodes[i]->peer.GetState() == NetworkPeerState::Joined);
			CHECK(nodes[i]->peer.GetHostConnection());
		}

		CHECK(nodes[0]->peer.GetConnections().size() == 2);
		CHECK(nodes[0]->ended.empty());
	}

	TEST_CASE("Session messages from the wrong side are protocol errors")
	{
		Nodes nodes;
		REQUIRE(Form(nodes, 3));

		Node& host = *nodes[0];
		Node& first = *nodes[1];
		Node& second = *nodes[2];
		Node* pReceiver = &host;
		const ConnectionId toHost = first.peer.GetHostConnection();
		const ConnectionId toSecond = first.peer.GetConnection(second.peer.GetMachineId());

		PeerProtocol::Introduction introduction;
		introduction.machine = { 77 };
		introduction.observedAddress = Loopback(1000).GetIp();

		SUBCASE("a second join")
		{
			first.peer.SendReserved(toHost, PeerProtocol::Join{});
		}
		SUBCASE("an introduction to the host")
		{
			first.peer.SendReserved(toHost, introduction);
		}
		SUBCASE("an introduction from a member")
		{
			first.peer.SendReserved(toSecond, introduction);
			pReceiver = &second;
		}
		SUBCASE("a join to a member")
		{
			first.peer.SendReserved(toSecond, PeerProtocol::Join{});
			pReceiver = &second;
		}
		SUBCASE("session information from a member")
		{
			first.peer.SendReserved(toSecond, PeerProtocol::SessionInfo{});
			pReceiver = &second;
		}

		REQUIRE(PumpNodes(nodes, [&]() { return !pReceiver->ended.empty() && !first.ended.empty(); }));
		CHECK(pReceiver->ended[0].reason == DisconnectReason::ProtocolError);
		CHECK(first.ended[0].reason == DisconnectReason::ProtocolError);
	}

	TEST_CASE("Forged punch datagrams do nothing")
	{
		using UdpProtocol::Kind;

		bool isDecider = false;

		SUBCASE("the side which chooses") { isDecider = true; }
		SUBCASE("the other side") { isDecider = false; }

		const MachineId local{ isDecider ? 2u : 3u };
		const MachineId remote{ isDecider ? 3u : 2u };
		const PunchToken token{ 11, 22 };
		const UdpProtocol::PunchKeys keys = UdpProtocol::PunchKeys::Derive(token);
		const Kind decisive = isDecider ? Kind::PunchAck : Kind::Select;

		UdpSocket raw = UdpSocket::Open(0);
		UdpTransport transport{ NetworkOptions{} };
		transport.Open(0);

		Recorder recorder;
		transport.StartPunching(token, { Loopback(raw.GetLocalPort()) }, local, remote);

		const SocketAddress target = Loopback(transport.GetPort());
		std::array<std::byte, 1500> buffer;
		SocketAddress from;
		std::multiset<std::uint8_t> kinds;

		const auto run = [&]()
			{
				kinds.clear();

				for (int i = 0; i < 30; i++)
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(2));
					transport.Update(0.002f, recorder);

					while (raw.Receive(buffer, from).status == SocketStatus::Ok)
						kinds.insert(static_cast<std::uint8_t>(buffer[4]));
				}
			};

		for (const Kind kind : { Kind::Punch, Kind::PunchAck, Kind::Select })
		{
			raw.Send(target, UdpProtocol::MakePunch(kind, UdpProtocol::PunchKeys::Derive({ 11, 23 }), remote));
			raw.Send(target, UdpProtocol::MakePunch(kind, keys, local));
			raw.Send(target, UdpProtocol::MakePunch(kind, keys, { 9 }));

			std::vector<std::byte> broken = UdpProtocol::MakePunch(kind, keys, remote);
			broken.back() ^= std::byte{ 1 };
			raw.Send(target, broken);

			// the hash covers the kind
			std::vector<std::byte> relabeled = UdpProtocol::MakePunch(kind, keys, remote);
			relabeled[4] = static_cast<std::byte>(kind == decisive ? Kind::Punch : decisive);
			raw.Send(target, relabeled);
		}

		run();
		CHECK(recorder.connected == 0);
		CHECK(kinds.count(static_cast<std::uint8_t>(Kind::PunchAck)) == 0);
		CHECK(kinds.count(static_cast<std::uint8_t>(Kind::Punch)) > 0);

		raw.Send(target, UdpProtocol::MakePunch(Kind::Punch, keys, remote));
		raw.Send(target, UdpProtocol::MakePunch(decisive, keys, remote));
		run();
		CHECK(recorder.connected == 1);
		CHECK(kinds.count(static_cast<std::uint8_t>(Kind::PunchAck)) == 1);
		CHECK((kinds.count(static_cast<std::uint8_t>(Kind::Select)) > 0) == isDecider);
	}

	TEST_CASE("Only addresses of local networks are accepted")
	{
		const auto v4 = [](std::uint8_t a, std::uint8_t b, std::uint8_t c, std::uint8_t d, std::uint16_t port = 5000)
			{
				return IpAddress{ false, { a, b, c, d }, port };
			};
		const auto v6 = [](std::uint8_t a, std::uint8_t b, std::uint8_t last)
			{
				IpAddress address{ true, { a, b }, 5000 };
				address.bytes[15] = last;
				return address;
			};

		IpAddress mappedPublic{ true, {}, 5000 };
		mappedPublic.bytes[10] = mappedPublic.bytes[11] = 0xFF;
		mappedPublic.bytes[12] = 8;

		const std::vector<IpAddress> refused = { v4(8, 8, 8, 8), v4(172, 32, 0, 1), v4(100, 64, 0, 1), v4(0, 0, 0, 0), v4(255, 255, 255, 255),
			v4(224, 0, 0, 1), v4(10, 0, 0, 1, 0), v6(0x20, 0x01, 1), v6(0xFF, 0x02, 1), v6(0, 0, 0), mappedPublic };
		CHECK(PeerProtocol::FilterLocalAddresses(refused, true).empty());

		const std::vector<IpAddress> local = { v4(10, 0, 0, 1), v4(172, 16, 0, 1), v4(192, 168, 1, 1), v4(169, 254, 1, 1),
			v6(0xFE, 0x80, 1), v6(0xFD, 0, 1), v4(10, 0, 0, 1) };
		CHECK(PeerProtocol::FilterLocalAddresses(local, false).size() == 6);

		const std::vector<IpAddress> loopback = { v4(127, 0, 0, 1), v6(0, 0, 1) };
		CHECK(PeerProtocol::FilterLocalAddresses(loopback, false).empty());
		CHECK(PeerProtocol::FilterLocalAddresses(loopback, true).size() == 2);

		std::vector<IpAddress> many;

		for (std::uint8_t i = 1; i <= 20; i++)
			many.push_back(v4(10, 0, 0, i));

		CHECK(PeerProtocol::FilterLocalAddresses(many, false).size() == PeerProtocol::maxLocalAddresses);
	}

	TEST_CASE("Flush sends what handlers and applications queued")
	{
		for (const NetworkProtocol protocol : { NetworkProtocol::Udp, NetworkProtocol::Tcp })
		{
			const std::unique_ptr<NetworkServer> server = NetworkServer::Create(GetOptions(protocol));
			const std::unique_ptr<NetworkClient> client = CreateClient(*server, GetOptions(protocol));
			REQUIRE(Connect(*server, *client));

			unsigned int replies = 0;
			client->SetIndicationHandler<NotePacket>([&](ConnectionId, const NotePacket&) { replies++; });
			server->SetIndicationHandler<NotePacket>([&](ConnectionId connection, const NotePacket& note) { server->Send(connection, note); });

			const auto wait = []() { std::this_thread::sleep_for(std::chrono::milliseconds(30)); };

			client->Send(NotePacket{ 1 });
			client->Flush();
			wait();
			// the reply leaves in the same update which handles the message
			server->Update(0.0f);
			wait();
			client->Update(0.0f);
			CHECK(replies == 1);

			const std::uint64_t sent = client->GetStatistics().bytesSent;
			client->Flush();
			client->Flush();
			CHECK(client->GetStatistics().bytesSent == sent);
		}
	}

	TEST_CASE("Machine id is known in the disconnected handler")
	{
		for (const NetworkProtocol protocol : { NetworkProtocol::Udp, NetworkProtocol::Tcp })
		{
			const std::unique_ptr<NetworkServer> server = NetworkServer::Create(GetOptions(protocol));
			const std::unique_ptr<NetworkClient> client = CreateClient(*server, GetOptions(protocol));

			MachineId seenByServer;
			MachineId seenByClient;
			server->SetDisconnectedHandler([&](ConnectionId connection, DisconnectReason, const std::string&) { seenByServer = server->GetMachineId(connection); });
			client->SetDisconnectedHandler([&](ConnectionId connection, DisconnectReason, const std::string&) { seenByClient = client->GetMachineId(connection); });

			REQUIRE(Connect(*server, *client));
			const MachineId clientMachine = client->GetMachineId();
			const ConnectionId connection = client->GetConnection();

			client->Disconnect();
			REQUIRE(Pump({ server.get(), client.get() }, [&]() { return seenByServer && seenByClient; }));
			CHECK(seenByServer == clientMachine);
			CHECK(seenByClient == serverMachineId);
			CHECK_FALSE(client->GetMachineId(connection));
		}
	}
}
