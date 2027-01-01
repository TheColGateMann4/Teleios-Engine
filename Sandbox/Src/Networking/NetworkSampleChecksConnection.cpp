#include "NetworkSampleCheckTools.h"

#include "Ecs/Registry.h"

namespace
{
	using State = NetworkSampleRequestState;

	NetworkSampleSessionOptions WithProtocol(NetworkProtocol protocol)
	{
		NetworkSampleSessionOptions options;
		options.network.SetProtocol(protocol);

		return options;
	}

	// a port which was free a moment ago
	std::uint16_t GetUnusedPort(NetworkProtocol protocol)
	{
		NetworkOptions options;
		options.SetProtocol(protocol);

		return NetworkServer::Create(options)->GetPort();
	}

	void CheckConnect(NetworkSampleCheck& check, NetworkProtocol protocol)
	{
		NetworkSampleSessionOptions serverOptions = WithProtocol(protocol);
		serverOptions.motd = "message of the day";

		NetworkSampleCheckMachine& server = check.AddServer(serverOptions);
		NetworkSampleSessionOptions options = WithProtocol(protocol);
		options.name = "first";
		NetworkSampleCheckMachine& first = check.AddClient(server, options);
		options.name = "second";
		NetworkSampleCheckMachine& second = check.AddClient(server, options);

		check.Require(server.GetSession().GetMachineId() == serverMachineId, "the server is not machine 1");
		check.Require(first.GetSession().GetMachineId() != second.GetSession().GetMachineId()
			&& first.GetSession().GetMachineId().value > 1 && second.GetSession().GetMachineId().value > 1, "bad machine ids of clients");
		check.Require(first.GetSession().GetMotd() == "message of the day", "the message of the day did not arrive");

		check.Wait("everyone sees two players", [&]
			{
				return server.GetSession().GetPlayers().size() == 2 && first.GetSession().GetPlayers().size() == 2
					&& second.GetSession().GetPlayers().size() == 2;
			});
		check.Require(second.GetSession().GetPlayers()[0].name == "first", "the name of a player is wrong on another client");

		const std::vector<NetworkSamplePlayerInfo> players = server.GetSession().GetPlayers();
		check.Require(players[0].name == "first" && static_cast<bool>(players[0].connection), "the server does not know the connection of a player");

		server.GetSession().Disconnect(players[0].connection, "kicked");
		check.Wait("the kicked client heard it", [&] { return first.GetSession().GetLastDisconnectReason().has_value(); });
		check.Require(first.GetSession().GetLastDisconnectReason() == DisconnectReason::RemoteRequest
			&& first.GetSession().GetLastDisconnectText() == "kicked", "wrong reason or text of a disconnect by the server");
		check.Wait("the player of the kicked client is gone", [&] { return server.GetSession().GetPlayers().size() == 1; });

		second.GetSession().Disconnect(second.GetSession().GetConnections().front().connection, "bye");
		check.Wait("the server removed the player of the one who left", [&] { return server.GetSession().GetPlayers().empty(); });
		check.Require(second.GetSession().GetLastDisconnectReason() == DisconnectReason::LocalRequest, "wrong reason of an own disconnect");
		check.Require(server.GetSession().GetLastDisconnectText() == "bye", "the text of a disconnect did not reach the server");
		check.Wait("the client removed its replicas", [&] { return second.GetSession().GetPlayers().empty(); });
	}

	void CheckConnectUdp(NetworkSampleCheck& check) { CheckConnect(check, NetworkProtocol::Udp); }
	void CheckConnectTcp(NetworkSampleCheck& check) { CheckConnect(check, NetworkProtocol::Tcp); }

