// what is special about UDP: bad networks, the handshake, encryption and hostile datagrams
#include "NetworkTestTools.h"

#include "Networking/PacketReader.h"
#include "Networking/Socket/MessageLayer.h"
#include "Networking/Socket/SecureHandshake.h"
#include "Networking/Socket/Socket.h"
#include "Networking/Socket/UdpConnection.h"
#include "Networking/Socket/UdpTransport.h"

#include <doctest/doctest.h>

#include <map>
#include <random>
#include <set>

using namespace NetworkTestTools;

namespace
{
	using Datagram = std::vector<std::byte>;

	// these have no server key to expect
	NetworkOptions UdpOptions()
	{
		NetworkOptions options = GetOptions(NetworkProtocol::Udp);
		options.SetUnknownServersAllowed(true);
		return options;
	}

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

	// of both directions of a connection
	struct Keys
	{
		CryptoKey first = CryptoKey::Random();
		CryptoKey second = CryptoKey::Random();

		CryptoChannel ForFirst() const { return CryptoChannel(first, second); }
		CryptoChannel ForSecond() const { return CryptoChannel(second, first); }
	};

	UdpConnection::Settings GetSettings(std::uint64_t initialSequence = 0, std::uint64_t connectionId = 123)
	{
		UdpConnection::Settings settings;
		settings.connectionId = connectionId;
		settings.maxMessageSize = 2 * 1024 * 1024;
		settings.maxQueuedBytes = 8 * 1024 * 1024;
		settings.initialSequence = initialSequence;
		return settings;
	}

	// two connections with a fake clock and a fake network between them
	struct Link
	{
		Keys keys;
		UdpConnection first;
		UdpConnection second;
		UdpConnection::Messages firstMessages;
		UdpConnection::Messages secondMessages;
		unsigned int sent = 0;
		unsigned int loseEvery = 0;

		explicit Link(std::uint64_t initialSequence = 0)
			:
			first(GetSettings(initialSequence), keys.ForFirst()),
			second(GetSettings(initialSequence), keys.ForSecond())
		{

		}

		void Deliver(UdpConnection& from, UdpConnection& to, UdpConnection::Messages& messages)
		{
			UdpConnection::Datagrams datagrams;
			from.Flush(datagrams);

			for (const Datagram& datagram : datagrams)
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

	// the one datagram which a connection with nothing else to do sends
	Datagram TakeDatagram(UdpConnection& connection)
	{
		UdpConnection::Datagrams datagrams;
		connection.Flush(datagrams);
		REQUIRE(datagrams.size() == 1);
		return datagrams[0];
	}

	Datagram TakePing(UdpConnection& connection)
	{
		connection.Ping();
		return TakeDatagram(connection);
	}

	// what is sealed in a payload, to be written by hand
	PacketWriter StartContent(std::uint32_t ack = 0xFFFFFFFF, std::uint32_t ackBits = 0, std::uint64_t streamAck = 0)
	{
		PacketWriter writer;
		writer.Write(ack);
		writer.Write(ackBits);
		writer.Write(streamAck);
		return writer;
	}

	Datagram Seal(const CryptoChannel& channel, std::uint64_t counter, const PacketWriter& content, std::uint64_t connectionId = 123)
	{
		PacketWriter header = UdpProtocol::Start(UdpProtocol::Kind::Payload);
		header.Write(connectionId);
		header.Write(counter);

		Datagram datagram = header.GetData();
		channel.Seal(counter, header.GetData(), content.GetData(), datagram);
		return datagram;
	}

	void WriteSegment(PacketWriter& writer, std::uint64_t offset, std::span<const std::byte> data)
	{
		writer.Write(UdpProtocol::Chunk::Stream);
		writer.Write(offset);
		writer.Write(static_cast<std::uint16_t>(data.size()));
		writer.WriteBytes(data);
	}

	// every changed byte, every shorter and some longer versions
	std::vector<Datagram> MakeDamaged(const Datagram& datagram)
	{
		std::vector<Datagram> damaged;

		for (std::size_t i = 0; i < datagram.size(); i++)
		{
			damaged.push_back(datagram);
			damaged.back()[i] ^= std::byte{ 1 };
		}

		for (std::size_t size = 0; size < datagram.size(); size++)
			damaged.emplace_back(datagram.begin(), datagram.begin() + static_cast<std::ptrdiff_t>(size));

		for (const std::size_t size : { datagram.size() + 1, datagram.size() + 16, UdpProtocol::maxDatagramSize })
		{
			if (size > datagram.size())
			{
				damaged.push_back(datagram);
				damaged.back().resize(size);
			}
		}

		return damaged;
	}

	// empty if nothing of the kind is waiting, other kinds are dropped
	Datagram TakeFrom(UdpSocket& socket, UdpProtocol::Kind kind, SocketAddress& from)
	{
		std::array<std::byte, 2048> buffer;

		for (;;)
		{
			const SocketResult result = socket.Receive(buffer, from);

			if (result.status != SocketStatus::Ok)
				return {};

			if (result.size >= UdpProtocol::prefixSize && static_cast<UdpProtocol::Kind>(buffer[4]) == kind)
				return Datagram(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(result.size));
		}
	}

	SocketAddress LoopbackAddress(std::uint16_t port)
	{
		const AddressLookup lookup("127.0.0.1", port);
		return lookup.GetAddresses().at(0);
	}

	// the datagrams of one reliable message, for a side without the engine
	UdpConnection::Datagrams MakeReliable(UdpConnection& protocol, const PacketWriter& message)
	{
		REQUIRE(protocol.Queue(message.GetData(), NetworkDelivery::Reliable));

		UdpConnection::Datagrams datagrams;
		protocol.Flush(datagrams);
		REQUIRE_FALSE(datagrams.empty());
		return datagrams;
	}

	// with empty credentials, without it the server lists no connection
	PacketWriter MakeAdmissionRequest()
	{
		PacketWriter writer;
		writer.Write(NetworkMessageType::Indication);
		writer.Write(admissionRequestPacketId);
		return writer;
	}

	// accepted, without it the client stays connecting
	PacketWriter MakeAdmissionAnswer()
	{
		PacketWriter writer;
		writer.Write(NetworkMessageType::Indication);
		writer.Write(admissionAnswerPacketId);
		writer.Write(true);
		return writer;
	}

	// does the handshake by hand, without the engine on its side
	struct RawPeer
	{
		NetworkServer& server;
		UdpSocket socket = UdpSocket::Open(0);
		SocketAddress address;
		std::optional<ClientHandshake> keyExchange;
		std::uint64_t nonce = 0;
		Datagram response;

		explicit RawPeer(NetworkServer& server_)
			:
			server(server_),
			address(LoopbackAddress(server_.GetPort()))
		{

		}

		void Send(std::span<const std::byte> data)
		{
			CHECK(socket.Send(address, data) == SocketStatus::Ok);
		}

		// updates the server until a datagram of the kind arrives, empty if none does
		Datagram Receive(UdpProtocol::Kind kind, float deadline = 2.0f)
		{
			Datagram found;
			SocketAddress from;

			Pump({ &server }, [&]()
				{
					found = TakeFrom(socket, kind, from);
					return !found.empty();
				}, deadline);

			return found;
		}

		Datagram MakeRequest(std::size_t size = UdpProtocol::maxDatagramSize) const
		{
			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::ConnectRequest);
			writer.Write(UdpProtocol::version);
			writer.Write(std::uint32_t{ 0 });
			writer.Write(nonce);
			writer.WriteBytes(keyExchange->GetOneTimeKey().bytes);

			Datagram data = writer.TakeData();
			data.resize(size);
			return data;
		}

		// asks for a cookie and builds the response to it
		void Challenge(std::uint64_t nonce_, bool isNewKey = true)
		{
			nonce = nonce_;

			if (isNewKey)
				keyExchange.emplace();

			Send(MakeRequest());

			const Datagram challenge = Receive(UdpProtocol::Kind::Challenge);
			REQUIRE_FALSE(challenge.empty());
			REQUIRE(challenge.size() < UdpProtocol::maxDatagramSize);

			response = MakeResponse(challenge);
		}

		Datagram MakeResponse(const Datagram& challenge) const
		{
			PacketReader reader(std::span(challenge).subspan(UdpProtocol::prefixSize));
			REQUIRE(reader.Read<std::uint64_t>() == nonce);

			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Response);
			writer.Write(UdpProtocol::version);
			writer.Write(std::uint32_t{ 0 });
			writer.Write(nonce);
			writer.WriteBytes(reader.ReadBytes(reader.GetRemaining()));
			writer.WriteBytes(keyExchange->GetOneTimeKey().bytes);
			return writer.TakeData();
		}

