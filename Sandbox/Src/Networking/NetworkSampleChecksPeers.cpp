#include "NetworkSampleCheckTools.h"

#include "Ecs/Registry.h"

namespace
{
	using Kind = NetworkSampleObjectKind;
	using State = NetworkSampleRequestState;

	std::size_t CountOwnedPlayers(NetworkSampleCheckMachine& machine)
	{
		std::size_t count = 0;

		for (const Entity entity : machine.GetSession().GetObjects(Kind::Player))
			if (!machine.GetRegistry().Get<NetworkSampleObject>(entity).isReplica)
				count++;

		return count;
	}

	void CheckMesh(NetworkSampleCheck& check)
	{
		NetworkSampleSessionOptions options;
		options.name = "host";
		options.motd = "peers";
		NetworkSampleCheckMachine& host = check.AddHost(options);
		options.name = "one";
		NetworkSampleCheckMachine& one = check.AddPeer(host, options);
		options.name = "two";
		NetworkSampleCheckMachine& two = check.AddPeer(host, options);

		NetworkSampleCheckMachine* machines[] = { &host, &one, &two };

		check.Wait("everyone is connected to everyone", [&]
			{
				return std::all_of(std::begin(machines), std::end(machines), [](auto* pMachine)
					{
						return pMachine->GetSession().GetConnections().size() == 2 && pMachine->GetSession().GetPlayers().size() == 3;
					});
			});

		for (NetworkSampleCheckMachine* pMachine : machines)
			check.Require(CountOwnedPlayers(*pMachine) == 1, "every machine has to own exactly its player");

		check.Wait("the message of the day arrived", [&] { return one.GetSession().GetMotd() == "peers" && two.GetSession().GetMotd() == "peers"; });

		one.GetSession().SendChat("hi peers");
		check.Wait("everyone got the message", [&]
			{
				return host.GetSession().GetChat().size() == 1 && two.GetSession().GetChat().size() == 1;
			});
		check.Run(0.3f);
		check.Require(one.GetSession().GetChat().size() == 1 && two.GetSession().GetChat().front().name == "one", "wrong chat");

		check.Require(check.WaitRequest(two, two.GetSession().SendEcho(two.GetSession().GetPlayers()[1].connection)).state == State::Confirmed,
			"no echo between two peers which did not host");

		// a prop of one, pushed by two, is moved by its owner
		const DirectX::XMFLOAT3 player = two.GetPosition(two.GetSession().GetLocalPlayer());
		NetworkSampleSpawnDescription description;
		description.position = { player.x, 0.41f, player.z + 3.0f };
		const NetworkSampleRequestInfo spawn = check.WaitRequest(one, one.GetSession().Spawn(description));
		check.Require(spawn.state == State::Confirmed, "a peer can't spawn");
		check.Wait("the prop is everywhere", [&]
			{
				return !host.GetSession().FindEntity(spawn.entity).IsNull() && !two.GetSession().FindEntity(spawn.entity).IsNull();
			});
		check.Run(1.0f);

		const Entity onOwner = one.GetSession().FindEntity(spawn.entity);
		DirectX::XMFLOAT3 before = one.GetPosition(onOwner);
		const DirectX::XMFLOAT3 origin = two.GetPosition(two.GetSession().GetLocalPlayer());

		const NetworkSampleRequestInfo push = check.WaitRequest(two,
			two.GetSession().Push({ before.x - origin.x, before.y - (origin.y + 0.5f), before.z - origin.z }));
		check.Require(push.state == State::Confirmed && push.entity == spawn.entity, "the push of a peer did not hit: " + push.text);
		check.Wait("the owner moved its prop", [&] { return std::abs(one.GetPosition(onOwner).z - before.z) > 0.5f; });

		// two shoots at a tall prop of one
		const Entity pushed = two.GetSession().FindEntity(spawn.entity);
		check.Require(!pushed.IsNull(), "the prop is gone");
		description.shape = PrimitiveType::Box;
		description.size = { 0.5f, 1.0f, 0.3f };
		description.position = { origin.x, 1.01f, origin.z - 4.0f };
		const NetworkSampleRequestInfo target = check.WaitRequest(one, one.GetSession().Spawn(description));
		check.Wait("the target is everywhere", [&] { return !two.GetSession().FindEntity(target.entity).IsNull(); });
		check.Run(1.0f);
		before = one.GetPosition(one.GetSession().FindEntity(target.entity));

		two.GetSession().SetInput({ 0.0f, 0.0f, 3.14159265f, NetworkSampleButtons::Shoot });
		check.Wait("two fired", [&] { return two.GetSession().GetCounters().shots == 1; });
		two.GetSession().SetInput({});
		check.Wait("two hit the replica", [&] { return two.GetSession().GetCounters().hits == 1; });
		check.Wait("the owner moved the target", [&] { return std::abs(one.GetPosition(one.GetSession().FindEntity(target.entity)).z - before.z) > 0.05f; });
		check.Wait("the score arrived at the others", [&]
			{
				const std::vector<NetworkSamplePlayerInfo> players = host.GetSession().GetPlayers();

				return players.size() == 3 && players[2].score + players[1].score == 1;
			});

		two.GetSession().Stop();
		check.Wait("the player of the one who left is gone", [&]
			{
				return host.GetSession().GetPlayers().size() == 2 && one.GetSession().GetPlayers().size() == 2
					&& host.GetSession().GetConnections().size() == 1 && one.GetSession().GetConnections().size() == 1;
			});
		check.Require(two.GetSession().GetPlayers().empty() && two.GetSession().GetObjects(Kind::Prop).empty(), "the one who left keeps entities");
	}