	void CheckWrongVersion(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddMachine();

		NetworkSampleSessionOptions options;
		options.role = NetworkSampleRole::Client;
		options.port = server.GetSession().GetPort();
		options.network.SetServerKey(*server.GetSession().GetPublicKey());
		options.version = networkSampleVersion + 1;
		check.Require(client.GetSession().Start(options), "the client did not start");

		check.Wait("the client is refused", [&] { return client.GetSession().GetLastDisconnectReason().has_value(); });
		check.Require(client.GetSession().GetLastDisconnectReason() == DisconnectReason::VersionMismatch, "the reason is not a version mismatch");
		check.Require(server.GetSession().GetPlayers().empty(), "the server has a player for it");
	}

	void CheckServerFull(NetworkSampleCheck& check)
	{
		NetworkSampleSessionOptions serverOptions;
		serverOptions.network.SetMaxConnections(1);

		NetworkSampleCheckMachine& server = check.AddServer(serverOptions);
		check.AddClient(server);
		NetworkSampleCheckMachine& late = check.AddMachine();

		NetworkSampleSessionOptions options;
		options.role = NetworkSampleRole::Client;
		options.port = server.GetSession().GetPort();
		options.network.SetServerKey(*server.GetSession().GetPublicKey());
		check.Require(late.GetSession().Start(options), "the client did not start");

		check.Wait("the second client is refused", [&] { return late.GetSession().GetLastDisconnectReason().has_value(); });
		check.Require(late.GetSession().GetLastDisconnectReason() == DisconnectReason::ServerFull, "the reason is not a full server");
		check.Require(server.GetSession().GetPlayers().size() == 1, "the first player should stay");
	}

	void CheckPassword(NetworkSampleCheck& check, NetworkProtocol protocol)
	{
		NetworkSampleSessionOptions serverOptions = WithProtocol(protocol);
		serverOptions.password = "right";

		NetworkSampleCheckMachine& server = check.AddServer(serverOptions);
		NetworkSampleCheckMachine& wrong = check.AddMachine();

		NetworkSampleSessionOptions options = WithProtocol(protocol);
		options.role = NetworkSampleRole::Client;
		options.port = server.GetSession().GetPort();
		options.network.SetServerKey(*server.GetSession().GetPublicKey());
		options.password = "wrong";
		check.Require(wrong.GetSession().Start(options), "the client did not start");

		check.Wait("the wrong password is refused", [&] { return wrong.GetSession().GetLastDisconnectReason().has_value(); });
		check.Require(wrong.GetSession().GetLastDisconnectReason() == DisconnectReason::Refused
			&& wrong.GetSession().GetLastDisconnectText() == "wrong password", "wrong reason or text of a refusal");
		check.Require(server.GetSession().GetPlayers().empty() && server.GetSession().GetConnections().empty(), "the server knows who it refused");

		options = WithProtocol(protocol);
		options.password = "right";
		check.AddClient(server, options);
		check.Require(server.GetSession().GetPlayers().size() == 1, "the right password did not get in");
	}

	void CheckPasswordUdp(NetworkSampleCheck& check) { CheckPassword(check, NetworkProtocol::Udp); }
	void CheckPasswordTcp(NetworkSampleCheck& check) { CheckPassword(check, NetworkProtocol::Tcp); }

	void CheckRefused(NetworkSampleCheck& check, NetworkProtocol protocol)
	{
		NetworkSampleCheckMachine& client = check.AddMachine();

		NetworkSampleSessionOptions options = WithProtocol(protocol);
		options.role = NetworkSampleRole::Client;
		options.port = GetUnusedPort(protocol);
		// Windows gives a refused TCP connection up only after about 2 seconds of retries
		options.network.SetTimeout(protocol == NetworkProtocol::Tcp ? 8.0f : 1.0f);
		check.Require(client.GetSession().Start(options), "the client did not start");

		check.Wait("the connection fails", [&] { return client.GetSession().GetLastDisconnectReason().has_value(); }, 12.0f);

		const DisconnectReason reason = *client.GetSession().GetLastDisconnectReason();

		// over UDP nothing may answer at all
		check.Require(reason == DisconnectReason::ConnectionFailed || (protocol == NetworkProtocol::Udp && reason == DisconnectReason::Timeout),
			std::string("unexpected reason: ") + GetDisconnectReasonName(reason));
		check.Require(!client.GetSession().IsReady() && client.GetSession().IsRunning(), "wrong state after a refused connection");
	}

