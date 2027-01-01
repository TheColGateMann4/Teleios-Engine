// what is special about UDP: bad networks, the handshake and hostile datagrams
#include "NetworkTestTools.h"

#include "Networking/PacketReader.h"
#include "Networking/Socket/Socket.h"
#include "Networking/Socket/UdpConnection.h"

#include <doctest/doctest.h>

#include <set>

using namespace NetworkTestTools;

namespace
{
	struct SequencedPacket
	{
		static constexpr std::uint16_t packetId = 20;
		std::uint32_t number = 0;

		void Write(PacketWriter& writer) const { writer.Write(number); }
		void Read(PacketReader& reader) { number = reader.Read<std::uint32_t>(); }
	};

	struct SnapshotPacket
	{
		static constexpr std::uint16_t packetId = 21;
		std::uint32_t number = 0;

		void Write(PacketWriter& writer) const { writer.Write(number); }
		void Read(PacketReader& reader) { number = reader.Read<std::uint32_t>(); }
	};

	struct DataPacket
	{
		static constexpr std::uint16_t packetId = 22;
		std::vector<std::uint8_t> bytes;

		void Write(PacketWriter& writer) const { writer.WriteArray(bytes); }
		void Read(PacketReader& reader) { bytes = reader.ReadArray<std::uint8_t>(); }
	};

	std::vector<std::uint8_t> MakeData(std::size_t size)
	{
		std::vector<std::uint8_t> data(size);

		for (std::size_t i = 0; i < size; i++)
			data[i] = static_cast<std::uint8_t>(i * 13 + i / 241);

		return data;
	}

	std::vector<std::byte> MakeMessage(std::size_t size, int seed)
	{
		std::vector<std::byte> message(size);

		for (std::size_t i = 0; i < size; i++)
			message[i] = static_cast<std::byte>(i * 3 + static_cast<std::size_t>(seed));

		return message;
	}

	// two connections with a fake clock and a fake network between them
	struct Link
	{
		UdpConnection first;
		UdpConnection second;
		UdpConnection::Messages firstMessages;
		UdpConnection::Messages secondMessages;
		unsigned int sent = 0;
		unsigned int loseEvery = 0;

		static UdpConnection::Settings GetSettings(std::uint32_t initialSequence)
		{
			UdpConnection::Settings settings;
			settings.token = 123;
			settings.maxMessageSize = 2 * 1024 * 1024;
			settings.maxQueuedBytes = 8 * 1024 * 1024;
			settings.initialSequence = initialSequence;
			return settings;
		}

		explicit Link(std::uint32_t initialSequence = 0)
			:
			first(GetSettings(initialSequence)),
			second(GetSettings(initialSequence))
		{

		}

		void Deliver(UdpConnection& from, UdpConnection& to, UdpConnection::Messages& messages)
		{
			UdpConnection::Datagrams datagrams;
			from.Flush(datagrams);

			for (const std::vector<std::byte>& datagram : datagrams)
				if (++sent, loseEvery == 0 || sent % loseEvery != 0)
					to.Receive(datagram, messages);
		}

		void Step(float deltaTime = 1.0f / 60.0f)
		{
			first.Advance(deltaTime);
			second.Advance(deltaTime);
			Deliver(first, second, secondMessages);
			Deliver(second, first, firstMessages);
		}
	};

