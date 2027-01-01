// networking over loopback
#include "NetworkTestTools.h"

#include "Networking/NetworkPeer.h"
#include "Networking/Socket/MessageFramer.h"
#include "Networking/Socket/MessageLayer.h"
#include "Networking/Socket/NetworkTransport.h"
#include "Networking/Socket/SecureHandshake.h"
#include "Networking/Socket/Socket.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace NetworkTestTools;

namespace
{
	constexpr NetworkProtocol testedProtocols[] = { NetworkProtocol::Tcp, NetworkProtocol::Udp };

	struct TextPacket
	{
		static constexpr std::uint16_t packetId = 1;
		std::string text;

		void Write(PacketWriter& writer) const { writer.WriteString(text); }
		void Read(PacketReader& reader) { text = reader.ReadString(); }
	};

	struct NumberPacket
	{
		static constexpr std::uint16_t packetId = 2;
		std::uint32_t number = 0;

		void Write(PacketWriter& writer) const { writer.Write(number); }
		void Read(PacketReader& reader) { number = reader.Read<std::uint32_t>(); }
	};

	struct BlobPacket
	{
		static constexpr std::uint16_t packetId = 3;
		std::vector<std::uint8_t> bytes;

		void Write(PacketWriter& writer) const { writer.WriteArray(bytes); }
		void Read(PacketReader& reader) { bytes = reader.ReadArray<std::uint8_t>(); }
	};

	template<typename TFunction>
	void ForEachProtocol(TFunction function)
	{
		for (const NetworkProtocol protocol : testedProtocols)
			function(GetOptions(protocol));
	}

	// a connection without the engine on the other side of it
	struct RawClient
	{
		NetworkServer& server;
		TcpSocket socket;
		std::optional<CryptoChannel> channel; // after the handshake
		std::uint64_t sentFrames = 0;

		RawClient(const RawClient&) = delete;
		RawClient& operator=(const RawClient&) = delete;
		RawClient(RawClient&&) = delete;
		RawClient& operator=(RawClient&&) = delete;

		RawClient(NetworkServer& server_)
			:
			server(server_)
		{
			const AddressLookup lookup("127.0.0.1", server.GetPort());
			socket = TcpSocket::StartConnect(lookup.GetAddresses().at(0));

			REQUIRE(Pump({ &server }, [&]() { return socket.CheckConnect() == SocketStatus::Ok; }));
		}

		void Send(std::span<const std::byte> data)
		{
			CHECK(socket.Send(data).size == data.size());
		}

		// sealed once the handshake is done
		void SendFramed(const PacketWriter& writer)
		{
			std::vector<std::byte> stream;

			if (channel)
			{
				const auto header = MessageFramer::MakeHeader(writer.GetData().size() + CryptoChannel::tagSize);
				stream.assign(header.begin(), header.end());
				channel->Seal(sentFrames++, header, writer.GetData(), stream);
			}
			else
				MessageFramer::Append(stream, writer.GetData());

			Send(stream);
		}

		std::vector<std::byte> ReceiveFrame()
		{
			MessageFramer framer(1024);
			std::vector<std::byte> message;
			std::array<std::byte, 1024> buffer;

			REQUIRE(Pump({ &server }, [&]()
				{
					const SocketResult result = socket.Receive(buffer);

					if (result.status == SocketStatus::Ok)
						framer.Push(std::span(buffer).first(result.size));

					return framer.Next(message);
				}));

			return message;
		}

		// the handshake as the engine does it
		void SendHello()
		{
			const ClientHandshake handshake;

			PacketWriter writer;
			writer.Write(NetworkMessageType::Hello);
			writer.Write(std::uint32_t{ 0x4E4C4554 });
			writer.Write(std::uint16_t{ 2 });
			writer.Write(std::uint32_t{ 0 });
			writer.WriteBytes(handshake.GetOneTimeKey().bytes);
			SendFramed(writer);

			const std::vector<std::byte> accept = ReceiveFrame();
			REQUIRE(accept.size() > 1);

			PacketWriter transcript;
			transcript.WriteBytes(std::as_bytes(std::span(std::string_view("teleios tcp"))));
			transcript.Write(std::uint16_t{ 2 });
			transcript.Write(std::uint32_t{ 0 });

			const auto result = handshake.OpenAccept(std::span(accept).subspan(1), server.GetPublicKey(), transcript.GetData());
			REQUIRE(result.has_value());
			channel.emplace(result->channel);
		}

		// the handshake and the admission with empty credentials, so the server counts the connection
		void Join()
		{
			SendHello();

			PacketWriter writer;
			writer.Write(NetworkMessageType::Indication);
			writer.Write(admissionRequestPacketId);
			SendFramed(writer);

			// the first sealed frame of the server
			const std::vector<std::byte> answer = ReceiveFrame();
			std::vector<std::byte> content;
			REQUIRE(channel->Open(0, MessageFramer::MakeHeader(answer.size()), answer, content));

			PacketReader reader(content);
			CHECK(reader.Read<NetworkMessageType>() == NetworkMessageType::Indication);
			CHECK(reader.Read<std::uint16_t>() == admissionAnswerPacketId);
			CHECK(reader.Read<bool>());
			CHECK(reader.IsAtEnd());
		}

		bool IsClosed()
		{
			std::array<std::byte, 1024> buffer;

			for (;;)
			{
				const SocketStatus status = socket.Receive(buffer).status;

				if (status != SocketStatus::Ok)
					return status != SocketStatus::WouldBlock;
			}
		}
	};

	std::vector<std::byte> ToBytes(std::initializer_list<int> values)
	{
		std::vector<std::byte> bytes;

		for (const int value : values)
			bytes.push_back(static_cast<std::byte>(value));

		return bytes;
	}

	// sits between a client and a server and may do anything with the frames on the way
	class Relay
	{
	public:
		static constexpr std::size_t toServer = 0;
		static constexpr std::size_t toClient = 1;