	void CheckRefusedUdp(NetworkSampleCheck& check) { CheckRefused(check, NetworkProtocol::Udp); }
	void CheckRefusedTcp(NetworkSampleCheck& check) { CheckRefused(check, NetworkProtocol::Tcp); }

	void CheckPortInUse(NetworkSampleCheck& check)
	{
		for (const NetworkProtocol protocol : { NetworkProtocol::Udp, NetworkProtocol::Tcp })
		{
			NetworkSampleCheckMachine& server = check.AddServer(WithProtocol(protocol));
			NetworkSampleCheckMachine& other = check.AddMachine();
			other.expectsErrors = true;

			NetworkSampleSessionOptions options = WithProtocol(protocol);
			options.role = NetworkSampleRole::Server;
			options.port = server.GetSession().GetPort();

			check.Require(!other.GetSession().Start(options), "a second server started on a used port");
			check.Require(!other.GetSession().IsRunning() && !other.GetSession().GetLastError().empty(), "the failed start is not reported");
			check.Require(other.GetSession().GetCounters().errors == 1, "the failed start is not counted");

			check.AddClient(server, WithProtocol(protocol));
			server.GetSession().Stop();

			options.port = 0;
			check.Require(other.GetSession().Start(options), "the machine can't start after a failed start");
			other.GetSession().Stop();
		}
	}

	void CheckReconnect(NetworkSampleCheck& check)
	{
		for (const NetworkProtocol protocol : { NetworkProtocol::Udp, NetworkProtocol::Tcp })
		{
			NetworkSampleCheckMachine& server = check.AddServer(WithProtocol(protocol));
			NetworkSampleCheckMachine& client = check.AddClient(server, WithProtocol(protocol));

			const MachineId firstId = client.GetSession().GetMachineId();

			server.GetSession().Disconnect(server.GetSession().GetConnections().front().connection, "try again");
			check.Wait("the client lost its connection", [&] { return !client.GetSession().IsReady() && client.GetSession().GetLastDisconnectReason().has_value(); });
			check.Wait("the replicas are gone", [&] { return client.GetSession().GetPlayers().empty() && server.GetSession().GetPlayers().empty(); });

			check.Require(client.GetSession().Reconnect(), "reconnect was refused");
			check.Wait("the client joined again", [&]
				{
					return client.GetSession().IsReady() && !client.GetSession().GetLocalPlayer().IsNull() && server.GetSession().GetPlayers().size() == 1;
				});
			check.Require(client.GetSession().GetMachineId() != MachineId{}, "no machine id after reconnecting");
			check.Require(static_cast<bool>(firstId), "no machine id before");

			// a whole restart of the session
			const NetworkSampleSessionOptions options = client.GetSession().GetOptions();
			client.GetSession().Stop();
			check.Require(client.GetSession().Start(options), "the client did not start again");
			check.Wait("the client joined after a restart", [&] { return client.GetSession().IsReady() && server.GetSession().GetPlayers().size() == 1; });

			client.GetSession().Stop();
			server.GetSession().Stop();
		}
	}

	std::size_t CountChat(NetworkSampleCheckMachine& machine, const std::string& text)
	{
		const auto& chat = machine.GetSession().GetChat();

		return static_cast<std::size_t>(std::count_if(chat.begin(), chat.end(), [&](const auto& line) { return line.text == text; }));
	}