	PacketWriter StartDatagram(std::uint32_t sequence, std::uint64_t token = 123, std::uint32_t ack = 0xFFFFFFFF,
		std::uint32_t ackBits = 0, std::uint64_t streamAck = 0)
	{
		PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Payload);
		writer.Write(token);
		writer.Write(sequence);
		writer.Write(ack);
		writer.Write(ackBits);
		writer.Write(streamAck);
		return writer;
	}

	void WriteSegment(PacketWriter& writer, std::uint64_t offset, std::span<const std::byte> data)
	{
		writer.Write(UdpProtocol::Chunk::Stream);
		writer.Write(offset);
		writer.Write(static_cast<std::uint16_t>(data.size()));
		writer.WriteBytes(data);
	}

	// does the handshake by hand, without the engine on its side
	struct RawPeer
	{
		NetworkServer& server;
		UdpSocket socket = UdpSocket::Open(0);
		SocketAddress address;
		std::uint64_t nonce = 0;
		std::vector<std::byte> response;

		explicit RawPeer(NetworkServer& server_)
			:
			server(server_)
		{
			const AddressLookup lookup("127.0.0.1", server.GetPort());
			address = lookup.GetAddresses().at(0);
		}

		void Send(std::span<const std::byte> data)
		{
			CHECK(socket.Send(address, data) == SocketStatus::Ok);
		}

		// updates the server until a datagram of the kind arrives, empty if none does
		std::vector<std::byte> Receive(UdpProtocol::Kind kind, float deadline = 2.0f)
		{
			std::array<std::byte, 2048> buffer;
			std::vector<std::byte> found;
			SocketAddress from;

			Pump({ &server }, [&]()
				{
					for (;;)
					{
						const SocketResult result = socket.Receive(buffer, from);

						if (result.status != SocketStatus::Ok)
							return false;

						if (result.size >= UdpProtocol::prefixSize && static_cast<UdpProtocol::Kind>(buffer[4]) == kind)
						{
							found.assign(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(result.size));
							return true;
						}
					}
				}, deadline);

			return found;
		}

		std::vector<std::byte> MakeRequest(std::size_t size = UdpProtocol::maxDatagramSize) const
		{
			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::ConnectRequest);
			writer.Write(UdpProtocol::version);
			writer.Write(std::uint32_t{ 0 });
			writer.Write(nonce);

			std::vector<std::byte> data = writer.TakeData();
			data.resize(size);
			return data;
		}

		// asks for a cookie and builds the response to it
		void Challenge(std::uint64_t nonce_)
		{
			nonce = nonce_;
			Send(MakeRequest());

			const std::vector<std::byte> challenge = Receive(UdpProtocol::Kind::Challenge);
			REQUIRE(challenge.size() < UdpProtocol::maxDatagramSize);

			PacketReader reader(std::span(challenge).subspan(UdpProtocol::prefixSize));
			REQUIRE(reader.Read<std::uint64_t>() == nonce);

			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Response);
			writer.Write(UdpProtocol::version);
			writer.Write(std::uint32_t{ 0 });
			writer.Write(nonce);
			writer.WriteBytes(reader.ReadBytes(reader.GetRemaining()));
			response = writer.TakeData();
		}
	};

	std::uint64_t ReadToken(const std::vector<std::byte>& accept)
	{
		REQUIRE(accept.size() > UdpProtocol::prefixSize);

		PacketReader reader(std::span(accept).subspan(UdpProtocol::prefixSize));
		reader.Read<std::uint64_t>(); // nonce
		return reader.Read<std::uint64_t>();
	}
}