	void CheckIntroducer(NetworkSampleCheck& check)
	{
		NetworkSampleSessionOptions options;
		options.role = NetworkSampleRole::Introducer;
		NetworkSampleCheckMachine& introducer = check.AddHost(options);

		options = {};
		NetworkSampleCheckMachine& one = check.AddPeer(introducer, options);
		NetworkSampleCheckMachine& two = check.AddPeer(introducer, options);

		check.Wait("the peers know each other", [&]
			{
				return one.GetSession().GetPlayers().size() == 2 && two.GetSession().GetPlayers().size() == 2
					&& one.GetSession().GetConnections().size() == 2 && two.GetSession().GetConnections().size() == 2;
			});
		check.Require(introducer.GetSession().GetLocalPlayer().IsNull(), "the introducer has a player");
		check.Require(introducer.GetSession().GetObjects(Kind::Lift).empty(), "the introducer owns a lift");
		check.Require(CountOwnedPlayers(introducer) == 0, "the introducer owns players");
		check.Require(check.WaitRequest(one, one.GetSession().SendEcho()).state == State::Confirmed, "no echo from the introducer");
	}

	void CheckUnreachable(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& host = check.AddHost();

		NetworkSimulation simulation;
		simulation.loseHolePunching = true;

		NetworkSampleSessionOptions options;
		options.network.SetSimulation(simulation);
		options.network.SetTimeout(3.0f);

		NetworkSampleCheckMachine& one = check.AddPeer(host, options);
		NetworkSampleCheckMachine& two = check.AddPeer(host, options);

		check.Wait("the pair without a path is reported", [&]
			{
				return one.GetSession().GetLastDisconnectReason() == DisconnectReason::Unreachable
					&& two.GetSession().GetLastDisconnectReason() == DisconnectReason::Unreachable;
			}, 20.0f);
		check.Require(one.GetSession().IsReady() && two.GetSession().IsReady(), "both have to stay in the session");
		check.Require(one.GetSession().GetConnections().size() == 1 && two.GetSession().GetConnections().size() == 1, "wrong connections");
		check.Require(host.GetSession().GetConnections().size() == 2, "the host lost a member");
	}
}

void AddNetworkSamplePeerChecks(std::vector<NetworkSampleCheckCase>& checks)
{
	checks.insert(checks.end(), {
		{ "peer to peer mesh", &CheckMesh },
		{ "peer to peer with an introducer", &CheckIntroducer },
		{ "peer to peer unreachable pair", &CheckUnreachable } });
}
