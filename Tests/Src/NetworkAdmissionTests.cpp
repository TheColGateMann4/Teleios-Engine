// the admission of clients and joining peers by the application
#include "NetworkTestTools.h"

#include "Networking/NetworkPeer.h"
#include "Networking/Socket/MessageLayer.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace NetworkTestTools;

namespace
{
	constexpr NetworkProtocol testedProtocols[] = { NetworkProtocol::Tcp, NetworkProtocol::Udp };

	struct GreetingPacket
	{
		static constexpr std::uint16_t packetId = 40;
		std::string text;

		void Write(PacketWriter& writer) const { writer.WriteString(text); }
		void Read(PacketReader& reader) { text = reader.ReadString(); }
	};

	template<typename TFunction>
	void ForEachProtocol(TFunction function)
	{
		for (const NetworkProtocol protocol : testedProtocols)
		{
			CAPTURE(static_cast<int>(protocol));
			function(GetOptions(protocol));
		}
	}

	std::vector<std::byte> MakeCredentials(std::size_t size)
	{
		std::vector<std::byte> credentials(size);

		for (std::size_t i = 0; i < size; i++)
			credentials[i] = static_cast<std::byte>(i * 7 + i / 251);

		return credentials;
	}

	bool Equals(std::span<const std::byte> first, std::span<const std::byte> second)
	{
		return std::equal(first.begin(), first.end(), second.begin(), second.end());
	}

	// what a server and a client of it heard
	struct Session
	{
		std::unique_ptr<NetworkServer> server;
		std::unique_ptr<NetworkClient> client;
		std::vector<NetworkAdmission> admissions;
		DisconnectRecord serverRecord;
		DisconnectRecord clientRecord;
		unsigned int serverConnected = 0;
		unsigned int clientConnected = 0;

		explicit Session(const NetworkOptions& options)
			:
			server(NetworkServer::Create(options)),
			client(CreateClient(*server, options))
		{
			serverRecord.Watch(*server);
			clientRecord.Watch(*client);
			server->SetConnectedHandler([this](ConnectionId) { serverConnected++; });
			client->SetConnectedHandler([this](ConnectionId) { clientConnected++; });
		}
		Session(const Session&) = delete;
		Session& operator=(const Session&) = delete;
		Session(Session&&) = delete;
		Session& operator=(Session&&) = delete;

		// the admissions wait for the test to answer them
		void Keep()
		{
			server->SetAdmissionHandler([this](NetworkAdmission admission) { admissions.push_back(std::move(admission)); });
		}

		void Connect()
		{
			client->Connect("127.0.0.1", server->GetPort());
		}

		template<typename TCondition>
		bool Wait(TCondition isDone, float deadline = 10.0f)
		{
			return Pump({ server.get(), client.get() }, isDone, deadline);
		}

		// updates with a step of simulated time, quicker than real time
		void Simulate(float seconds)
		{
			for (float time = 0.0f; time < seconds; time += 0.05f)
			{
				server->Update(0.05f);
				client->Update(0.05f);
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		}
	};

	// a transport without the message layer, which so sends what no endpoint would
	struct RawEndpoint : public NetworkTransportListener
	{
		std::unique_ptr<NetworkTransport> transport;
		ConnectionId connection;
		std::vector<std::vector<std::byte>> messages;
		std::optional<DisconnectReason> ended;
		std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

		explicit RawEndpoint(NetworkOptions options)
		{
			options.SetHeartbeatInterval(0.1f);
			transport = NetworkTransport::Create(options);
		}

		virtual void OnConnected(ConnectionId connection_, MachineId, MachineId) override { connection = connection_; }
		virtual void OnMessage(ConnectionId, std::vector<std::byte> message) override { messages.push_back(std::move(message)); }
		virtual void OnDisconnected(ConnectionId, DisconnectReason reason, const std::string&) override { ended = reason; }

		void Update()
		{
			const auto now = std::chrono::steady_clock::now();
			transport->Update(std::chrono::duration<float>(now - last).count(), *this);
			last = now;
		}