	void CheckChat(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleSessionOptions options;
		options.name = "alice";
		NetworkSampleCheckMachine& alice = check.AddClient(server, options);
		options.name = "bob";
		NetworkSampleCheckMachine& bob = check.AddClient(server, options);
		options.name = "carol";
		NetworkSampleCheckMachine& carol = check.AddClient(server, options);

		check.Wait("everyone sees three players", [&] { return carol.GetSession().GetPlayers().size() == 3; });
		check.Require(alice.GetSession().SendChat("hello"), "chat was not sent");
		check.Require(!alice.GetSession().SendChat(""), "empty chat was sent");
		check.Require(!alice.GetSession().SendChat(std::string(maxSampleChatLength + 1, 'x')), "too long chat was sent");

		check.Wait("everyone got the message", [&]
			{
				return CountChat(server, "hello") == 1 && CountChat(bob, "hello") == 1 && CountChat(carol, "hello") == 1;
			});
		check.Run(0.5f);
		check.Require(CountChat(alice, "hello") == 1, "the sender got its own message back");
		check.Require(carol.GetSession().GetChat().back().name == "alice", "the message has the wrong name");
		check.Require(carol.GetSession().GetChat().back().sender == alice.GetSession().GetMachineId(), "the message has the wrong machine");

		check.Require(server.GetSession().SendChat("from the server"), "the server can't chat");
		check.Wait("everyone got the message of the server", [&]
			{
				return CountChat(alice, "from the server") == 1 && CountChat(bob, "from the server") == 1 && CountChat(carol, "from the server") == 1;
			});
	}

	void CheckBlob(NetworkSampleCheck& check)
	{
		for (const NetworkProtocol protocol : { NetworkProtocol::Udp, NetworkProtocol::Tcp })
		{
			NetworkSampleCheckMachine& server = check.AddServer(WithProtocol(protocol));
			NetworkSampleCheckMachine& client = check.AddClient(server, WithProtocol(protocol));

			check.Require(client.GetSession().SendBlob(maxSampleBlobSize), "a blob of 1 MiB was not sent");
			check.Wait("the receipt of the client's blob arrived", [&] { return client.GetSession().GetCounters().blobReceipts == 1; }, 20.0f);
			check.Require(server.GetSession().GetCounters().blobsReceived == 1 && server.GetSession().GetCounters().damagedBlobs == 0, "the server got a bad blob");

			check.Require(server.GetSession().SendBlob(200000), "the server blob was not sent");
			check.Wait("the receipt of the server's blob arrived", [&] { return server.GetSession().GetCounters().blobReceipts == 1; }, 20.0f);
			check.Require(client.GetSession().GetCounters().damagedBlobs == 0, "the client got a bad blob");

			client.GetSession().Stop();
			server.GetSession().Stop();
		}
	}

	void CheckOversized(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);

		check.Require(!client.GetSession().SendBlob(maxSampleMessageSize + 1), "a too large message did not throw");
		check.Require(client.GetSession().GetLastError().size() > 0, "no error text");
		check.Require(!client.GetSession().SendBlob(100000, NetworkDelivery::Unreliable), "a too large unreliable message did not throw");
		check.Require(client.GetSession().SendBlob(500, NetworkDelivery::Unreliable), "a small unreliable message was refused");