		// gets every frame with its length in front and gives what goes on instead
		std::function<std::vector<std::byte>(std::size_t direction, std::vector<std::byte> frame)> tamper;
		std::array<std::vector<std::byte>, 2> seen; // as it was sent, by direction
		std::array<std::vector<std::byte>, 2> pending; // what still goes on
		bool isCut = false; // both connections are closed once everything pending is gone

		explicit Relay(const NetworkServer& server)
			:
			m_serverPort(server.GetPort()),
			m_listener(TcpSocket::Listen(0))
		{
			REQUIRE(m_listener.IsValid());
		}

		std::uint16_t GetPort() const
		{
			return m_listener.GetLocalPort();
		}

		void Update()
		{
			if (!m_sockets[toServer].IsValid() && !isCut)
			{
				SocketAddress address;
				m_sockets[toServer] = m_listener.Accept(address);

				if (!m_sockets[toServer].IsValid())
					return;

				m_sockets[toClient] = TcpSocket::StartConnect(AddressLookup("127.0.0.1", m_serverPort).GetAddresses().at(0));
			}

			m_isConnected = m_isConnected || m_sockets[toClient].CheckConnect() == SocketStatus::Ok;

			if (!m_isConnected)
				return;

			for (const std::size_t direction : { toServer, toClient })
				Read(direction);

			for (const std::size_t direction : { toServer, toClient })
				Write(direction);

			if (isCut && pending[toServer].empty() && pending[toClient].empty())
				for (TcpSocket& socket : m_sockets)
					socket.Close();
		}

	private:
		// a direction is read from the socket of its number and written to the other one
		void Read(std::size_t direction)
		{
			while (!m_isEnded[direction] && !isCut)
			{
				const SocketResult result = m_sockets[direction].Receive(m_buffer);

				if (result.status == SocketStatus::WouldBlock)
					break;

				if (result.status != SocketStatus::Ok)
				{
					m_isEnded[direction] = true;
					break;
				}

				const std::span<const std::byte> data = std::span(m_buffer).first(result.size);
				seen[direction].insert(seen[direction].end(), data.begin(), data.end());
				m_framers[direction].Push(data);
			}

			std::vector<std::byte> message;

			while (!isCut && m_framers[direction].Next(message))
			{
				std::vector<std::byte> frame;
				MessageFramer::Append(frame, message);

				if (tamper)
					frame = tamper(direction, std::move(frame));

				pending[direction].insert(pending[direction].end(), frame.begin(), frame.end());
			}
		}

		void Write(std::size_t direction)
		{
			TcpSocket& socket = m_sockets[1 - direction];
			std::vector<std::byte>& data = pending[direction];
			std::size_t sent = 0;

			while (sent < data.size())
			{
				const SocketResult result = socket.Send(std::span(data).subspan(sent));

				if (result.status != SocketStatus::Ok || result.size == 0)
					break;

				sent += result.size;
			}

			data.erase(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(sent));

			if (m_isEnded[direction] && data.empty() && !m_isShut[direction])
			{
				socket.ShutdownSend();
				m_isShut[direction] = true;
			}
		}

	private:
		std::uint16_t m_serverPort = 0;
		TcpSocket m_listener;
		std::array<TcpSocket, 2> m_sockets; // to the client and to the server
		std::array<MessageFramer, 2> m_framers{ MessageFramer(2 * 1024 * 1024), MessageFramer(2 * 1024 * 1024) };
		std::vector<std::byte> m_buffer = std::vector<std::byte>(64 * 1024);
		std::array<bool, 2> m_isEnded{};
		std::array<bool, 2> m_isShut{};
		bool m_isConnected = false;
	};

	constexpr const char* changedText = "received data which was changed on the way";

	// without heartbeats, so only what a test sends goes over the wire
	NetworkOptions GetRelayOptions()
	{
		NetworkOptions options = GetOptions(NetworkProtocol::Tcp);
		options.SetHeartbeatInterval(1000.0f);
		return options;
	}

	// updates the relay as well
	template<typename TCondition>
	bool PumpThrough(Relay& relay, NetworkServer& server, NetworkClient& client, TCondition isDone)
	{
		return Pump({ &server, &client }, [&]()
			{
				relay.Update();
				return isDone();
			});
	}

	bool ConnectThrough(Relay& relay, NetworkServer& server, NetworkClient& client)
	{
		client.Connect("127.0.0.1", relay.GetPort());

		return PumpThrough(relay, server, client,
			[&]() { return client.GetState() == NetworkClientState::Connected && server.GetConnections().size() == 1; });
	}

	bool Contains(const std::vector<std::byte>& data, std::string_view text)
	{
		return !std::ranges::search(data, std::as_bytes(std::span(text))).empty();
	}

	// the server still answers its clients
	void CheckWorks(NetworkServer& server, NetworkClient& client)
	{
		bool isAnswered = false;

		server.SetRequestHandler<NumberPacket>([](ConnectionId, const NumberPacket& packet, NetworkResponder responder)
			{
				responder.Confirm(NumberPacket{ packet.number + 1 });
			});

		client.SendRequest<NumberPacket>(NumberPacket{ 1 }, [&](const NetworkResult<NumberPacket>& result)
			{
				isAnswered = result.IsConfirmed() && result.value.number == 2;
			});

		CHECK(Pump({ &server, &client }, [&]() { return isAnswered; }));
	}
}

