// networking over loopback
#include "NetworkTestTools.h"

#include "Networking/NetworkPeer.h"
#include "Networking/Socket/MessageFramer.h"
#include "Networking/Socket/NetworkTransport.h"
#include "Networking/Socket/Socket.h"

#include <doctest/doctest.h>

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
		TcpSocket socket;

		RawClient(const RawClient&) = delete;
		RawClient& operator=(const RawClient&) = delete;
		RawClient(RawClient&&) = delete;
		RawClient& operator=(RawClient&&) = delete;

		RawClient(NetworkServer& server)
		{
			const AddressLookup lookup("127.0.0.1", server.GetPort());
			socket = TcpSocket::StartConnect(lookup.GetAddresses().at(0));

			REQUIRE(Pump({ &server }, [&]() { return socket.CheckConnect() == SocketStatus::Ok; }));
		}

		void Send(std::span<const std::byte> data)
		{
			CHECK(socket.Send(data).size == data.size());
		}

		void SendFramed(const PacketWriter& writer)
		{
			std::vector<std::byte> stream;
			MessageFramer::Append(stream, writer.GetData());
			Send(stream);
		}

		void SendHello()
		{
			PacketWriter writer;
			writer.Write(NetworkMessageType::Hello);
			writer.Write(std::uint32_t{ 0x4E4C4554 });
			writer.Write(std::uint16_t{ 1 });
			writer.Write(std::uint32_t{ 0 });
			SendFramed(writer);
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
				raw.SendHello();
				raw.Send(ToBytes({ 100, 0, 0, 0, 0, 1 }));
				REQUIRE(Pump({ server.get(), client.get() }, [&]() { return server->GetConnections().size() == 2; }));
			}

			CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ConnectionFailed);
		}

		SUBCASE("huge length")
		{
			RawClient raw(*server);
			raw.SendHello();
			raw.Send(ToBytes({ 0xFF, 0xFF, 0xFF, 0x7F }));
			CHECK(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }));
			CHECK(record.reason == DisconnectReason::ProtocolError);
		}

		SUBCASE("packet which can't be read")
		{
			bool isHandled = false;
			server->SetRequestHandler<NumberPacket>([&](ConnectionId, const NumberPacket&, NetworkResponder) { isHandled = true; });

			RawClient raw(*server);
			raw.SendHello();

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
}