		void Send(NetworkMessageType type, std::uint16_t packetId, std::span<const std::byte> body)
		{
			PacketWriter writer;
			writer.Write(type);
			writer.Write(packetId);

			if (type != NetworkMessageType::Indication)
				writer.Write(std::uint32_t{ 1 });

			writer.WriteBytes(body);
			transport->Send(connection, writer.GetData(), NetworkDelivery::Reliable);
			transport->Flush();
		}
	};

	// connects a raw client to the server of the session
	bool ConnectRaw(Session& session, RawEndpoint& raw)
	{
		raw.transport->Connect("127.0.0.1", session.server->GetPort());

		return Pump({ session.server.get() }, [&]()
			{
				raw.Update();
				return static_cast<bool>(raw.connection);
			});
	}

	NetworkOptions GetRawOptions(const Session& session, NetworkOptions options)
	{
		options.SetServerKey(session.server->GetPublicKey());
		return options;
	}

	struct PeerNode
	{
		std::unique_ptr<NetworkPeer> peer;
		unsigned int connected = 0;
		DisconnectRecord record;

		explicit PeerNode(const NetworkOptions& options = {})
			:
			peer(NetworkPeer::Create(options))
		{
			record.Watch(*peer);
			peer->SetConnectedHandler([this](ConnectionId) { connected++; });
		}
		PeerNode(const PeerNode&) = delete;
		PeerNode& operator=(const PeerNode&) = delete;
		PeerNode(PeerNode&&) = delete;
		PeerNode& operator=(PeerNode&&) = delete;
	};
}

TEST_SUITE("Network")
{
	TEST_CASE("Admission without a handler accepts everyone")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				Session session(options);
				session.Connect();

				REQUIRE(session.Wait([&]() { return session.clientConnected == 1 && session.serverConnected == 1; }));
				CHECK(session.client->GetState() == NetworkClientState::Connected);
				CHECK(session.server->GetConnections().size() == 1);
			});
	}

	TEST_CASE("Admission at once and later")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				const std::vector<std::byte> credentials = MakeCredentials(17);
				options.SetCredentials(credentials);

				Session session(options);
				bool isChecked = false;

				session.server->SetAdmissionHandler([&](NetworkAdmission admission)
					{
						isChecked = true;
						CHECK(Equals(admission.GetCredentials(), credentials));
						CHECK_FALSE(admission.GetAddress().empty());
						CHECK(session.server->GetConnections().empty());
						CHECK(session.server->GetMachineId(admission.GetConnection()));
						CHECK(admission.CanAnswer());

						admission.Accept();

						CHECK_FALSE(admission.CanAnswer());
						CHECK_THROWS(admission.Accept());
						CHECK_THROWS(admission.Refuse());
						// only inside of an update
						CHECK(session.serverConnected == 0);
					});

				session.Connect();
				REQUIRE(session.Wait([&]() { return session.clientConnected == 1 && session.serverConnected == 1; }));
				CHECK(isChecked);

				session.client->Disconnect();
				REQUIRE(session.Wait([&]() { return session.server->GetConnections().empty(); }));

				session.Keep();
				session.Connect();
				REQUIRE(session.Wait([&]() { return session.admissions.size() == 1; }));

				const ConnectionId waiting = session.admissions[0].GetConnection();
				unsigned int greetings = 0;
				session.server->SetIndicationHandler<GreetingPacket>([&](ConnectionId, const GreetingPacket&) { greetings++; });
				session.client->SetIndicationHandler<GreetingPacket>([&](ConnectionId, const GreetingPacket&) { greetings++; });

				session.client->Send(GreetingPacket{ "too early" });
				session.server->Send(waiting, GreetingPacket{ "too early" });
				session.server->Broadcast(GreetingPacket{ "too early" });
				session.Wait([]() { return false; }, 0.2f);

				CHECK(greetings == 0);
				CHECK(session.client->GetState() == NetworkClientState::Connecting);
				CHECK(session.server->GetConnections().empty());
				CHECK(session.serverConnected == 1);

				session.admissions[0].Accept();
				CHECK(session.serverConnected == 1);
				REQUIRE(session.Wait([&]() { return session.clientConnected == 2 && session.serverConnected == 2; }));
				CHECK(session.server->GetConnections() == std::vector{ waiting });
			});
	}

	TEST_CASE("Admission refused with a text, at once, later and by dropping it")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				Session session(options);

				const auto check = [&](unsigned int count, const std::string& text)
					{
						REQUIRE(session.Wait([&]() { return session.clientRecord.count == count; }));
						CHECK(session.clientRecord.reason == DisconnectReason::Refused);
						CHECK(session.clientRecord.text == text);
						CHECK(session.client->GetState() == NetworkClientState::Disconnected);
					};

				session.server->SetAdmissionHandler([](NetworkAdmission admission) { admission.Refuse("at once"); });
				session.Connect();
				check(1, "at once");

				session.Keep();
				session.Connect();
				REQUIRE(session.Wait([&]() { return session.admissions.size() == 1; }));
				session.admissions[0].Refuse(std::string(1000, 'x'));
				CHECK_FALSE(session.admissions[0].CanAnswer());
				CHECK_THROWS(session.admissions[0].Refuse());
				check(2, std::string(256, 'x'));

				session.server->SetAdmissionHandler([](NetworkAdmission) {});
				session.Connect();
				check(3, "");

				CHECK(session.clientConnected == 0);
				CHECK(session.serverConnected == 0);
				CHECK(session.serverRecord.count == 0);
				CHECK(session.server->GetConnections().empty());
			});
	}

	TEST_CASE("Admission answered after the client or the server is gone")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				Session session(options);
				session.Keep();
				session.Connect();
				REQUIRE(session.Wait([&]() { return session.admissions.size() == 1; }));

				session.client->Disconnect();
				REQUIRE(session.Wait([&]() { return !session.admissions[0].CanAnswer(); }));
				CHECK_NOTHROW(session.admissions[0].Accept());
				CHECK_THROWS(session.admissions[0].Accept());
				session.Wait([]() { return false; }, 0.1f);

				CHECK(session.serverConnected == 0);
				CHECK(session.serverRecord.count == 0);

				session.Connect();
				REQUIRE(session.Wait([&]() { return session.admissions.size() == 2; }));

				session.server.reset();
				CHECK_FALSE(session.admissions[1].CanAnswer());
				CHECK_NOTHROW(session.admissions[1].Refuse("late"));
			});
	}

	TEST_CASE("Admission credentials arrive unchanged")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				CHECK_THROWS(options.SetCredentials(MakeCredentials(NetworkOptions::maxCredentialsSize + 1)));
				CHECK(options.GetCredentials().empty());

				// they have a limit of their own
				options.SetMaxMessageSize(512);

				for (const std::size_t size : { std::size_t{ 0 }, NetworkOptions::maxCredentialsSize })
				{
					const std::vector<std::byte> credentials = MakeCredentials(size);
					options.SetCredentials(credentials);

					Session session(options);
					session.Keep();
					session.Connect();

					REQUIRE(session.Wait([&]() { return session.admissions.size() == 1; }));
					CHECK(Equals(session.admissions[0].GetCredentials(), credentials));

					session.admissions[0].Accept();
					CHECK(session.Wait([&]() { return session.clientConnected == 1; }));
				}
			});
	}

	TEST_CASE("Admission of messages before it and of a second one are protocol errors")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				Session session(options);
				RawEndpoint raw(GetRawOptions(session, options));
				unsigned int handled = 0;
				session.server->SetIndicationHandler<GreetingPacket>([&](ConnectionId, const GreetingPacket&) { handled++; });
				session.server->SetRequestHandler<GreetingPacket>([&](ConnectionId, const GreetingPacket&, NetworkResponder) { handled++; });

				PacketWriter greeting;
				GreetingPacket{ "early" }.Write(greeting);

				const auto checkDropped = [&]()
					{
						CHECK(Pump({ session.server.get() }, [&]()
							{
								raw.Update();
								return raw.ended.has_value();
							}));
						CHECK(raw.ended == DisconnectReason::ProtocolError);
						CHECK(handled == 0);
					};

				SUBCASE("an indication")
				{
					session.Keep();
					REQUIRE(ConnectRaw(session, raw));
					raw.Send(NetworkMessageType::Indication, GreetingPacket::packetId, greeting.GetData());
					checkDropped();
					CHECK(session.admissions.empty());
					CHECK(session.serverRecord.count == 0);
				}

				SUBCASE("a request")
				{
					session.Keep();
					REQUIRE(ConnectRaw(session, raw));
					raw.Send(NetworkMessageType::Request, GreetingPacket::packetId, greeting.GetData());
					checkDropped();
					CHECK(session.serverRecord.count == 0);
				}

				SUBCASE("a second admission while waiting")
				{
					session.Keep();
					REQUIRE(ConnectRaw(session, raw));
					raw.Send(NetworkMessageType::Indication, admissionRequestPacketId, {});
					raw.Send(NetworkMessageType::Indication, admissionRequestPacketId, {});
					checkDropped();
					REQUIRE(session.admissions.size() == 1);
					CHECK_FALSE(session.admissions[0].CanAnswer());
					CHECK(session.serverRecord.count == 0);
				}

				SUBCASE("a second admission once in")
				{
					REQUIRE(ConnectRaw(session, raw));
					raw.Send(NetworkMessageType::Indication, admissionRequestPacketId, {});
					REQUIRE(Pump({ session.server.get() }, [&]()
						{
							raw.Update();
							return session.serverConnected == 1;
						}));
					raw.Send(NetworkMessageType::Indication, admissionRequestPacketId, {});
					checkDropped();
					CHECK(session.serverRecord.count == 1);
					CHECK(session.serverRecord.reason == DisconnectReason::ProtocolError);
				}

				SUBCASE("credentials which are too large")
				{
					session.Keep();
					REQUIRE(ConnectRaw(session, raw));
					raw.Send(NetworkMessageType::Indication, admissionRequestPacketId, MakeCredentials(NetworkOptions::maxCredentialsSize + 1));
					checkDropped();
					CHECK(session.admissions.empty());
				}
			});
	}

	TEST_CASE("Admission answers which a server may not send")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				const NetworkKeyPair keyPair = NetworkKeyPair::Generate();
				options.SetKeyPair(keyPair);
				options.SetServerKey(keyPair.GetPublicKey());

				for (int variant = 0; variant < 3; variant++)
				{
					CAPTURE(variant);

					RawEndpoint server(options);
					server.transport->Listen(0);

					const auto client = NetworkClient::Create(options);
					DisconnectRecord record;
					record.Watch(*client);
					unsigned int handled = 0;
					client->SetIndicationHandler<GreetingPacket>([&](ConnectionId, const GreetingPacket&) { handled++; });

					client->Connect("127.0.0.1", server.transport->GetPort());
					REQUIRE(Pump({ client.get() }, [&]()
						{
							server.Update();
							return server.messages.size() == 1;
						}));

					PacketWriter writer;

					if (variant == 0)
					{
						// an indication may overtake the answer, it is dropped
						GreetingPacket{ "early" }.Write(writer);
						server.Send(NetworkMessageType::Indication, GreetingPacket::packetId, writer.GetData());
						server.Send(NetworkMessageType::Request, GreetingPacket::packetId, writer.GetData());
					}
					else if (variant == 1)
					{
						writer.Write(false);
						writer.Write(DisconnectReason::LocalRequest);
						writer.WriteString("");
						server.Send(NetworkMessageType::Indication, admissionAnswerPacketId, writer.GetData());
					}
					else
					{
						writer.Write(true);
						writer.Write(std::uint8_t{ 0 });
						server.Send(NetworkMessageType::Indication, admissionAnswerPacketId, writer.GetData());
					}

					CHECK(Pump({ client.get() }, [&]()
						{
							server.Update();
							return record.count == 1;
						}));
					CHECK(record.reason == DisconnectReason::ProtocolError);
					CHECK(handled == 0);
				}
			});
	}

	TEST_CASE("Admission times out without credentials and frees its place")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				options.SetTimeout(1.0f);
				options.SetHeartbeatInterval(0.1f);
				options.SetMaxConnections(1);

				Session session(options);
				session.Keep();
				RawEndpoint raw(GetRawOptions(session, options));
				REQUIRE(ConnectRaw(session, raw));

				REQUIRE(Pump({ session.server.get() }, [&]()
					{
						raw.Update();
						return raw.ended.has_value();
					}, 5.0f));

				// the answer says why
				REQUIRE(raw.messages.size() == 1);
				PacketReader reader(raw.messages[0]);
				reader.Read<NetworkMessageType>();
				CHECK(reader.Read<std::uint16_t>() == admissionAnswerPacketId);
				CHECK_FALSE(reader.Read<bool>());
				CHECK(reader.Read<DisconnectReason>() == DisconnectReason::Timeout);
				CHECK(session.admissions.empty());
				CHECK(session.serverRecord.count == 0);

				session.server->SetAdmissionHandler(nullptr);
				session.Connect();
				CHECK(session.Wait([&]() { return session.clientConnected == 1; }));
			});
	}

	TEST_CASE("Admission may take seconds, but not longer than the timeout")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				Session session(options);
				session.Keep();
				session.Connect();
				REQUIRE(session.Wait([&]() { return session.admissions.size() == 1; }));

				session.Simulate(options.GetTimeout() * 0.8f);
				CHECK(session.client->GetState() == NetworkClientState::Connecting);
				CHECK(session.admissions[0].CanAnswer());

				session.admissions[0].Accept();
				REQUIRE(session.Wait([&]() { return session.clientConnected == 1; }));

				session.client->Disconnect();
				REQUIRE(session.Wait([&]() { return session.server->GetConnections().empty(); }));

				session.Connect();
				REQUIRE(session.Wait([&]() { return session.admissions.size() == 2; }));
				const unsigned int ended = session.clientRecord.count;

				session.Simulate(options.GetTimeout() + 1.0f);
				REQUIRE(session.Wait([&]() { return session.clientRecord.count == ended + 1; }));
				CHECK(session.clientRecord.reason == DisconnectReason::Timeout);
				CHECK_FALSE(session.admissions[1].CanAnswer());
				CHECK(session.serverConnected == 1);
			});
	}

	TEST_CASE("Admission which a server never answers ends the connecting")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				const NetworkKeyPair keyPair = NetworkKeyPair::Generate();
				options.SetKeyPair(keyPair);
				options.SetServerKey(keyPair.GetPublicKey());
				options.SetTimeout(1.0f);
				options.SetHeartbeatInterval(0.1f);

				// does the handshake and sends heartbeats
				RawEndpoint server(options);
				server.transport->Listen(0);

				const auto client = NetworkClient::Create(options);
				DisconnectRecord record;
				record.Watch(*client);

				const auto start = std::chrono::steady_clock::now();
				client->Connect("127.0.0.1", server.transport->GetPort());

				REQUIRE(Pump({ client.get() }, [&]()
					{
						server.Update();
						return record.count == 1;
					}, 8.0f));

				// after twice the timeout, not because of silence
				CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(1900));
				CHECK(record.reason == DisconnectReason::Timeout);
				CHECK(record.text == "no answer to the admission");
				CHECK(client->GetState() == NetworkClientState::Disconnected);
				CHECK(server.messages.size() == 1);

				// it is told
				CHECK(Pump({ client.get() }, [&]()
					{
						server.Update();
						return server.ended.has_value();
					}));
			});
	}

	TEST_CASE("Admission of more waiting ones than there are places")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				options.SetMaxConnections(2);

				Session session(options);
				session.Connect();
				REQUIRE(session.Wait([&]() { return session.clientConnected == 1; }));
				session.Keep();

				std::vector<std::unique_ptr<NetworkClient>> clients;
				std::vector<DisconnectRecord> records(5);

				const auto update = [&]()
					{
						for (const auto& client : clients)
							client->Update(0.001f);
					};

				for (DisconnectRecord& record : records)
				{
					clients.push_back(CreateClient(*session.server, options));
					record.Watch(*clients.back());
					clients.back()->Connect("127.0.0.1", session.server->GetPort());
				}

				REQUIRE(session.Wait([&]() { update(); return session.admissions.size() == records.size(); }));
				CHECK(session.server->GetConnections().size() == 1);

				for (NetworkAdmission& admission : session.admissions)
					admission.Accept();

				const auto isFull = [](const DisconnectRecord& record) { return record.count == 1 && record.reason == DisconnectReason::ServerFull; };

				REQUIRE(session.Wait([&]() { update(); return std::count_if(records.begin(), records.end(), isFull) == 4; }));
				CHECK(session.server->GetConnections().size() == 2);
				CHECK(session.serverConnected == 2);

				// a full server does not ask anymore
				DisconnectRecord late;
				clients.push_back(CreateClient(*session.server, options));
				late.Watch(*clients.back());
				clients.back()->Connect("127.0.0.1", session.server->GetPort());

				REQUIRE(session.Wait([&]() { update(); return late.count == 1; }));
				CHECK(late.reason == DisconnectReason::ServerFull);
				CHECK(session.admissions.size() == records.size());
				CHECK(session.serverRecord.count == 0);
			});
	}

	TEST_CASE("Admission has a limit of waiting ones")
	{
		ForEachProtocol([](NetworkOptions options)
			{
				options.SetMaxConnections(1);

				Session session(options);
				session.Keep();

				// one place and 16 more to wait
				constexpr std::size_t count = 17;
				std::vector<std::unique_ptr<NetworkClient>> clients;

				const auto update = [&]()
					{
						for (const auto& client : clients)
							client->Update(0.001f);
					};

				for (std::size_t i = 0; i < count; i++)
				{
					clients.push_back(CreateClient(*session.server, options));
					clients.back()->Connect("127.0.0.1", session.server->GetPort());
				}

				REQUIRE(session.Wait([&]() { update(); return session.admissions.size() == count; }));

				// over UDP the refusal of the transport may only count once the client gives up
				NetworkOptions lateOptions = options;
				lateOptions.SetTimeout(2.0f);
				DisconnectRecord late;
				const auto lateClient = CreateClient(*session.server, lateOptions);
				late.Watch(*lateClient);
				lateClient->Connect("127.0.0.1", session.server->GetPort());

				// this one needs the real time, as it gives up after a while
				REQUIRE(Pump({ session.server.get(), session.client.get(), lateClient.get() }, [&]() { update(); return late.count == 1; }));
				CHECK((late.reason == DisconnectReason::ServerFull || late.reason == DisconnectReason::Timeout));
				CHECK(session.admissions.size() == count);
			});
	}

	TEST_CASE("Admission handlers may disconnect and replace themselves")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				Session session(options);

				for (const bool isAccepted : { false, true })
				{
					session.server->SetAdmissionHandler([&, isAccepted](NetworkAdmission admission)
						{
							if (isAccepted)
								admission.Accept();

							session.server->Disconnect(admission.GetConnection(), "go");
							CHECK_FALSE(admission.CanAnswer());
						});

					const unsigned int ended = session.clientRecord.count;
					session.Connect();
					REQUIRE(session.Wait([&]() { return session.clientRecord.count == ended + 1; }));
					CHECK(session.clientRecord.reason == DisconnectReason::RemoteRequest);
					CHECK(session.clientRecord.text == "go");
				}

				CHECK(session.serverConnected == 0);
				CHECK(session.serverRecord.count == 0);

				session.server->SetAdmissionHandler([&](NetworkAdmission admission)
					{
						session.server->SetAdmissionHandler([](NetworkAdmission next) { next.Refuse("second"); });
						admission.Accept();
					});

				session.Connect();
				REQUIRE(session.Wait([&]() { return session.clientConnected == 1; }));
				session.client->Disconnect();
				REQUIRE(session.Wait([&]() { return session.server->GetConnections().empty(); }));

				session.Connect();
				REQUIRE(session.Wait([&]() { return session.clientRecord.reason == DisconnectReason::Refused; }));
				CHECK(session.clientRecord.text == "second");
			});
	}

	TEST_CASE("Admission comes before what the server sends")
	{
		ForEachProtocol([](const NetworkOptions& options)
			{
				Session session(options);
				std::vector<std::string> events;

				session.server->SetConnectedHandler([&](ConnectionId connection)
					{
						session.server->Send(connection, GreetingPacket{ "welcome" });
					});
				session.client->SetConnectedHandler([&](ConnectionId) { events.push_back("connected"); });
				session.client->SetIndicationHandler<GreetingPacket>([&](ConnectionId, const GreetingPacket& packet) { events.push_back(packet.text); });

				session.Connect();
				REQUIRE(session.Wait([&]() { return events.size() == 2; }));
				CHECK(events == std::vector<std::string>{ "connected", "welcome" });
			});
	}

	TEST_CASE("Admission with loss and delay")
	{
		NetworkOptions options = GetOptions(NetworkProtocol::Udp);
		options.SetTimeout(20.0f);
		options.SetSimulation({ 0.2f, 0.1f, 0.05f, 0.03f, 7 });
		const std::vector<std::byte> credentials = MakeCredentials(NetworkOptions::maxCredentialsSize);
		options.SetCredentials(credentials);

		Session session(options);
		session.Keep();

		for (unsigned int i = 0; i < 5; i++)
		{
			session.Connect();
			REQUIRE(session.Wait([&]() { return session.admissions.size() == i + 1; }, 20.0f));
			CHECK(Equals(session.admissions[i].GetCredentials(), credentials));

			if (i % 2 == 0)
			{
				const unsigned int ended = session.clientRecord.count;
				session.admissions[i].Refuse("no");
				REQUIRE(session.Wait([&]() { return session.clientRecord.count == ended + 1; }, 20.0f));
				CHECK(session.clientRecord.reason == DisconnectReason::Refused);
				CHECK(session.clientRecord.text == "no");
			}
			else
			{
				session.admissions[i].Accept();
				REQUIRE(session.Wait([&]() { return session.client->GetState() == NetworkClientState::Connected; }, 20.0f));
				session.client->Disconnect();
				REQUIRE(session.Wait([&]() { return session.server->GetConnections().empty(); }, 30.0f));
			}
		}

		CHECK(session.clientConnected == 2);
		CHECK(session.serverConnected == 2);
	}

	TEST_CASE("Admission of joining peers by the host")
	{
		PeerNode host;
		host.peer->SetAdmissionHandler([](NetworkAdmission admission)
			{
				if (admission.GetCredentials().size() == 1)
					admission.Accept();
				else
					admission.Refuse("not you");
			});
		host.peer->HostSession();

		const auto join = [&](std::size_t credentialsSize)
			{
				NetworkOptions options;
				options.SetServerKey(host.peer->GetPublicKey());
				options.SetCredentials(MakeCredentials(credentialsSize));

				auto node = std::make_unique<PeerNode>(options);
				node->peer->JoinSession("127.0.0.1", host.peer->GetPort());
				return node;
			};

		const auto first = join(1);
		REQUIRE(Pump({ host.peer.get(), first->peer.get() }, [&]() { return first->connected == 1 && host.connected == 1; }));

		const auto refused = join(2);
		REQUIRE(Pump({ host.peer.get(), first->peer.get(), refused->peer.get() }, [&]() { return refused->record.count == 1; }));
		CHECK(refused->record.reason == DisconnectReason::Refused);
		CHECK(refused->record.text == "not you");
		CHECK(refused->peer->GetState() == NetworkPeerState::None);
		CHECK(refused->connected == 0);

		const auto second = join(1);
		REQUIRE(Pump({ host.peer.get(), first->peer.get(), second->peer.get() },
			[&]() { return host.connected == 2 && first->connected == 2 && second->connected == 2; }));

		CHECK(host.peer->GetConnections().size() == 2);
		CHECK(first->peer->GetConnections().size() == 2);
		CHECK(second->peer->GetConnections().size() == 2);
		CHECK(host.record.count == 0);
		CHECK(first->record.count == 0);
		CHECK(second->record.count == 0);
	}
}