TEST_SUITE("Network")
{
	TEST_CASE("Writer and reader round trip")
	{
		PacketWriter writer;
		writer.Write(std::int32_t{ -5 });
		writer.Write(2.5f);
		writer.Write(true);
		writer.Write(DisconnectReason::Timeout);
		writer.WriteString("text");
		writer.WriteArray(std::vector<std::uint16_t>{ 1, 2, 3 });

		PacketReader reader(writer.GetData());

		CHECK(reader.Read<std::int32_t>() == -5);
		CHECK(reader.Read<float>() == 2.5f);
		CHECK(reader.Read<bool>());
		CHECK(reader.Read<DisconnectReason>() == DisconnectReason::Timeout);
		CHECK(reader.ReadString() == "text");
		CHECK(reader.ReadArray<std::uint16_t>() == std::vector<std::uint16_t>{ 1, 2, 3 });
		CHECK(reader.IsValid());
		CHECK(reader.IsAtEnd());
	}

	TEST_CASE("Reader rejects truncated and oversized input")
	{
		const std::vector<std::byte> shortData = ToBytes({ 1, 2 });
		PacketReader shortReader(shortData);

		CHECK(shortReader.Read<std::uint32_t>() == 0);
		CHECK_FALSE(shortReader.IsValid());
		CHECK(shortReader.Read<std::uint8_t>() == 0);

		const std::vector<std::byte> hugeData = ToBytes({ 0xFF, 0xFF, 0xFF, 0xFF, 1 });

		PacketReader textReader(hugeData);
		CHECK(textReader.ReadString().empty());
		CHECK_FALSE(textReader.IsValid());

		PacketReader arrayReader(hugeData);
		CHECK(arrayReader.ReadArray<std::uint64_t>().empty());
		CHECK_FALSE(arrayReader.IsValid());

		const std::vector<std::byte> badBool = ToBytes({ 2 });
		PacketReader boolReader(badBool);
		boolReader.Read<bool>();
		CHECK_FALSE(boolReader.IsValid());
	}

	TEST_CASE("Framer handles pieces, many messages and bad lengths")
	{
		const std::vector<std::byte> first = ToBytes({ 1, 2, 3 });
		const std::vector<std::byte> second = ToBytes({ 4 });

		std::vector<std::byte> stream;
		MessageFramer::Append(stream, first);
		MessageFramer::Append(stream, second);

		MessageFramer framer(16);
		std::vector<std::vector<std::byte>> messages;
		std::vector<std::byte> message;

		for (const std::byte value : stream)
		{
			framer.Push(std::span(&value, 1));

			while (framer.Next(message))
				messages.push_back(message);
		}

		CHECK(messages == std::vector{ first, second });

		framer.Push(stream);
		CHECK(framer.Next(message));
		CHECK(message == first);
		CHECK(framer.Next(message));
		CHECK(message == second);
		CHECK_FALSE(framer.Next(message));
		CHECK_FALSE(framer.IsBroken());

		// only the length is there
		framer.Push(ToBytes({ 17, 0, 0, 0 }));
		CHECK_FALSE(framer.Next(message));
		CHECK(framer.IsBroken());
		CHECK(framer.GetBufferedSize() == 0);
	}

	TEST_CASE("All four message types in both directions")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				const auto server = NetworkServer::Create(options);
				const auto first = CreateClient(*server, options);
				const auto second = CreateClient(*server, options);

				REQUIRE(Connect(*server, *first));
				REQUIRE(Connect(*server, *second, "localhost"));

				CHECK(server->GetMachineId() == serverMachineId);
				CHECK(first->GetMachineId() != second->GetMachineId());
				CHECK(first->GetMachineId(first->GetConnection()) == serverMachineId);
				CHECK(server->GetMachineId(server->GetConnections()[0]) == first->GetMachineId());
				CHECK_FALSE(server->GetAddress(server->GetConnections()[0]).empty());

				std::vector<std::string> serverTexts;
				std::vector<std::string> clientTexts;
				unsigned int confirmed = 0;
				unsigned int rejected = 0;

				const auto handleRequest = [](ConnectionId, const NumberPacket& packet, NetworkResponder responder)
					{
						if (packet.number == 0)
							responder.Reject(7, "zero");
						else
							responder.Confirm(NumberPacket{ packet.number * 2 });
					};

				const auto handleResult = [&](const NetworkResult<NumberPacket>& result)
					{
						if (result.IsConfirmed() && result.value.number == 42)
							confirmed++;

						if (result.status == NetworkRequestStatus::Rejected && result.rejectionCode == 7 && result.text == "zero")
							rejected++;
					};

				server->SetIndicationHandler<TextPacket>([&](ConnectionId, const TextPacket& packet) { serverTexts.push_back(packet.text); });
				server->SetRequestHandler<NumberPacket>(handleRequest);

				for (NetworkClient* pClient : { first.get(), second.get() })
				{
					pClient->SetIndicationHandler<TextPacket>([&](ConnectionId, const TextPacket& packet) { clientTexts.push_back(packet.text); });
					pClient->SetRequestHandler<NumberPacket>(handleRequest);

					pClient->Send(TextPacket{ "from client" });
					pClient->SendRequest<NumberPacket>(NumberPacket{ 21 }, handleResult);
					pClient->SendRequest<NumberPacket>(NumberPacket{ 0 }, handleResult);
				}

				server->Broadcast(TextPacket{ "to all" });
				server->Broadcast(TextPacket{ "to the second" }, NetworkDelivery::Reliable, server->GetConnections()[0]);

				for (const ConnectionId connection : server->GetConnections())
				{
					server->SendRequest<NumberPacket>(connection, NumberPacket{ 21 }, handleResult);
					server->SendRequest<NumberPacket>(connection, NumberPacket{ 0 }, handleResult);
				}

				CHECK(Pump({ server.get(), first.get(), second.get() },
					[&]() { return confirmed == 4 && rejected == 4 && serverTexts.size() == 2 && clientTexts.size() == 3; }));

				CHECK(serverTexts == std::vector<std::string>{ "from client", "from client" });
			});
	}

	TEST_CASE("Requests end in timeouts, rejections and late answers")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				const auto server = NetworkServer::Create(options);
				const auto client = CreateClient(*server, options);
				REQUIRE(Connect(*server, *client));

				std::vector<NetworkResponder> kept;
				std::vector<NetworkResult<NumberPacket>> results;
				const auto handleResult = [&](const NetworkResult<NumberPacket>& result) { results.push_back(result); };

				server->SetRequestHandler<NumberPacket>([&](ConnectionId, const NumberPacket& packet, NetworkResponder responder)
					{
						// 1 is kept, others are dropped without an answer
						if (packet.number == 1)
							kept.push_back(std::move(responder));
					});

				client->SendRequest<NumberPacket>(NumberPacket{ 1 }, handleResult, 0.1f);
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return results.size() == 1; }));
				CHECK(results[0].status == NetworkRequestStatus::TimedOut);

				// late answer is ignored, a second one throws
				kept[0].Confirm(NumberPacket{ 5 });
				CHECK_THROWS(kept[0].Confirm(NumberPacket{ 5 }));
				CHECK_THROWS(kept[0].Reject(1));

				client->SendRequest<NumberPacket>(NumberPacket{ 2 }, handleResult);
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return results.size() == 2; }));
				CHECK(results[1].status == NetworkRequestStatus::Rejected);
				CHECK(results[1].rejectionCode == NetworkRejection::NotAnswered);

				// deferred answer
				client->SendRequest<NumberPacket>(NumberPacket{ 1 }, handleResult);
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return kept.size() == 2; }));
				CHECK(results.size() == 2);
				kept[1].Confirm(NumberPacket{ 9 });
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return results.size() == 3; }));
				CHECK(results[2].value.number == 9);

				server->SetRequestHandler<NumberPacket>(nullptr);
				client->SendRequest<NumberPacket>(NumberPacket{ 2 }, handleResult);
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return results.size() == 4; }));
				CHECK(results[3].rejectionCode == NetworkRejection::NoHandler);
			});
	}

	TEST_CASE("Large message arrives intact")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				const auto server = NetworkServer::Create(options);
				const auto client = CreateClient(*server, options);
				REQUIRE(Connect(*server, *client));

				BlobPacket sent;

				for (std::size_t i = 0; i < 500 * 1024; i++)
					sent.bytes.push_back(static_cast<std::uint8_t>(i * 7 + i / 251));

				std::vector<std::uint8_t> received;
				server->SetIndicationHandler<BlobPacket>([&](ConnectionId, const BlobPacket& packet) { received = packet.bytes; });

				client->Send(sent);
				CHECK(Pump({ server.get(), client.get() }, [&]() { return !received.empty(); }));
				CHECK(received == sent.bytes);

				BlobPacket tooLarge;
				tooLarge.bytes.resize(options.GetMaxMessageSize());
				CHECK_THROWS(client->Send(tooLarge));
			});
	}

	TEST_CASE("Disconnecting is noticed and ends requests first")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				for (const bool isByServer : { false, true })
				{
					const auto server = NetworkServer::Create(options);
					const auto client = CreateClient(*server, options);
					REQUIRE(Connect(*server, *client));

					NetworkEndpoint& requester = isByServer ? static_cast<NetworkEndpoint&>(*client) : *server;
					std::vector<NetworkResponder> kept;
					std::vector<std::string> events;
					DisconnectRecord other;

					const auto keep = [&](ConnectionId, const NumberPacket&, NetworkResponder responder) { kept.push_back(std::move(responder)); };
					server->SetRequestHandler<NumberPacket>(keep);
					client->SetRequestHandler<NumberPacket>(keep);

					// the side which disconnects also has a request open
					NetworkEndpoint& disconnector = isByServer ? static_cast<NetworkEndpoint&>(*server) : *client;
					other.Watch(requester);
					disconnector.SetDisconnectedHandler([&](ConnectionId, DisconnectReason reason, const std::string&)
						{
							CHECK(reason == DisconnectReason::LocalRequest);
							events.push_back("disconnected");
						});

					const ConnectionId connection = disconnector.GetConnections()[0];
					disconnector.SendRequest<NumberPacket>(connection, NumberPacket{ 1 }, [&](const NetworkResult<NumberPacket>& result)
						{
							CHECK(result.status == NetworkRequestStatus::ConnectionLost);
							events.push_back("request");
						});

					REQUIRE(Pump({ server.get(), client.get() }, [&]() { return kept.size() == 1; }));

					disconnector.Disconnect(connection, "bye");
					CHECK(disconnector.GetConnections().empty());
					CHECK(events.empty());

					CHECK(Pump({ server.get(), client.get() }, [&]() { return other.count == 1 && events.size() == 2; }, 2.0f));
					CHECK(events == std::vector<std::string>{ "request", "disconnected" });
					CHECK(other.reason == DisconnectReason::RemoteRequest);
					CHECK(other.text == "bye");
					CHECK(requester.GetConnections().empty());

					kept[0].Confirm(NumberPacket{ 1 });
				}
			});
	}

	TEST_CASE("Destroyed endpoints")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				auto server = NetworkServer::Create(options);
				auto client = CreateClient(*server, options);
				REQUIRE(Connect(*server, *client));

				std::vector<NetworkResponder> kept;
				DisconnectRecord record;
				record.Watch(*server);
				server->SetRequestHandler<NumberPacket>([&](ConnectionId, const NumberPacket&, NetworkResponder responder) { kept.push_back(std::move(responder)); });

				bool isCalled = false;
				client->SendRequest<NumberPacket>(NumberPacket{ 1 }, [&](const NetworkResult<NumberPacket>&) { isCalled = true; });
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return kept.size() == 1; }));

				client.reset();
				CHECK(Pump({ server.get() }, [&]() { return record.count == 1; }, 2.0f));
				CHECK_FALSE(isCalled);

				server.reset();
				kept[0].Confirm(NumberPacket{ 1 });
			});
	}

	TEST_CASE("Connecting needs the key of the server or the permission to go without")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				const auto server = NetworkServer::Create(options);
				CHECK_FALSE(server->GetPublicKey().IsNull());

				const auto client = NetworkClient::Create(options);
				CHECK_THROWS(client->Connect("127.0.0.1", server->GetPort()));
				CHECK(client->GetState() == NetworkClientState::Disconnected);

				// one of the application is used as it is
				const NetworkKeyPair keyPair = NetworkKeyPair::Generate();
				options.SetKeyPair(keyPair);
				CHECK(NetworkServer::Create(options)->GetPublicKey() == keyPair.GetPublicKey());

				if (options.GetProtocol() == NetworkProtocol::Udp)
				{
					const auto peer = NetworkPeer::Create(options);
					CHECK(peer->GetPublicKey() == keyPair.GetPublicKey());
					CHECK_THROWS(peer->JoinSession("127.0.0.1", server->GetPort()));
					CHECK(peer->GetState() == NetworkPeerState::None);
				}
			});
	}

	TEST_CASE("Server refuses full and other versions")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				options.SetMaxConnections(1);
				const auto server = NetworkServer::Create(options);
				const auto first = CreateClient(*server, options);
				const auto second = CreateClient(*server, options);
				REQUIRE(Connect(*server, *first));

				DisconnectRecord record;
				record.Watch(*second);
				second->Connect("127.0.0.1", server->GetPort());
				REQUIRE(Pump({ server.get(), first.get(), second.get() }, [&]() { return record.count == 1; }));
				CHECK(record.reason == DisconnectReason::ServerFull);
				CHECK(second->GetState() == NetworkClientState::Disconnected);
				CHECK(server->GetConnections().size() == 1);

				options.SetApplicationVersion(2);
				const auto other = CreateClient(*server, options);
				record.Watch(*other);
				other->Connect("127.0.0.1", server->GetPort());
				REQUIRE(Pump({ server.get(), other.get() }, [&]() { return record.count == 2; }));
				CHECK(record.reason == DisconnectReason::VersionMismatch);
			});
	}

	TEST_CASE("Failure to connect and connecting again")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				// over UDP nothing says that nobody listens, so only the time runs out
				const bool isUdp = options.GetProtocol() == NetworkProtocol::Udp;

				if (isUdp)
					options.SetTimeout(1.0f);

				// the server is made after the client, so there is no key yet
				options.SetUnknownServersAllowed(true);

				std::uint16_t freePort = 0;
				freePort = NetworkServer::Create(options)->GetPort();

				const auto client = NetworkClient::Create(options);
				DisconnectRecord record;
				record.Watch(*client);

				client->Connect("127.0.0.1", freePort);
				CHECK(client->GetState() == NetworkClientState::Connecting);
				CHECK_THROWS(client->Connect("127.0.0.1", freePort));

				REQUIRE(Pump({ client.get() }, [&]() { return record.count == 1; }, 15.0f));
				CHECK(record.reason == (isUdp ? DisconnectReason::Timeout : DisconnectReason::ConnectionFailed));
				CHECK(client->GetState() == NetworkClientState::Disconnected);

				NetworkOptions serverOptions = options;
				serverOptions.SetListenPort(freePort);
				const auto server = NetworkServer::Create(serverOptions);
				CHECK_THROWS(NetworkServer::Create(serverOptions));

				REQUIRE(Connect(*server, *client));
				client->Disconnect();
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return server->GetConnections().empty() && record.count == 2; }));
				REQUIRE(Connect(*server, *client));
				CheckWorks(*server, *client);
			});
	}

	TEST_CASE("Silent connections time out")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				const auto server = NetworkServer::Create(options);
				const auto client = CreateClient(*server, options);
				REQUIRE(Connect(*server, *client));

				DisconnectRecord record;
				record.Watch(*server);

				// the client is not updated, the first call reads what it may have sent before
				server->Update(0.0f);
				server->Update(options.GetTimeout() + 1.0f);
				server->Update(options.GetTimeout() + 1.0f);

				CHECK(record.count == 1);
				CHECK(record.reason == DisconnectReason::Timeout);
			});
	}

	TEST_CASE("Hostile connections lose only themselves")
	{
		const auto server = NetworkServer::Create(GetOptions(NetworkProtocol::Tcp));
		const auto client = CreateClient(*server, GetOptions(NetworkProtocol::Tcp));
		REQUIRE(Connect(*server, *client));

		DisconnectRecord record;
		record.Watch(*server);

		SUBCASE("garbage")
		{
			RawClient raw(*server);
			raw.Send(ToBytes({ 'G', 'E', 'T', ' ', '/', ' ', 'H', 'T', 'T', 'P' }));
			CHECK(Pump({ server.get(), client.get() }, [&]() { return raw.IsClosed(); }));
			CHECK(record.count == 0);
		}

		SUBCASE("slow handshake")
		{
			RawClient raw(*server);
			raw.Send(ToBytes({ 11 }));
			server->Update(0.0f);
			server->Update(6.0f);
			CHECK(Pump({ server.get(), client.get() }, [&]() { return raw.IsClosed(); }));
			CHECK(record.count == 0);
		}

		SUBCASE("closing in the middle of a message")
		{
			{
				RawClient raw(*server);
				raw.Join();
				raw.Send(ToBytes({ 100, 0, 0, 0, 0, 1 }));
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return server->GetConnections().size() == 2; }));
			}

			CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ConnectionFailed);
		}

		SUBCASE("huge length")
		{
			RawClient raw(*server);
			raw.Join();
			raw.Send(ToBytes({ 0xFF, 0xFF, 0xFF, 0x7F }));
			CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ProtocolError);
		}

		SUBCASE("message in clear after the handshake")
		{
			RawClient raw(*server);
			raw.Join();

			PacketWriter writer;
			writer.Write(NetworkMessageType::Indication);
			writer.Write(NumberPacket::packetId);
			writer.Write(std::uint32_t{ 1 });
			std::vector<std::byte> stream;
			MessageFramer::Append(stream, writer.GetData());
			raw.Send(stream);

			CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ProtocolError);
			CHECK(record.text == changedText);
		}

		SUBCASE("frame which is too short to be sealed")
		{
			RawClient raw(*server);
			raw.Join();
			raw.Send(ToBytes({ 3, 0, 0, 0, 1, 2, 3 }));

			CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ProtocolError);
			CHECK(record.text == changedText);
		}

		SUBCASE("packet which can't be read")
		{
			bool isHandled = false;
			server->SetRequestHandler<NumberPacket>([&](ConnectionId, const NumberPacket&, NetworkResponder) { isHandled = true; });

			RawClient raw(*server);
			raw.Join();

			PacketWriter writer;
			writer.Write(NetworkMessageType::Request);
			writer.Write(NumberPacket::packetId);
			writer.Write(std::uint32_t{ 1 });
			writer.Write(std::uint8_t{ 1 });
			raw.SendFramed(writer);

			CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ProtocolError);
			CHECK_FALSE(isHandled);
		}

		CHECK(server->GetConnections().size() == 1);
		CheckWorks(*server, *client);
	}

	TEST_CASE("Too much waiting data drops the connection")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				options.SetMaxQueuedBytes(256 * 1024);

				const auto server = NetworkServer::Create(options);
				const auto client = CreateClient(*server, options);
				REQUIRE(Connect(*server, *client));

				DisconnectRecord record;
				record.Watch(*server);

				BlobPacket packet;
				packet.bytes.resize(100 * 1024);

				// the client doesn't read
				for (int i = 0; i < 1000 && record.count == 0; i++)
				{
					server->Broadcast(packet);
					server->Update(0.0f);
				}

				CHECK(record.count == 1);
				CHECK(record.reason == DisconnectReason::QueueFull);
			});
	}

	TEST_CASE("Handlers may disconnect, send and change handlers")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				const auto server = NetworkServer::Create(options);
				const auto client = CreateClient(*server, options);

				unsigned int handled = 0;
				DisconnectRecord record;
				record.Watch(*client);

				server->SetConnectedHandler([&](ConnectionId connection)
					{
						server->Send(connection, TextPacket{ "welcome" });
					});

				server->SetIndicationHandler<TextPacket>([&](ConnectionId connection, const TextPacket&)
					{
						handled++;
						server->SetIndicationHandler<TextPacket>(nullptr);
						server->Send(connection, TextPacket{ "goodbye" });
						server->Disconnect(connection);
					});

				std::vector<std::string> texts;
				client->SetIndicationHandler<TextPacket>([&](ConnectionId, const TextPacket& packet)
					{
						texts.push_back(packet.text);

						if (packet.text == "welcome")
						{
							CHECK_THROWS(client->Update(0.0f));
							client->Send(TextPacket{ "one" });
							client->Send(TextPacket{ "two" });
						}
					});

				REQUIRE(Connect(*server, *client));
				CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
				CHECK(handled == 1);
				CHECK(texts == std::vector<std::string>{ "welcome", "goodbye" });

				// disconnecting inside of the own handler
				client->SetConnectedHandler([&](ConnectionId) { client->Disconnect(); });
				client->Connect("127.0.0.1", server->GetPort());
				CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 2; }));
				CHECK(record.reason == DisconnectReason::LocalRequest);
			});
	}
	TEST_CASE("TCP frames changed on the way end the connection")
	{
		// gets the frames of one direction, numbered from the first one after connecting
		using Change = std::function<std::vector<std::byte>(unsigned int index, std::vector<std::byte> frame, std::vector<std::byte>& held)>;

		struct FrameCase
		{
			const char* name;
			Change change;
			std::size_t delivered = 0;
			const char* text = changedText;
		};

		const auto flip = [](std::size_t offset) -> Change
			{
				return [offset](unsigned int index, std::vector<std::byte> frame, std::vector<std::byte>&)
					{
						if (index == 0)
							frame[(std::min)(offset, frame.size() - 1)] ^= std::byte{ 1 };

						return frame;
					};
			};

		const std::vector<FrameCase> cases
		{
			{ "longer", [](unsigned int index, std::vector<std::byte> frame, std::vector<std::byte>&)
				{
					if (index == 0)
						frame[0] = static_cast<std::byte>(std::to_integer<int>(frame[0]) + 1);

					return frame;
				} },
			{ "shorter", [](unsigned int index, std::vector<std::byte> frame, std::vector<std::byte>&)
				{
					if (index == 0)
						frame[0] = static_cast<std::byte>(std::to_integer<int>(frame[0]) - 1);

					return frame;
				} },
			{ "length beyond the limit", flip(3), 0, "received a message of a wrong size" },
			{ "content", flip(MessageFramer::headerSize) },
			{ "tag", flip(SIZE_MAX) },
			{ "repeated", [](unsigned int index, std::vector<std::byte> frame, std::vector<std::byte>&)
				{
					if (index == 0)
					{
						const std::vector<std::byte> copy = frame;
						frame.insert(frame.end(), copy.begin(), copy.end());
					}

					return frame;
				}, 1 },
			{ "swapped", [](unsigned int index, std::vector<std::byte> frame, std::vector<std::byte>& held)
				{
					if (index == 0)
					{
						held = std::move(frame);
						return std::vector<std::byte>{};
					}

					frame.insert(frame.end(), held.begin(), held.end());
					return frame;
				} },
			{ "missing", [](unsigned int index, std::vector<std::byte> frame, std::vector<std::byte>&)
				{
					if (index == 0)
						frame.clear();

					return frame;
				} },
			{ "inserted", [](unsigned int index, std::vector<std::byte> frame, std::vector<std::byte>&)
				{
					if (index == 0)
					{
						std::vector<std::byte> inserted;
						MessageFramer::Append(inserted, std::vector<std::byte>(40));
						frame.insert(frame.begin(), inserted.begin(), inserted.end());
					}

					return frame;
				} },
		};

		for (const std::size_t direction : { Relay::toServer, Relay::toClient })
			for (const FrameCase& frameCase : cases)
			{
				CAPTURE(direction);
				CAPTURE(frameCase.name);

				const auto server = NetworkServer::Create(GetRelayOptions());
				const auto client = CreateClient(*server, GetRelayOptions());
				Relay relay(*server);
				REQUIRE(ConnectThrough(relay, *server, *client));

				const bool isToServer = direction == Relay::toServer;
				NetworkEndpoint& sender = isToServer ? static_cast<NetworkEndpoint&>(*client) : *server;
				NetworkEndpoint& receiver = isToServer ? static_cast<NetworkEndpoint&>(*server) : *client;

				DisconnectRecord record;
				record.Watch(receiver);
				std::vector<std::string> texts;
				receiver.SetIndicationHandler<TextPacket>([&](ConnectionId, const TextPacket& packet) { texts.push_back(packet.text); });

				unsigned int index = 0;
				std::vector<std::byte> held;
				relay.tamper = [&](std::size_t direction_, std::vector<std::byte> frame)
					{
						return direction_ == direction ? frameCase.change(index++, std::move(frame), held) : frame;
					};

				sender.Send(sender.GetConnections()[0], TextPacket{ "first" });
				sender.Send(sender.GetConnections()[0], TextPacket{ "second" });

				REQUIRE(PumpThrough(relay, *server, *client, [&]() { return record.count == 1; }));
				CHECK(record.reason == DisconnectReason::ProtocolError);
				CHECK(record.text == frameCase.text);
				CHECK(texts.size() == frameCase.delivered);
			}
	}

	TEST_CASE("TCP frames sent back to their sender are refused")
	{
		for (const std::size_t direction : { Relay::toServer, Relay::toClient })
		{
			const auto server = NetworkServer::Create(GetRelayOptions());
			const auto client = CreateClient(*server, GetRelayOptions());
			Relay relay(*server);
			REQUIRE(ConnectThrough(relay, *server, *client));

			NetworkEndpoint& sender = direction == Relay::toServer ? static_cast<NetworkEndpoint&>(*client) : *server;

			DisconnectRecord record;
			record.Watch(sender);
			bool isHandled = false;
			sender.SetIndicationHandler<TextPacket>([&](ConnectionId, const TextPacket&) { isHandled = true; });

			relay.tamper = [&](std::size_t direction_, std::vector<std::byte> frame)
				{
					if (direction_ != direction)
						return frame;

					std::vector<std::byte>& back = relay.pending[1 - direction];
					back.insert(back.end(), frame.begin(), frame.end());
					return std::vector<std::byte>{};
				};

			sender.Send(sender.GetConnections()[0], TextPacket{ "back" });

			REQUIRE(PumpThrough(relay, *server, *client, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ProtocolError);
			CHECK(record.text == changedText);
			CHECK_FALSE(isHandled);
		}
	}

	TEST_CASE("TCP handshake changed on the way fails")
	{
		struct HandshakeCase
		{
			const char* name;
			std::size_t direction;
			std::size_t offset; // in the first frame of that direction
			DisconnectReason reason;
			const char* text;
		};

		constexpr const char* changedAnswer = "the answer of the server was changed on the way";
		constexpr const char* otherKey = "the server has another key than expected";

		// hello: length, type, magic, version, application version, key. accept: length, type, two keys, sealed
		const HandshakeCase cases[] =
		{
			{ "magic", Relay::toServer, 5, DisconnectReason::ConnectionFailed, "connection was closed" },
			{ "protocol version", Relay::toServer, 9, DisconnectReason::VersionMismatch, "versions don't match" },
			{ "application version", Relay::toServer, 11, DisconnectReason::VersionMismatch, "versions don't match" },
			{ "key of the client", Relay::toServer, 15, DisconnectReason::ConnectionFailed, changedAnswer },
			{ "length", Relay::toClient, 0, DisconnectReason::ConnectionFailed, changedAnswer },
			{ "length beyond the limit", Relay::toClient, 3, DisconnectReason::ProtocolError, "received a message of a wrong size" },
			{ "type", Relay::toClient, 4, DisconnectReason::ProtocolError, "unexpected message" },
			{ "one-time key", Relay::toClient, 5, DisconnectReason::ConnectionFailed, changedAnswer },
			{ "key of the server", Relay::toClient, 37, DisconnectReason::ConnectionFailed, otherKey },
			{ "content", Relay::toClient, 69, DisconnectReason::ConnectionFailed, changedAnswer },
			{ "tag", Relay::toClient, SIZE_MAX, DisconnectReason::ConnectionFailed, changedAnswer },
		};

		for (const HandshakeCase& handshakeCase : cases)
		{
			CAPTURE(handshakeCase.name);

			const auto server = NetworkServer::Create(GetRelayOptions());
			const auto client = CreateClient(*server, GetRelayOptions());
			Relay relay(*server);

			bool isChanged = false;
			relay.tamper = [&](std::size_t direction, std::vector<std::byte> frame)
				{
					if (direction == handshakeCase.direction && !isChanged)
					{
						frame[(std::min)(handshakeCase.offset, frame.size() - 1)] ^= std::byte{ 1 };
						isChanged = true;
					}

					return frame;
				};

			DisconnectRecord record;
			record.Watch(*client);
			client->Connect("127.0.0.1", relay.GetPort());

			REQUIRE(PumpThrough(relay, *server, *client, [&]() { return record.count == 1; }));
			CHECK(record.reason == handshakeCase.reason);
			CHECK(record.text == handshakeCase.text);
			CHECK(client->GetState() == NetworkClientState::Disconnected);
		}

		// a second accept is a frame which doesn't open
		const auto server = NetworkServer::Create(GetRelayOptions());
		const auto client = CreateClient(*server, GetRelayOptions());
		Relay relay(*server);

		bool isRepeated = false;
		relay.tamper = [&](std::size_t direction, std::vector<std::byte> frame)
			{
				if (direction == Relay::toClient && !isRepeated)
				{
					const std::vector<std::byte> copy = frame;
					frame.insert(frame.end(), copy.begin(), copy.end());
					isRepeated = true;
				}

				return frame;
			};

		DisconnectRecord record;
		record.Watch(*client);
		client->Connect("127.0.0.1", relay.GetPort());

		REQUIRE(PumpThrough(relay, *server, *client, [&]() { return record.count == 1; }));
		CHECK(record.reason == DisconnectReason::ProtocolError);
		CHECK(record.text == changedText);
	}

	TEST_CASE("TCP client checks the key of the server")
	{
		const auto server = NetworkServer::Create(GetRelayOptions());

		{
			NetworkOptions options = GetRelayOptions();
			options.SetServerKey(NetworkKeyPair::Generate().GetPublicKey());
			const auto client = NetworkClient::Create(options);

			DisconnectRecord record;
			record.Watch(*client);
			client->Connect("127.0.0.1", server->GetPort());

			REQUIRE(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ConnectionFailed);
			CHECK(record.text == "the server has another key than expected");
			CHECK(Pump({ server.get() }, [&]() { return server->GetConnections().empty(); }));
		}

		NetworkOptions options = GetRelayOptions();
		options.SetUnknownServersAllowed(true);
		const auto client = NetworkClient::Create(options);

		REQUIRE(Connect(*server, *client));
		CheckWorks(*server, *client);
	}

	TEST_CASE("TCP through someone in between")
	{
		const auto server = NetworkServer::Create(GetRelayOptions());
		const auto client = CreateClient(*server, GetRelayOptions());
		Relay relay(*server);
		REQUIRE(ConnectThrough(relay, *server, *client));

		DisconnectRecord record;
		record.Watch(*server);
		std::vector<std::string> texts;
		server->SetIndicationHandler<TextPacket>([&](ConnectionId, const TextPacket& packet) { texts.push_back(packet.text); });

		SUBCASE("no text is sent in clear, and a close is believed")
		{
			bool isAnswered = false;
			client->SetIndicationHandler<TextPacket>([&](ConnectionId, const TextPacket&) { isAnswered = true; });

			client->Send(TextPacket{ "a secret question" });
			server->Send(server->GetConnections()[0], TextPacket{ "a secret answer" });
			REQUIRE(PumpThrough(relay, *server, *client, [&]() { return texts.size() == 1 && isAnswered; }));

			client->Disconnect("a secret farewell");
			REQUIRE(PumpThrough(relay, *server, *client, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::RemoteRequest);
			CHECK(record.text == "a secret farewell");

			for (const std::vector<std::byte>& seen : relay.seen)
			{
				CHECK_FALSE(seen.empty());
				CHECK_FALSE(Contains(seen, "secret"));
			}
		}

		SUBCASE("cut in the middle of a frame")
		{
			relay.tamper = [&](std::size_t, std::vector<std::byte> frame)
				{
					frame.resize(frame.size() / 2);
					relay.isCut = true;
					return frame;
				};

			client->Send(TextPacket{ "cut" });
			REQUIRE(PumpThrough(relay, *server, *client, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ConnectionFailed);
			CHECK(texts.empty());
		}

		SUBCASE("end of the stream without the close")
		{
			relay.tamper = [](std::size_t direction, std::vector<std::byte> frame)
				{
					if (direction == Relay::toServer)
						frame.clear();

					return frame;
				};

			client->Disconnect("bye");
			REQUIRE(PumpThrough(relay, *server, *client, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ConnectionFailed);
		}

		SUBCASE("close which was made up")
		{
			PacketWriter writer;
			writer.Write(NetworkMessageType::Close);
			writer.Write(DisconnectReason::RemoteRequest);
			writer.WriteString("made up");
			MessageFramer::Append(relay.pending[Relay::toServer], writer.GetData());

			REQUIRE(PumpThrough(relay, *server, *client, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ProtocolError);
			CHECK(record.text == changedText);
		}
	}

	TEST_CASE("TCP carries messages up to the maximum size")
	{
		const NetworkOptions options = GetOptions(NetworkProtocol::Tcp);
		const auto server = NetworkServer::Create(options);
		const auto client = CreateClient(*server, options);
		REQUIRE(Connect(*server, *client));

		BlobPacket sent;
		sent.bytes.resize(options.GetMaxMessageSize() - sizeof(std::uint32_t)); // the count in front of them

		for (std::size_t i = 0; i < sent.bytes.size(); i++)
			sent.bytes[i] = static_cast<std::uint8_t>(i * 13 + i / 241);

		std::vector<std::uint8_t> atServer;
		std::vector<std::uint8_t> atClient;
		server->SetIndicationHandler<BlobPacket>([&](ConnectionId, const BlobPacket& packet) { atServer = packet.bytes; });
		client->SetIndicationHandler<BlobPacket>([&](ConnectionId, const BlobPacket& packet) { atClient = packet.bytes; });

		client->Send(sent);
		server->Send(server->GetConnections()[0], sent);

		CHECK(Pump({ server.get(), client.get() }, [&]() { return !atServer.empty() && !atClient.empty(); }));
		CHECK(atServer == sent.bytes);
		CHECK(atClient == sent.bytes);
	}

	TEST_CASE("TCP refuses other protocol versions before reading the rest")
	{
		const auto server = NetworkServer::Create(GetOptions(NetworkProtocol::Tcp));

		// the hello of the first version, and one of a later version which looks different
		for (const std::uint16_t version : { std::uint16_t{ 1 }, std::uint16_t{ 3 } })
		{
			RawClient raw(*server);

			PacketWriter writer;
			writer.Write(NetworkMessageType::Hello);
			writer.Write(std::uint32_t{ 0x4E4C4554 });
			writer.Write(version);
			writer.Write(std::uint32_t{ 0 });

			if (version > 2)
				writer.WriteString("something new");

			raw.SendFramed(writer);

			const std::vector<std::byte> answer = raw.ReceiveFrame();
			PacketReader reader(answer);
			CHECK(reader.Read<NetworkMessageType>() == NetworkMessageType::Refuse);
			CHECK(reader.Read<DisconnectReason>() == DisconnectReason::VersionMismatch);
			CHECK(reader.IsAtEnd());
		}

		CHECK(server->GetConnections().empty());
	}
}