		struct Accepted
		{
			std::uint64_t connectionId = 0;
			CryptoChannel channel;
		};

		Accepted Open(const Datagram& accept) const
		{
			REQUIRE(accept.size() > UdpProtocol::prefixSize);

			PacketReader reader(std::span(accept).subspan(UdpProtocol::prefixSize));
			const std::uint64_t acceptNonce = reader.Read<std::uint64_t>();
			const std::uint64_t stamp = reader.Read<std::uint64_t>();
			const std::uint64_t cookie = reader.Read<std::uint64_t>();
			const std::span<const std::byte> sealed = reader.ReadBytes(reader.GetRemaining());
			CHECK(acceptNonce == nonce);

			const auto result = keyExchange->OpenAccept(sealed, std::nullopt, UdpProtocol::MakeTranscript(0, nonce, stamp, cookie));
			REQUIRE(result.has_value());

			PacketReader content(result->content);
			return { content.Read<std::uint64_t>(), result->channel };
		}

		void Admit(UdpConnection& protocol)
		{
			for (const Datagram& datagram : MakeReliable(protocol, MakeAdmissionRequest()))
				Send(datagram);
		}
	};

	// answers a client by hand, so the accept can be held back, changed and repeated
	struct RawServer
	{
		NetworkClient& client;
		UdpSocket socket = UdpSocket::Open(0);
		NetworkKeyPair key = NetworkKeyPair::Generate();
		SocketAddress from;
		NetworkPublicKey clientKey;
		std::uint64_t nonce = 0;
		std::optional<CryptoChannel> channel; // of the last accept which was made

		explicit RawServer(NetworkClient& client_)
			:
			client(client_)
		{

		}

		void Send(std::span<const std::byte> data)
		{
			CHECK(socket.Send(from, data) == SocketStatus::Ok);
		}

		Datagram Receive(UdpProtocol::Kind kind)
		{
			Datagram found;

			Pump({ &client }, [&]()
				{
					found = TakeFrom(socket, kind, from);
					return !found.empty();
				}, 3.0f);

			REQUIRE_FALSE(found.empty());
			return found;
		}

		// challenges the client and waits for its response
		void Challenge(std::uint64_t stamp)
		{
			ReceiveRequest();
			SendChallenge(stamp);
			ReceiveResponse(stamp);
		}

		void ReceiveRequest()
		{
			const Datagram request = Receive(UdpProtocol::Kind::ConnectRequest);

			PacketReader reader(std::span(request).subspan(UdpProtocol::prefixSize));
			reader.Read<std::uint16_t>(); // version
			reader.Read<std::uint32_t>(); // application version
			nonce = reader.Read<std::uint64_t>();
			const std::span<const std::byte> bytes = reader.ReadBytes(NetworkPublicKey::size);
			REQUIRE(bytes.size() == clientKey.bytes.size());
			std::copy(bytes.begin(), bytes.end(), clientKey.bytes.begin());
		}

		// the cookie is the stamp plus one
		void SendChallenge(std::uint64_t stamp)
		{
			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Challenge);
			writer.Write(nonce);
			writer.Write(stamp);
			writer.Write(stamp + 1);
			Send(writer.GetData());
		}