TEST_SUITE("Network")
{
	TEST_CASE("UDP survives a bad network")
	{
		NetworkOptions options = GetOptions(NetworkProtocol::Udp);
		options.SetTimeout(20.0f);
		options.SetSimulation({ 0.2f, 0.1f, 0.05f, 0.03f, 7 });

		const auto server = NetworkServer::Create(options);
		const auto client = CreateClient(*server, options);
		REQUIRE(Connect(*server, *client));

		struct Side
		{
			std::vector<std::uint32_t> reliable;
			std::set<std::uint32_t> snapshots;
			unsigned int repeatedSnapshots = 0;
			std::vector<std::uint8_t> data;
			unsigned int confirmed = 0;
			unsigned int rejected = 0;
		};

		Side sides[2];
		const std::array<NetworkEndpoint*, 2> endpoints = { server.get(), client.get() };
		const std::vector<std::uint8_t> data = MakeData(300 * 1024);

		for (std::size_t i = 0; i < 2; i++)
		{
			Side& side = sides[i];
			NetworkEndpoint& endpoint = *endpoints[i];

			endpoint.SetIndicationHandler<SequencedPacket>([&side](ConnectionId, const SequencedPacket& packet) { side.reliable.push_back(packet.number); });
			endpoint.SetIndicationHandler<SnapshotPacket>([&side](ConnectionId, const SnapshotPacket& packet)
				{
					if (!side.snapshots.insert(packet.number).second)
						side.repeatedSnapshots++;
				});
			endpoint.SetIndicationHandler<DataPacket>([&side](ConnectionId, const DataPacket& packet) { side.data = packet.bytes; });
			endpoint.SetRequestHandler<SequencedPacket>([](ConnectionId, const SequencedPacket& packet, NetworkResponder responder)
				{
					if (packet.number == 0)
						responder.Reject(7);
					else
						responder.Confirm(SequencedPacket{ packet.number * 2 });
				});

			const ConnectionId connection = endpoint.GetConnections()[0];
			endpoint.Send(connection, DataPacket{ data });

			const auto handleResult = [&side](const NetworkResult<SequencedPacket>& result)
				{
					if (result.IsConfirmed() && result.value.number == 42)
						side.confirmed++;

					if (result.status == NetworkRequestStatus::Rejected && result.rejectionCode == 7)
						side.rejected++;
				};

			endpoint.SendRequest<SequencedPacket>(connection, SequencedPacket{ 21 }, handleResult, 30.0f);
			endpoint.SendRequest<SequencedPacket>(connection, SequencedPacket{ 0 }, handleResult, 30.0f);
		}

		constexpr std::uint32_t count = 100;
		std::uint32_t next = 0;

		const bool isDone = Pump({ server.get(), client.get() }, [&]()
			{
				if (next < count)
				{
					for (NetworkEndpoint* pEndpoint : endpoints)
					{
						pEndpoint->Broadcast(SequencedPacket{ next });
						pEndpoint->Broadcast(SnapshotPacket{ next }, NetworkDelivery::Unreliable);
					}

					next++;
					return false;
				}

				return std::all_of(std::begin(sides), std::end(sides), [&](const Side& side)
					{
						return side.reliable.size() == count && side.data.size() == data.size() && side.confirmed == 1 && side.rejected == 1;
					});
			}, 30.0f);

		CHECK(isDone);

		for (const Side& side : sides)
		{
			CHECK(side.data == data);
			REQUIRE(side.reliable.size() == count);

			for (std::uint32_t i = 0; i < count; i++)
				CHECK(side.reliable[i] == i);

			CHECK(side.repeatedSnapshots == 0);
			CHECK(side.snapshots.size() > count / 2);
			CHECK(side.snapshots.size() < count);
		}

		const NetworkStatistics statistics = client->GetStatistics(client->GetConnection());
		CHECK(statistics.roundTripTime > 0.05f);
		CHECK(statistics.packetLoss > 0.05f);
		CHECK(statistics.bytesSent > data.size());
		CHECK(statistics.bytesReceived > data.size());
	}

	TEST_CASE("UDP delivers a large message quickly without losses")
	{
		const NetworkOptions options = GetOptions(NetworkProtocol::Udp);
		const auto server = NetworkServer::Create(options);
		const auto client = CreateClient(*server, options);
		REQUIRE(Connect(*server, *client));

		const std::vector<std::uint8_t> data = MakeData(options.GetMaxMessageSize() - sizeof(std::uint32_t));
		std::vector<std::uint8_t> received;
		server->SetIndicationHandler<DataPacket>([&](ConnectionId, const DataPacket& packet) { received = packet.bytes; });

		client->Send(DataPacket{ data });
		CHECK(Pump({ server.get(), client.get() }, [&]() { return !received.empty(); }, 2.0f));
		CHECK(received == data);
	}

	TEST_CASE("UDP connection keeps up at 60 updates per second")
	{
		Link link;
		const std::vector<std::byte> message = MakeMessage(1024 * 1024, 1);
		REQUIRE(link.first.Queue(message, NetworkDelivery::Reliable));

		int steps = 0;

		for (; steps < 120 && link.secondMessages.empty(); steps++)
			link.Step();

		CHECK(steps < 20);
		REQUIRE(link.secondMessages.size() == 1);
		CHECK(link.secondMessages[0] == message);
	}

	TEST_CASE("UDP connection sends little when idle")
	{
		Link link;
		REQUIRE(link.first.Queue(MakeMessage(100, 1), NetworkDelivery::Reliable));

		for (int i = 0; i < 100; i++)
			link.Step(0.01f);

		CHECK_FALSE(link.first.HasUnsentData());

		// a heartbeat of each side per second and the ack of it
		const unsigned int before = link.sent;

		for (int i = 0; i < 1000; i++)
			link.Step(0.01f);

		CHECK(link.sent - before <= 44);
		CHECK(link.first.GetSilence() < 1.5f);
	}

	TEST_CASE("UDP connection keeps order across the wrap of sequences")
	{
		Link link(0xFFFFFFF0);
		link.loseEvery = 5;

		for (int i = 0; i < 200; i++)
		{
			REQUIRE(link.first.Queue(MakeMessage(2000, i), NetworkDelivery::Reliable));
			link.Step();
		}

		for (int i = 0; i < 2000 && link.secondMessages.size() < 200; i++)
			link.Step();

		REQUIRE(link.secondMessages.size() == 200);

		for (int i = 0; i < 200; i++)
			CHECK(link.secondMessages[static_cast<std::size_t>(i)] == MakeMessage(2000, i));
	}

	TEST_CASE("UDP connection limits waiting data")
	{
		UdpConnection::Settings settings = Link::GetSettings(0);
		settings.maxQueuedBytes = 1000;
		UdpConnection connection(settings);

		CHECK(connection.Queue(MakeMessage(600, 0), NetworkDelivery::Reliable));
		CHECK_FALSE(connection.Queue(MakeMessage(600, 0), NetworkDelivery::Reliable));
		CHECK_FALSE(connection.Queue(MakeMessage(600, 0), NetworkDelivery::Unreliable));
	}

	TEST_CASE("UDP connection refuses forged and broken datagrams")
	{
		Link link;
		UdpConnection::Messages messages;
		const std::vector<std::byte> data = MakeMessage(100, 5);

		std::vector<std::byte> stream;
		MessageFramer::Append(stream, data);
		const std::span<const std::byte> bytes(stream);

		SUBCASE("acks of what was never sent")
		{
			REQUIRE(link.second.Queue(data, NetworkDelivery::Reliable));
			CHECK(link.second.Receive(StartDatagram(0, 123, 1000, 0xFFFFFFFF, 1'000'000).GetData(), messages));
			CHECK(link.second.HasUnsentData());

			link.Step();
			link.Step();
			REQUIRE(link.firstMessages.size() == 1);
			CHECK(link.firstMessages[0] == data);
		}

		SUBCASE("data outside of the window")
		{
			std::uint32_t sequence = 0;

			for (const std::uint64_t offset : { std::uint64_t{ UdpConnection::receiveWindow }, std::uint64_t{ UdpConnection::receiveWindow - 10 }, ~std::uint64_t{ 0 } - 10 })
			{
				PacketWriter writer = StartDatagram(sequence++);
				WriteSegment(writer, offset, bytes);
				CHECK_FALSE(link.second.Receive(writer.GetData(), messages));
			}

			CHECK(link.second.GetBufferedSize() == 0);
		}

		SUBCASE("wrong token, truncated chunk, unknown chunk and short datagrams")
		{
			PacketWriter other = StartDatagram(0, 124);
			WriteSegment(other, 0, bytes);
			CHECK_FALSE(link.second.Receive(other.GetData(), messages));

			PacketWriter writer = StartDatagram(0);
			WriteSegment(writer, 0, bytes);

			for (std::size_t size = 0; size < writer.GetData().size(); size++)
				if (size != UdpProtocol::payloadHeaderSize)
					CHECK_FALSE(link.second.Receive(std::span(writer.GetData()).first(size), messages));

			writer.Write(std::uint8_t{ 99 });
			CHECK_FALSE(link.second.Receive(writer.GetData(), messages));
			CHECK(messages.empty());
			CHECK(link.second.GetBufferedSize() == 0);
		}

		SUBCASE("overlapping and repeated segments")
		{
			const std::array<std::pair<std::size_t, std::size_t>, 6> pieces = { { { 50, 20 }, { 60, 30 }, { 50, 20 }, { 80, 24 }, { 0, 55 }, { 0, 104 } } };
			std::uint32_t sequence = 0;

			for (const auto& [offset, size] : pieces)
			{
				PacketWriter writer = StartDatagram(sequence++);
				WriteSegment(writer, offset, bytes.subspan(offset, size));
				CHECK(link.second.Receive(writer.GetData(), messages));
				CHECK(link.second.GetBufferedSize() <= stream.size());
			}

			REQUIRE(messages.size() == 1);
			CHECK(messages[0] == data);
		}

		SUBCASE("a datagram which arrives twice")
		{
			PacketWriter writer = StartDatagram(3);
			writer.Write(UdpProtocol::Chunk::Unreliable);
			writer.Write(static_cast<std::uint16_t>(data.size()));
			writer.WriteBytes(data);

			CHECK(link.second.Receive(writer.GetData(), messages));
			CHECK_FALSE(link.second.Receive(writer.GetData(), messages));
			CHECK(messages.size() == 1);
		}

		SUBCASE("a message of a wrong size")
		{
			const std::array<std::byte, 4> length = { std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0x7F } };
			PacketWriter writer = StartDatagram(0);
			WriteSegment(writer, 0, length);
			CHECK(link.second.Receive(writer.GetData(), messages));
			CHECK(link.second.IsBroken());
		}
	}

	TEST_CASE("UDP handshake by hand")
	{
		const auto server = NetworkServer::Create(GetOptions(NetworkProtocol::Udp));

		unsigned int connected = 0;
		DisconnectRecord record;
		record.Watch(*server);
		server->SetConnectedHandler([&](ConnectionId) { connected++; });

		RawPeer peer(*server);

		// a short request gets no answer, which would be larger than it
		peer.nonce = 1;
		peer.Send(peer.MakeRequest(100));
		CHECK(peer.Receive(UdpProtocol::Kind::Challenge, 0.1f).empty());

		peer.Challenge(1);
		const std::vector<std::byte> first = peer.response;

		std::vector<std::byte> forged = first;
		forged.back() ^= std::byte{ 1 };
		peer.Send(forged);
		CHECK(peer.Receive(UdpProtocol::Kind::Accept, 0.1f).empty());
		CHECK(server->GetConnections().empty());

		peer.Send(first);
		const std::uint64_t token = ReadToken(peer.Receive(UdpProtocol::Kind::Accept));

		// as if the accept was lost
		peer.Send(first);
		CHECK(ReadToken(peer.Receive(UdpProtocol::Kind::Accept)) == token);
		CHECK(connected == 1);
		REQUIRE(server->GetConnections().size() == 1);

		// wrong token, truncated and unknown datagrams
		{
			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Close);
			writer.Write(token + 1);
			writer.Write(DisconnectReason::RemoteRequest);
			writer.WriteString("");
			peer.Send(writer.GetData());

			const std::vector<std::byte> garbage = MakeMessage(1300, 9);
			peer.Send(garbage);
			peer.Send(std::span(garbage).first(3));

			for (std::size_t size = 1; size < first.size(); size++)
				peer.Send(std::span(first).first(size));

			for (int kind = 0; kind < 10; kind++)
				peer.Send(UdpProtocol::Start(static_cast<UdpProtocol::Kind>(kind)).GetData());

			Pump({ server.get() }, []() { return false; }, 0.1f);
			CHECK(record.count == 0);
			CHECK(server->GetConnections().size() == 1);
		}

		// started again on the same port
		peer.Challenge(2);
		peer.Send(peer.response);
		CHECK(ReadToken(peer.Receive(UdpProtocol::Kind::Accept)) != token);
		CHECK(Pump({ server.get() }, [&]() { return record.count == 1; }));
		CHECK(connected == 2);
		CHECK(server->GetConnections().size() == 1);

		// the old response does not bring the old connection back
		peer.Send(first);
		CHECK(peer.Receive(UdpProtocol::Kind::Accept, 0.1f).empty());
		CHECK(connected == 2);

		// a cookie does not stay good
		peer.Challenge(3);
		server->Update(6.0f);
		peer.Send(peer.response);
		CHECK(peer.Receive(UdpProtocol::Kind::Accept, 0.1f).empty());
		CHECK(connected == 2);
	}

	TEST_CASE("UDP client connects again from the same port")
	{
		NetworkOptions options = GetOptions(NetworkProtocol::Udp);
		options.SetMaxConnections(1);

		const auto server = NetworkServer::Create(options);
		const auto client = CreateClient(*server, options);
		std::string address;

		for (int i = 0; i < 3; i++)
		{
			client->Connect("127.0.0.1", server->GetPort());
			REQUIRE(Pump({ server.get(), client.get() }, [&]()
				{
					return client->GetState() == NetworkClientState::Connected && server->GetConnections().size() == 1;
				}));

			const std::string current = server->GetAddress(server->GetConnections()[0]);
			CHECK((address.empty() || current == address));
			address = current;

			client->Disconnect();
			REQUIRE(Pump({ server.get(), client.get() }, [&]() { return server->GetConnections().empty(); }, 2.0f));
		}
	}

	TEST_CASE("UDP limits unreliable packets to one datagram")
	{
		const auto server = NetworkServer::Create(GetOptions(NetworkProtocol::Udp));
		const auto client = CreateClient(*server, GetOptions(NetworkProtocol::Udp));
		REQUIRE(Connect(*server, *client));

		const std::size_t size = client->GetMaxUnreliableSize() - sizeof(std::uint32_t);
		std::size_t received = 0;
		server->SetIndicationHandler<DataPacket>([&](ConnectionId, const DataPacket& packet) { received = packet.bytes.size(); });

		client->Send(DataPacket{ MakeData(size) }, NetworkDelivery::Unreliable);
		CHECK(Pump({ server.get(), client.get() }, [&]() { return received == size; }));
		CHECK_THROWS(client->Send(DataPacket{ MakeData(size + 1) }, NetworkDelivery::Unreliable));
	}

	TEST_CASE("UDP server which is gone without a notice times out")
	{
		NetworkOptions options = GetOptions(NetworkProtocol::Udp);
		options.SetTimeout(0.5f);
		options.SetHeartbeatInterval(0.1f);

		const auto server = NetworkServer::Create(options);
		const auto client = CreateClient(*server, options);
		REQUIRE(Connect(*server, *client));

		DisconnectRecord record;
		record.Watch(*client);

		// not updated anymore
		CHECK(Pump({ client.get() }, [&]() { return record.count == 1; }, 3.0f));
		CHECK(record.reason == DisconnectReason::Timeout);
	}
}