		check.Wait("the small blob arrived", [&] { return client.GetSession().GetCounters().blobReceipts == 1; });
		check.Require(client.GetSession().IsReady() && server.GetSession().GetPlayers().size() == 1, "the connection did not survive");
		check.Require(check.WaitRequest(client, client.GetSession().SendEcho()).state == State::Confirmed, "no echo afterwards");
	}

	void CheckRequests(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);
		NetworkSampleSession& session = client.GetSession();

		check.Require(check.WaitRequest(client, session.SendEcho()).state == State::Confirmed, "echo was not confirmed");

		NetworkSampleSpawnDescription bad;
		bad.size = { 100.0f, 0.5f, 0.5f };
		const NetworkSampleRequestInfo rejected = check.WaitRequest(client, session.Spawn(bad));
		check.Require(rejected.state == State::Rejected && rejected.code == NetworkSampleRejection::BadRequest && !rejected.text.empty(),
			"a bad size was not rejected with its code");

		check.Require(check.WaitRequest(client, session.Teleport({ 5.0f, 1.5f, -5.0f })).state == State::Confirmed, "teleport was not confirmed");

		const NetworkSampleRequestInfo slow = check.WaitRequest(client, session.SendSlow(0.5f, 5.0f));
		check.Require(slow.state == State::Confirmed && slow.duration >= 0.45f, "a slow answer was wrong or too fast");

		const NetworkSampleRequestInfo timedOut = check.WaitRequest(client, session.SendSlow(5.0f, 0.3f));
		check.Require(timedOut.state == State::TimedOut, "no timeout");

		const NetworkSampleRequestInfo unanswered = check.WaitRequest(client, session.SendUnanswered());
		check.Require(unanswered.state == State::Rejected && unanswered.code == NetworkRejection::NotAnswered, "a dropped responder did not reject");

		const NetworkSampleRequestInfo unhandled = check.WaitRequest(client, session.SendUnhandled());
		check.Require(unhandled.state == State::Rejected && unhandled.code == NetworkRejection::NoHandler, "no rejection without a handler");

		// the server can ask too
		check.Require(check.WaitRequest(server, server.GetSession().SendEcho()).state == State::Confirmed, "the client did not echo");

		const std::uint32_t lost = session.SendSlow(20.0f, 30.0f);
		check.Run(0.3f);
		server.GetSession().Stop();
		check.Require(check.WaitRequest(client, lost).state == State::ConnectionLost, "a lost connection did not end the request");
	}

	// calls stop and start from inside of an update
	class RestartingVisuals : public NetworkSampleVisuals
	{
	public:
		virtual void OnChat(MachineId, const std::string&, const std::string& text) override
		{
			if (pSession == nullptr)
				return;

			if (text == "stop")
				pSession->Stop();
			else if (text == "restart")
				pSession->Start(pSession->GetOptions());
		}

		NetworkSampleSession* pSession = nullptr;
	};

	void CheckStopInHandler(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		RestartingVisuals visuals;
		NetworkSampleCheckMachine& client = check.AddClient(server, {}, &visuals);
		visuals.pSession = &client.GetSession();

		server.GetSession().SendChat("restart");
		check.Wait("the client restarted from a handler", [&] { return client.GetSession().GetChat().size() == 1 && !client.GetSession().IsReady(); });
		check.Wait("the client is back", [&] { return client.GetSession().IsReady() && server.GetSession().GetPlayers().size() == 1; });

		server.GetSession().SendChat("stop");
		check.Wait("the client stopped from a handler", [&] { return !client.GetSession().IsRunning(); });
		check.Wait("the server removed its player", [&] { return server.GetSession().GetPlayers().empty(); });
		visuals.pSession = nullptr;
	}
}

void AddNetworkSampleConnectionChecks(std::vector<NetworkSampleCheckCase>& checks)
{
	checks.insert(checks.end(), {
		{ "udp connect, join and disconnect", &CheckConnectUdp },
		{ "tcp connect, join and disconnect", &CheckConnectTcp },
		{ "wrong version", &CheckWrongVersion },
		{ "server full", &CheckServerFull },
		{ "udp admission by password", &CheckPasswordUdp },
		{ "tcp admission by password", &CheckPasswordTcp },
		{ "udp connection refused", &CheckRefusedUdp },
		{ "tcp connection refused", &CheckRefusedTcp },
		{ "port in use", &CheckPortInUse },
		{ "reconnect after a disconnect", &CheckReconnect },
		{ "chat relay", &CheckChat },
		{ "blob checksum", &CheckBlob },
		{ "oversized messages throw", &CheckOversized },
		{ "requests", &CheckRequests },
		{ "start and stop from a handler", &CheckStopInHandler } });
}