		void ReceiveResponse(std::uint64_t stamp)
		{
			// other responses may wait in the socket
			for (std::uint64_t answered = 0; answered != stamp;)
			{
				const Datagram response = Receive(UdpProtocol::Kind::Response);

				PacketReader responseReader(std::span(response).subspan(UdpProtocol::prefixSize));
				responseReader.Read<std::uint16_t>();
				responseReader.Read<std::uint32_t>();
				responseReader.Read<std::uint64_t>();
				answered = responseReader.Read<std::uint64_t>();
			}
		}

		// for the response to the challenge of the stamp, as machine 2
		Datagram MakeAccept(std::uint64_t stamp)
		{
			PacketWriter content;
			content.Write(std::uint64_t{ 77 });
			content.Write(std::uint32_t{ 2 });

			const auto exchange = ServerHandshake::MakeAccept(key, clientKey, UdpProtocol::MakeTranscript(0, nonce, stamp, stamp + 1), content.GetData());
			REQUIRE(exchange.has_value());
			channel.emplace(exchange->channel);

			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Accept);
			writer.Write(nonce);
			writer.Write(stamp);
			writer.Write(stamp + 1);
			writer.WriteBytes(exchange->accept);
			return writer.TakeData();
		}

		Datagram MakeDeny(DisconnectReason reason) const
		{
			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Deny);
			writer.Write(nonce);
			writer.Write(reason);
			return writer.TakeData();
		}

		// lets the client in, once it has the last accept which was made
		void Admit()
		{
			REQUIRE(channel.has_value());
			UdpConnection protocol(GetSettings(0, 77), *channel);

			for (const Datagram& datagram : MakeReliable(protocol, MakeAdmissionAnswer()))
				Send(datagram);
		}
	};

	// sits between a client and a server, as someone on the way could
	struct Relay
	{
		UdpSocket socket = UdpSocket::Open(0);
		SocketAddress server;
		SocketAddress client;
		std::vector<Datagram> fromClient;
		std::vector<Datagram> fromServer;
		bool isHoldingCloses = false; // those of the client are only recorded
		// for several clients behind this one address, what the server sends reaches all of them
		bool isForAllClients = false;
		std::vector<SocketAddress> clients;

		explicit Relay(std::uint16_t serverPort)
			:
			server(LoopbackAddress(serverPort))
		{

		}

		// of a client which is gone
		void Discard()
		{
			std::array<std::byte, 2048> buffer;
			SocketAddress from;

			for (int i = 0; i < 1000 && socket.Receive(buffer, from).status != SocketStatus::WouldBlock; i++)
			{

			}
		}

		// does the handshake from the address of the client
		void Handshake(RawPeer& peer, std::initializer_list<NetworkEndpoint*> endpoints)
		{
			const auto receive = [&](UdpProtocol::Kind kind)
				{
					Datagram found;
					fromServer.clear();

					Pump(endpoints, [&]()
						{
							Pass();

							for (const Datagram& datagram : fromServer)
								if (static_cast<UdpProtocol::Kind>(datagram.at(4)) == kind)
									found = datagram;

							return !found.empty();
						}, 2.0f);

					REQUIRE_FALSE(found.empty());
					return found;
				};

			const std::size_t count = peer.server.GetConnections().size();

			peer.nonce = 9;
			peer.keyExchange.emplace();
			socket.Send(server, peer.MakeRequest());
			socket.Send(server, peer.MakeResponse(receive(UdpProtocol::Kind::Challenge)));
			const RawPeer::Accepted accepted = peer.Open(receive(UdpProtocol::Kind::Accept));
			UdpConnection protocol(GetSettings(0, accepted.connectionId), accepted.channel);

			for (const Datagram& datagram : MakeReliable(protocol, MakeAdmissionRequest()))
				socket.Send(server, datagram);

			CHECK(Pump(endpoints, [&]()
				{
					Pass();
					return peer.server.GetConnections().size() == count + 1;
				}, 2.0f));
		}

		void Pass()
		{
			std::array<std::byte, 2048> buffer;
			SocketAddress from;

			for (;;)
			{
				const SocketResult result = socket.Receive(buffer, from);

				if (result.status != SocketStatus::Ok)
					return;

				const Datagram datagram(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(result.size));

				if (from == server)
				{
					fromServer.push_back(datagram);

					// each one ignores what belongs to another
					if (isForAllClients)
						for (const SocketAddress& address : clients)
							socket.Send(address, datagram);
					else
						socket.Send(client, datagram);
				}
				else
				{
					client = from;
					fromClient.push_back(datagram);

					if (std::find(clients.begin(), clients.end(), from) == clients.end())
						clients.push_back(from);

					if (!isHoldingCloses || static_cast<UdpProtocol::Kind>(datagram.at(4)) != UdpProtocol::Kind::Close)
						socket.Send(server, datagram);
				}
			}
		}
	};

	bool Contains(const Datagram& datagram, std::string_view text)
	{
		const std::span<const std::byte> bytes = std::as_bytes(std::span(text));
		return std::search(datagram.begin(), datagram.end(), bytes.begin(), bytes.end()) != datagram.end();
	}
}

TEST_SUITE("Network")
{
	TEST_CASE("UDP survives a bad network")
	{
		NetworkOptions options = UdpOptions();
		options.SetTimeout(20.0f);
		options.SetSimulation({ 0.2f, 0.2f, 0.05f, 0.03f, 7 });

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
		const NetworkOptions options = UdpOptions();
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
		const Keys keys;
		UdpConnection::Settings settings = GetSettings();
		settings.maxQueuedBytes = 1000;
		UdpConnection connection(settings, keys.ForFirst());

		CHECK(connection.Queue(MakeMessage(600, 0), NetworkDelivery::Reliable));
		CHECK_FALSE(connection.Queue(MakeMessage(600, 0), NetworkDelivery::Reliable));
		CHECK_FALSE(connection.Queue(MakeMessage(600, 0), NetworkDelivery::Unreliable));
	}

	TEST_CASE("UDP connection refuses forged and broken datagrams")
	{
		Link link;
		const CryptoChannel first = link.keys.ForFirst(); // to seal what the first one never would
		UdpConnection::Messages messages;
		const std::vector<std::byte> data = MakeMessage(100, 5);

		std::vector<std::byte> stream;
		MessageFramer::Append(stream, data);
		const std::span<const std::byte> bytes(stream);

		SUBCASE("acks of what was never sent")
		{
			REQUIRE(link.second.Queue(data, NetworkDelivery::Reliable));
			CHECK(link.second.Receive(Seal(first, 0, StartContent(1000, 0xFFFFFFFF, 1'000'000)), messages));
			CHECK(link.second.HasUnsentData());

			link.Step();
			link.Step();
			REQUIRE(link.firstMessages.size() == 1);
			CHECK(link.firstMessages[0] == data);
		}

		SUBCASE("data outside of the window")
		{
			std::uint64_t counter = 0;

			for (const std::uint64_t offset : { std::uint64_t{ UdpConnection::receiveWindow }, std::uint64_t{ UdpConnection::receiveWindow - 10 }, ~std::uint64_t{ 0 } - 10 })
			{
				PacketWriter content = StartContent();
				WriteSegment(content, offset, bytes);
				CHECK_FALSE(link.second.Receive(Seal(first, counter++, content), messages));
			}

			CHECK(link.second.GetBufferedSize() == 0);
		}

		SUBCASE("unknown chunk and a header which is cut off")
		{
			PacketWriter content = StartContent();
			WriteSegment(content, 0, bytes);
			content.Write(std::uint8_t{ 99 });
			CHECK_FALSE(link.second.Receive(Seal(first, 0, content), messages));

			PacketWriter cut;
			cut.Write(std::uint32_t{ 0 });
			CHECK_FALSE(link.second.Receive(Seal(first, 0, cut), messages));

			CHECK(messages.empty());
			CHECK(link.second.GetBufferedSize() == 0);
		}

		SUBCASE("overlapping and repeated segments")
		{
			const std::array<std::pair<std::size_t, std::size_t>, 6> pieces = { { { 50, 20 }, { 60, 30 }, { 50, 20 }, { 80, 24 }, { 0, 55 }, { 0, 104 } } };
			std::uint64_t counter = 0;

			for (const auto& [offset, size] : pieces)
			{
				PacketWriter content = StartContent();
				WriteSegment(content, offset, bytes.subspan(offset, size));
				CHECK(link.second.Receive(Seal(first, counter++, content), messages));
				CHECK(link.second.GetBufferedSize() <= stream.size());
			}

			REQUIRE(messages.size() == 1);
			CHECK(messages[0] == data);
		}

		SUBCASE("a datagram which arrives twice")
		{
			PacketWriter content = StartContent();
			content.Write(UdpProtocol::Chunk::Unreliable);
			content.Write(static_cast<std::uint16_t>(data.size()));
			content.WriteBytes(data);
			const Datagram datagram = Seal(first, 3, content);

			CHECK(link.second.Receive(datagram, messages));
			CHECK_FALSE(link.second.Receive(datagram, messages));
			CHECK(messages.size() == 1);
		}

		SUBCASE("a message of a wrong size")
		{
			const std::array<std::byte, 4> length = { std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0x7F } };
			PacketWriter content = StartContent();
			WriteSegment(content, 0, length);
			CHECK(link.second.Receive(Seal(first, 0, content), messages));
			CHECK(link.second.IsBroken());
		}
	}

	TEST_CASE("UDP connection refuses changed, truncated and extended datagrams")
	{
		Link link;
		UdpConnection::Messages messages;
		const std::vector<std::byte> data = MakeMessage(40, 2);

		REQUIRE(link.first.Queue(data, NetworkDelivery::Reliable));
		const Datagram payload = TakeDatagram(link.first);
		const Datagram close = link.first.MakeClose(DisconnectReason::RemoteRequest, "bye");
		link.second.Advance(0.5f);

		for (const Datagram& datagram : MakeDamaged(payload))
		{
			CHECK_FALSE(link.second.Receive(datagram, messages));
			CHECK_FALSE(link.second.ReadClose(datagram).has_value());
		}

		for (const Datagram& datagram : MakeDamaged(close))
		{
			CHECK_FALSE(link.second.Receive(datagram, messages));
			CHECK_FALSE(link.second.ReadClose(datagram).has_value());
		}

		// as if none of them had arrived
		CHECK(messages.empty());
		CHECK(link.second.GetBufferedSize() == 0);
		CHECK(link.second.GetSilence() == 0.5f);
		CHECK(link.second.GetStatistics().bytesReceived == 0);

		CHECK_FALSE(link.second.Receive(close, messages));
		CHECK_FALSE(link.second.ReadClose(payload).has_value());

		CHECK(link.second.Receive(payload, messages));
		REQUIRE(messages.size() == 1);
		CHECK(messages[0] == data);

		const std::optional<UdpConnection::CloseNotice> notice = link.second.ReadClose(close);
		REQUIRE(notice.has_value());
		CHECK(notice->reason == DisconnectReason::RemoteRequest);
		CHECK(notice->text == "bye");
	}

	TEST_CASE("UDP connection refuses replayed datagrams")
	{
		constexpr std::uint64_t start = 5;

		Link link(start);
		UdpConnection::Messages messages;

		const Datagram oldest = TakePing(link.first);
		CHECK(link.second.Receive(oldest, messages));
		CHECK_FALSE(link.second.Receive(oldest, messages));

		const Datagram close = link.first.MakeClose(DisconnectReason::RemoteRequest, {});
		Datagram latest;

		// far enough for the window to leave them behind
		for (int i = 0; i < 1100; i++)
		{
			latest = TakePing(link.first);
			CHECK(link.second.Receive(latest, messages));
		}

		CHECK_FALSE(link.second.Receive(oldest, messages));
		CHECK_FALSE(link.second.Receive(latest, messages));
		CHECK_FALSE(link.second.ReadClose(close).has_value());

		// 2^32 later the same datagram has the same sequence again
		Link other(start);
		const Datagram first = TakePing(other.first);
		CHECK(other.second.Receive(Seal(other.keys.ForFirst(), start + (std::uint64_t{ 1 } << 32), StartContent()), messages));
		CHECK_FALSE(other.second.Receive(first, messages));
	}

	TEST_CASE("UDP connection only takes datagrams of the other side")
	{
		Link link;
		Link other;
		UdpConnection::Messages messages;

		UdpConnection wrongId(GetSettings(0, 124), link.keys.ForSecond());

		const Datagram payload = TakePing(link.first);
		const Datagram close = link.first.MakeClose(DisconnectReason::RemoteRequest, {});

		// sent back, in a connection with other keys and in one with another id
		for (UdpConnection* pConnection : { &link.first, &other.second, &wrongId })
		{
			CHECK_FALSE(pConnection->Receive(payload, messages));
			CHECK_FALSE(pConnection->ReadClose(close).has_value());
		}

		CHECK(link.second.Receive(payload, messages));
		CHECK(link.second.ReadClose(close).has_value());
	}

	TEST_CASE("UDP connection ignores garbage with a huge counter")
	{
		Link link;
		UdpConnection::Messages messages;
		const Keys wrong;
		const std::uint64_t huge = std::uint64_t{ 1 } << 62;

		link.second.Advance(0.5f);

		Datagram garbage = Seal(wrong.ForFirst(), huge, StartContent());
		CHECK_FALSE(link.second.Receive(garbage, messages));

		const std::vector<std::byte> noise = MakeMessage(64, 7);
		std::copy(noise.begin(), noise.begin() + 21, garbage.begin() + static_cast<std::ptrdiff_t>(UdpProtocol::clearHeaderSize));
		CHECK_FALSE(link.second.Receive(garbage, messages));

		CHECK(link.second.GetSilence() == 0.5f);
		CHECK(link.second.Receive(TakePing(link.first), messages));
		CHECK(link.second.GetSilence() == 0.0f);
	}

	TEST_CASE("UDP connection delivers a stream whole over a network which loses, repeats, delays and reorders")
	{
		Link link;
		std::mt19937 random(11);
		const auto happens = [&random]() { return random() % 5 == 0; };

		// by the step in which they arrive, and to the second or to the first
		std::multimap<int, std::pair<bool, Datagram>> network;
		constexpr int count = 100;

		for (int step = 0; step < 5000 && link.secondMessages.size() < std::size_t{ count }; step++)
		{
			if (step < count)
				REQUIRE(link.first.Queue(MakeMessage(3000, step), NetworkDelivery::Reliable));

			for (const bool isToSecond : { true, false })
			{
				UdpConnection& from = isToSecond ? link.first : link.second;
				from.Advance(1.0f / 60.0f);

				UdpConnection::Datagrams datagrams;
				from.Flush(datagrams);

				// reordered
				for (std::size_t i = 1; i < datagrams.size(); i++)
					if (happens())
						std::swap(datagrams[i - 1], datagrams[i]);

				for (const Datagram& datagram : datagrams)
				{
					if (happens()) // lost
						continue;

					const int copies = happens() ? 2 : 1;

					for (int i = 0; i < copies; i++)
					{
						const int delay = happens() ? 2 + static_cast<int>(random() % 12) : 1;
						network.emplace(step + delay, std::pair{ isToSecond, datagram });
					}
				}
			}

			while (!network.empty() && network.begin()->first <= step)
			{
				const auto& [isToSecond, datagram] = network.begin()->second;

				if (isToSecond)
					link.second.Receive(datagram, link.secondMessages);
				else
					link.first.Receive(datagram, link.firstMessages);

				network.erase(network.begin());
			}
		}

		REQUIRE(link.secondMessages.size() == std::size_t{ count });

		for (int i = 0; i < count; i++)
			CHECK(link.secondMessages[static_cast<std::size_t>(i)] == MakeMessage(3000, i));
	}

	TEST_CASE("UDP handshake by hand")
	{
		const auto server = NetworkServer::Create(UdpOptions());

		unsigned int connected = 0;
		DisconnectRecord record;
		record.Watch(*server);
		server->SetConnectedHandler([&](ConnectionId) { connected++; });

		RawPeer peer(*server);

		// a short request gets no answer, which would be larger than it
		peer.nonce = 1;
		peer.keyExchange.emplace();
		peer.Send(peer.MakeRequest(100));
		CHECK(peer.Receive(UdpProtocol::Kind::Challenge, 0.1f).empty());

		peer.Challenge(1);
		const Datagram first = peer.response;

		// the cookie covers itself and the key of the client
		for (const std::size_t position : { first.size() - 1, first.size() - NetworkPublicKey::size - 1 })
		{
			Datagram forged = first;
			forged[position] ^= std::byte{ 1 };
			peer.Send(forged);
			CHECK(peer.Receive(UdpProtocol::Kind::Accept, 0.1f).empty());
		}

		CHECK(server->GetConnections().empty());

		peer.Send(first);
		const Datagram accept = peer.Receive(UdpProtocol::Kind::Accept);
		const RawPeer::Accepted accepted = peer.Open(accept);

		// as if the accept was lost
		peer.Send(first);
		CHECK(peer.Receive(UdpProtocol::Kind::Accept) == accept);

		// and after a new challenge, whose response has another stamp
		peer.Challenge(1, false);
		CHECK(peer.response != first);
		peer.Send(peer.response);
		CHECK(peer.Receive(UdpProtocol::Kind::Accept) == accept);

		// not listed before its admission
		CHECK(connected == 0);
		CHECK(server->GetConnections().empty());

		// once the client was heard it has the accept, and it is not kept
		UdpConnection protocol(GetSettings(0, accepted.connectionId), accepted.channel);
		peer.Admit(protocol);
		Pump({ server.get() }, []() { return false; }, 0.1f);
		CHECK(connected == 1);
		REQUIRE(server->GetConnections().size() == 1);

		// drops what is still waiting
		SocketAddress from;
		peer.Receive(UdpProtocol::Kind::Deny, 0.1f);

		peer.Send(first);
		CHECK(peer.Receive(UdpProtocol::Kind::Accept, 0.1f).empty());

		// forged, truncated and unknown datagrams
		{
			PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Close);
			writer.Write(accepted.connectionId);
			writer.Write(std::uint64_t{ 1000 });
			writer.Write(DisconnectReason::RemoteRequest);
			writer.WriteString("not sealed, but long enough to hold a tag");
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

		// the same nonce with another key is no repeat
		peer.Challenge(1);
		peer.Send(peer.response);
		const RawPeer::Accepted other = peer.Open(peer.Receive(UdpProtocol::Kind::Accept));
		CHECK(other.connectionId != accepted.connectionId);
		UdpConnection otherProtocol(GetSettings(0, other.connectionId), other.channel);
		peer.Admit(otherProtocol);
		CHECK(Pump({ server.get() }, [&]() { return connected == 2; }, 1.0f));
		CHECK(server->GetConnections().size() == 2);

		// the older one does not answer the probe
		CHECK(Pump({ server.get() }, [&]() { return record.count == 1; }, 4.0f));
		CHECK(server->GetConnections().size() == 1);

		// started again on the same port, and in at once
		peer.Challenge(2);
		peer.Send(peer.response);
		const RawPeer::Accepted again = peer.Open(peer.Receive(UdpProtocol::Kind::Accept));
		CHECK(again.connectionId != accepted.connectionId);
		UdpConnection second(GetSettings(0, again.connectionId), again.channel);
		peer.Admit(second);
		CHECK(Pump({ server.get() }, [&]() { return record.count == 2; }, 4.0f));
		CHECK(connected == 3);
		CHECK(server->GetConnections().size() == 1);

		// the old response does not bring the old connection back
		peer.Send(first);
		CHECK(peer.Receive(UdpProtocol::Kind::Accept, 0.1f).empty());
		CHECK(connected == 3);

		// a real close, with the counter after that of the admission
		peer.Send(second.MakeClose(DisconnectReason::RemoteRequest, "done"));
		CHECK(Pump({ server.get() }, [&]() { return record.count == 3; }));
		CHECK(record.reason == DisconnectReason::RemoteRequest);
		CHECK(record.text == "done");

		// a cookie does not stay good
		peer.Challenge(3);
		server->Update(6.0f);
		peer.Send(peer.response);
		CHECK(peer.Receive(UdpProtocol::Kind::Accept, 0.1f).empty());
		CHECK(connected == 3);
	}

	TEST_CASE("UDP client only believes an accept which was not changed")
	{
		const auto client = NetworkClient::Create(UdpOptions());
		RawServer server(*client);

		client->Connect("127.0.0.1", server.socket.GetLocalPort());
		server.Challenge(100);
		const Datagram accept = server.MakeAccept(100);

		std::size_t sent = 0;

		for (const Datagram& datagram : MakeDamaged(accept))
		{
			if (datagram.empty())
				continue;

			server.Send(datagram);

			// so nothing piles up in the socket
			if (++sent % 16 == 0)
				client->Update(0.0f);
		}

		Pump({ client.get() }, []() { return false; }, 0.2f);
		CHECK(client->GetState() == NetworkClientState::Connecting);

		server.Send(accept);
		server.Admit();
		CHECK(Pump({ client.get() }, [&]() { return client->GetState() == NetworkClientState::Connected; }));
		CHECK(client->GetMachineId() == MachineId{ 2 });

		// repeated, it changes nothing
		DisconnectRecord record;
		record.Watch(*client);
		server.Send(accept);
		Pump({ client.get() }, []() { return false; }, 0.1f);
		CHECK(record.count == 0);
		CHECK(client->GetState() == NetworkClientState::Connected);
	}

	TEST_CASE("UDP client takes the accept of an earlier response")
	{
		const auto client = NetworkClient::Create(UdpOptions());
		RawServer server(*client);

		client->Connect("127.0.0.1", server.socket.GetLocalPort());
		server.Challenge(100);

		// no accept arrives for so long that the client asks for a new challenge
		client->Update(3.1f);
		server.Challenge(200);

		// the server has the connection of the first response and repeats its accept
		server.Send(server.MakeAccept(100));
		server.Admit();
		CHECK(Pump({ client.get() }, [&]() { return client->GetState() == NetworkClientState::Connected; }));
	}

	TEST_CASE("UDP client does not believe a deny at once")
	{
		const auto client = NetworkClient::Create(UdpOptions());
		RawServer server(*client);
		DisconnectRecord record;
		record.Watch(*client);

		client->Connect("127.0.0.1", server.socket.GetLocalPort());
		server.Challenge(100);
		server.Send(server.MakeDeny(DisconnectReason::ServerFull));
		server.Send(server.MakeDeny(DisconnectReason::VersionMismatch));

		// until they have arrived
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		client->Update(0.0f);
		client->Update(0.9f);
		CHECK(record.count == 0);
		CHECK(client->GetState() == NetworkClientState::Connecting);

		SUBCASE("the accept still comes")
		{
			server.Send(server.MakeAccept(100));
			server.Admit();
			CHECK(Pump({ client.get() }, [&]() { return client->GetState() == NetworkClientState::Connected; }));
			CHECK(record.count == 0);
		}

		SUBCASE("no accept comes")
		{
			client->Update(0.2f);
			CHECK(record.count == 1);
			CHECK(record.reason == DisconnectReason::ServerFull);
		}
	}

	TEST_CASE("UDP client is not made deaf by a forged challenge")
	{
		const auto client = NetworkClient::Create(UdpOptions());
		RawServer server(*client);
		DisconnectRecord record;
		record.Watch(*client);

		client->Connect("127.0.0.1", server.socket.GetLocalPort());
		server.ReceiveRequest();
		server.SendChallenge(50);

		SUBCASE("alone") {}
		SUBCASE("with a deny") { server.Send(server.MakeDeny(DisconnectReason::ServerFull)); }

		server.SendChallenge(100);
		server.ReceiveResponse(100);
		server.Send(server.MakeAccept(100));
		server.Admit();

		CHECK(Pump({ client.get() }, [&]() { return client->GetState() == NetworkClientState::Connected; }));
		CHECK(record.count == 0);
	}

	TEST_CASE("UDP client only connects to the owner of the expected key")
	{
		NetworkOptions serverOptions = GetOptions(NetworkProtocol::Udp);
		const NetworkKeyPair serverKey = NetworkKeyPair::Generate();
		serverOptions.SetKeyPair(serverKey);
		const auto server = NetworkServer::Create(serverOptions);

		NetworkOptions options = GetOptions(NetworkProtocol::Udp);

		SUBCASE("the right key")
		{
			options.SetServerKey(serverKey.GetPublicKey());
			const auto client = NetworkClient::Create(options);
			CHECK(Connect(*server, *client));
		}

		SUBCASE("another key")
		{
			options.SetServerKey(NetworkKeyPair::Generate().GetPublicKey());
			options.SetTimeout(1.0f);
			const auto client = NetworkClient::Create(options);
			DisconnectRecord record;
			record.Watch(*client);

			client->Connect("127.0.0.1", server->GetPort());
			REQUIRE(Pump({ server.get(), client.get() }, [&]() { return record.count == 1; }, 3.0f));
			CHECK(record.reason == DisconnectReason::Timeout);
			CHECK(record.text == "the server has another key than expected");
		}

		SUBCASE("no key")
		{
			options.SetUnknownServersAllowed(false);
			const auto client = NetworkClient::Create(options);
			CHECK_THROWS(client->Connect("127.0.0.1", server->GetPort()));
		}
	}

	TEST_CASE("UDP shows nothing of messages and refuses what is forged on the way")
	{
		const std::string secret = "nobody on the way may read this";
		const std::string reply = "nor this answer of the server";
		const std::string farewell = "nor why it ended";

		const auto server = NetworkServer::Create(UdpOptions());
		const auto client = NetworkClient::Create(UdpOptions());
		Relay relay(server->GetPort());

		std::string atServer;
		std::string atClient;
		unsigned int received = 0;
		const auto toText = [](const DataPacket& packet) { return std::string(packet.bytes.begin(), packet.bytes.end()); };

		server->SetIndicationHandler<DataPacket>([&](ConnectionId, const DataPacket& packet) { atServer = toText(packet); received++; });
		client->SetIndicationHandler<DataPacket>([&](ConnectionId, const DataPacket& packet) { atClient = toText(packet); received++; });

		DisconnectRecord record;
		record.Watch(*server);

		const auto pump = [&](auto isDone, float deadline = 5.0f)
			{
				return Pump({ server.get(), client.get() }, [&]()
					{
						relay.Pass();
						return isDone();
					}, deadline);
			};
		const auto pass = [&]() { pump([]() { return false; }, 0.1f); };

		client->Connect("127.0.0.1", relay.socket.GetLocalPort());
		REQUIRE(pump([&]() { return client->GetState() == NetworkClientState::Connected && server->GetConnections().size() == 1; }));

		client->Send(DataPacket{ { secret.begin(), secret.end() } });
		server->Send(server->GetConnections()[0], DataPacket{ { reply.begin(), reply.end() } });
		REQUIRE(pump([&]() { return atServer == secret && atClient == reply; }));
		pass();

		// everything again, what the server sent also back to it
		{
			const std::vector<Datagram> fromClient = relay.fromClient;
			const std::vector<Datagram> fromServer = relay.fromServer;

			for (const Datagram& datagram : fromClient)
				relay.socket.Send(relay.server, datagram);

			for (const Datagram& datagram : fromServer)
			{
				relay.socket.Send(relay.client, datagram);
				relay.socket.Send(relay.server, datagram);
			}

			pass();
			CHECK(received == 2);
			CHECK(record.count == 0);
			CHECK(client->GetState() == NetworkClientState::Connected);
		}

		relay.isHoldingCloses = true;
		client->Disconnect(farewell);

		const auto isClose = [](const Datagram& datagram) { return static_cast<UdpProtocol::Kind>(datagram.at(4)) == UdpProtocol::Kind::Close; };
		REQUIRE(pump([&]() { return std::count_if(relay.fromClient.begin(), relay.fromClient.end(), isClose) == 3; }));

		std::vector<Datagram> closes;
		std::copy_if(relay.fromClient.begin(), relay.fromClient.end(), std::back_inserter(closes), isClose);
		CHECK(closes[1] == closes[0]);
		CHECK(closes[2] == closes[0]);

		std::size_t sent = 0;

		for (const Datagram& datagram : MakeDamaged(closes[0]))
		{
			if (datagram.empty())
				continue;

			relay.socket.Send(relay.server, datagram);

			if (++sent % 16 == 0)
				server->Update(0.0f);
		}

		pass();
		CHECK(record.count == 0);
		CHECK(server->GetConnections().size() == 1);

		relay.socket.Send(relay.server, closes[0]);
		REQUIRE(pump([&]() { return record.count == 1; }));
		CHECK(record.reason == DisconnectReason::RemoteRequest);
		CHECK(record.text == farewell);

		relay.socket.Send(relay.server, closes[0]);
		pass();
		CHECK(record.count == 1);

		for (const std::vector<Datagram>* pDatagrams : { &relay.fromClient, &relay.fromServer })
		{
			for (const Datagram& datagram : *pDatagrams)
			{
				CHECK_FALSE(Contains(datagram, secret));
				CHECK_FALSE(Contains(datagram, reply));
				CHECK_FALSE(Contains(datagram, farewell));
			}
		}
	}

	TEST_CASE("UDP client connects again from the same port")
	{
		NetworkOptions options = UdpOptions();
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

	TEST_CASE("UDP client which started again on the same port gets in at once")
	{
		NetworkOptions options = UdpOptions();
		bool isFull = false;

		SUBCASE("a server with room") {}
		SUBCASE("a full server, which first has to find out that the old one is gone")
		{
			options.SetMaxConnections(1);
			isFull = true;
		}

		const auto server = NetworkServer::Create(options);
		Relay relay(server->GetPort());
		DisconnectRecord record;
		record.Watch(*server);

		const auto connect = [&](NetworkClient& client, float deadline)
			{
				client.Connect("127.0.0.1", relay.socket.GetLocalPort());

				return Pump({ server.get(), &client }, [&]()
					{
						relay.Pass();
						return client.GetState() == NetworkClientState::Connected;
					}, deadline);
			};

		auto client = NetworkClient::Create(options);
		REQUIRE(connect(*client, 5.0f));

		// nothing of its end reaches the server
		client.reset();
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		relay.Discard();
		relay.fromServer.clear();

		client = NetworkClient::Create(options);
		// without waiting for the probe of 2 s, unless there is no room
		REQUIRE(connect(*client, isFull ? 6.0f : 1.5f));

		CHECK(Pump({ server.get(), client.get() }, [&]()
			{
				relay.Pass();
				return record.count == 1;
			}, 4.0f));
		CHECK(record.reason == DisconnectReason::ConnectionFailed);
		CHECK(record.text == "replaced by a new connection from the same address");
		CHECK(server->GetConnections().size() == 1);
		CHECK(client->GetState() == NetworkClientState::Connected);
		CHECK(std::none_of(relay.fromServer.begin(), relay.fromServer.end(), [](const Datagram& datagram)
			{
				return static_cast<UdpProtocol::Kind>(datagram.at(4)) == UdpProtocol::Kind::Deny;
			}));
	}

	TEST_CASE("UDP client on the address of a living one is refused by a full server")
	{
		NetworkOptions options = UdpOptions();
		options.SetMaxConnections(1);

		const auto server = NetworkServer::Create(options);
		const auto first = NetworkClient::Create(options);
		const auto second = NetworkClient::Create(options);
		Relay relay(server->GetPort());
		relay.isForAllClients = true;
		DisconnectRecord record;
		record.Watch(*server);
		DisconnectRecord refused;
		refused.Watch(*second);

		const auto pump = [&](auto isDone, float deadline)
			{
				return Pump({ server.get(), first.get(), second.get() }, [&]()
					{
						relay.Pass();
						return isDone();
					}, deadline);
			};

		first->Connect("127.0.0.1", relay.socket.GetLocalPort());
		REQUIRE(pump([&]() { return first->GetState() == NetworkClientState::Connected && server->GetConnections().size() == 1; }, 5.0f));
		const ConnectionId connection = server->GetConnections()[0];

		// held while the first one is probed, which answers
		second->Connect("127.0.0.1", relay.socket.GetLocalPort());
		REQUIRE(pump([&]() { return refused.count == 1; }, 4.0f));
		CHECK(refused.reason == DisconnectReason::ServerFull);

		// longer than the probe
		pump([]() { return false; }, 2.5f);
		CHECK(record.count == 0);
		CHECK(first->GetState() == NetworkClientState::Connected);
		CHECK(server->GetConnections() == std::vector{ connection });
	}

	TEST_CASE("UDP handshake from the address of a living client leaves it connected")
	{
		const auto server = NetworkServer::Create(UdpOptions());
		const auto client = NetworkClient::Create(UdpOptions());
		Relay relay(server->GetPort());
		DisconnectRecord record;
		record.Watch(*server);
		unsigned int received = 0;
		server->SetIndicationHandler<DataPacket>([&](ConnectionId, const DataPacket&) { received++; });

		const auto pump = [&](auto isDone, float deadline)
			{
				return Pump({ server.get(), client.get() }, [&]()
					{
						relay.Pass();
						return isDone();
					}, deadline);
			};

		client->Connect("127.0.0.1", relay.socket.GetLocalPort());
		REQUIRE(pump([&]() { return client->GetState() == NetworkClientState::Connected && server->GetConnections().size() == 1; }, 5.0f));
		const ConnectionId connection = server->GetConnections()[0];

		// someone who can send and read with the address of the client
		RawPeer attacker(*server);
		relay.Handshake(attacker, { server.get(), client.get() });

		// longer than the probe, which the client answers
		pump([]() { return false; }, 2.5f);
		CHECK(record.count == 0);
		CHECK(client->GetState() == NetworkClientState::Connected);
		CHECK(server->GetConnections().size() == 2);
		CHECK(std::count(server->GetConnections().begin(), server->GetConnections().end(), connection) == 1);

		client->Send(DataPacket{ MakeData(100) });
		CHECK(pump([&]() { return received == 1; }, 2.0f));
	}

	TEST_CASE("UDP client gets in although someone else holds a connection on its address")
	{
		const auto server = NetworkServer::Create(UdpOptions());
		const auto client = NetworkClient::Create(UdpOptions());
		Relay relay(server->GetPort());

		RawPeer attacker(*server);
		relay.Handshake(attacker, { server.get() });

		client->Connect("127.0.0.1", relay.socket.GetLocalPort());
		CHECK(Pump({ server.get(), client.get() }, [&]()
			{
				relay.Pass();
				return client->GetState() == NetworkClientState::Connected;
			}, 1.5f));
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
		NetworkOptions options = UdpOptions();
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
