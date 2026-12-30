// entity replication between applications in one process, over loopback
#include "TestApplication.h"
#include "NetworkTestTools.h"

#include "Networking/NetworkEngineAccess.h"
#include "Networking/NetworkPeer.h"
#include "Physics/PhysicsBody.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Replication/EntityReplicator.h"
#include "Scene/Replication/ReplicationProtocol.h"
#include "Scene/Systems/PhysicsSystem.h"

#include <doctest/doctest.h>

#include <limits>

using namespace NetworkTestTools;
using DirectX::XMFLOAT3;

namespace
{
	constexpr float frameTime = 1.0f / 60.0f;

	// members are destroyed from the last one, so the replicator goes first
	struct Machine
	{
		Machine() = default;
		Machine(const Machine&) = delete;
		Machine& operator=(const Machine&) = delete;
		Machine(Machine&&) = delete;
		Machine& operator=(Machine&&) = delete;

		TestApplication app;
		std::unique_ptr<NetworkEndpoint> endpoint;
		std::unique_ptr<EntityReplicator> replicator;
		std::function<void()> move; // of owned entities, before they are sent
		std::vector<Entity> replicas;
		std::vector<std::byte> spawnData;
		DisconnectRecord disconnects;

		void Start(std::unique_ptr<NetworkEndpoint> endpoint_)
		{
			endpoint = std::move(endpoint_);
			disconnects.Watch(*endpoint);
			CreateReplicator();

			app.update = [this](float deltaTime)
				{
					endpoint->Update(deltaTime);

					if (move)
						move();

					if (replicator)
						replicator->Update(deltaTime);
				};
		}

		void CreateReplicator(const EntityReplicatorOptions& options = {})
		{
			replicator.reset();
			replicator = EntityReplicator::Create(app.scene, *endpoint, options);

			replicator->RegisterPrefab("plain", [this](Scene& scene, const NetworkSpawn& spawn)
				{
					spawnData.assign(spawn.data.begin(), spawn.data.end());
					replicas.push_back(scene.CreateEntity("replica"));
					return replicas.back();
				});

			for (const auto& [name, motionType] : { std::pair("kinematic", PhysicsMotionType::Kinematic), std::pair("dynamic", PhysicsMotionType::Dynamic) })
				replicator->RegisterPrefab(name, [this, motionType = motionType](Scene& scene, const NetworkSpawn&)
					{
						const Entity entity = scene.CreateEntity("replica");

						PhysicsBodyDescription description;
						description.shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 0.5f, 0.5f, 0.5f });
						description.motionType = motionType;
						scene.AddPhysicsBody(entity, *app.physics, description);

						replicas.push_back(entity);
						return entity;
					});
		}

		float GetX(Entity entity) { return app.GetTransform(entity).GetPosition().x; }
		void SetX(Entity entity, float x) { app.GetTransform(entity).SetPosition({ x, 0.0f, 0.0f }); }
		bool Has(std::size_t index) { return replicas.size() > index && app.scene.IsAlive(replicas[index]); }
	};

	using Machines = std::initializer_list<Machine*>;

	void Step(Machines machines)
	{
		for (Machine* pMachine : machines)
			pMachine->app.Step(frameTime);

		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}

	void Run(Machines machines, float seconds)
	{
		for (float time = 0.0f; time < seconds; time += frameTime)
			Step(machines);
	}

	template<typename TCondition>
	bool StepUntil(Machines machines, TCondition isDone, float deadline = 20.0f)
	{
		for (float time = 0.0f; time < deadline; time += frameTime)
		{
			if (isDone())
				return true;

			Step(machines);
		}

		return isDone();
	}

	NetworkSimulation GetBadNetwork()
	{
		NetworkSimulation simulation;
		simulation.loss = 0.2f;
		simulation.latency = 0.05f;
		simulation.jitter = 0.02f;
		simulation.seed = 7;
		return simulation;
	}

	struct Session
	{
		Machine server;
		Machine client;
		std::uint16_t port = 0;
		NetworkOptions options;

		Session(const Session&) = delete;
		Session& operator=(const Session&) = delete;
		Session(Session&&) = delete;
		Session& operator=(Session&&) = delete;

		explicit Session(NetworkProtocol protocol = NetworkProtocol::Udp, const NetworkSimulation& simulation = {})
			:
			options(GetOptions(protocol))
		{
			options.SetSimulation(simulation);

			std::unique_ptr<NetworkServer> pServer = NetworkServer::Create(options);
			port = pServer->GetPort();
			server.Start(std::move(pServer));
			Connect(client);
		}

		void Connect(Machine& machine)
		{
			std::unique_ptr<NetworkClient> pClient = NetworkClient::Create(options);
			NetworkClient& reference = *pClient;
			machine.Start(std::move(pClient));

			const std::size_t count = server.endpoint->GetConnections().size();
			reference.Connect("127.0.0.1", port);

			REQUIRE(StepUntil({ &server, &machine }, [&]() { return reference.GetState() == NetworkClientState::Connected && server.endpoint->GetConnections().size() == count + 1; }));
		}
	};

	// moves an entity along x and checks that the replica never steps back and ends exactly there
	void CheckMovement(Machine& owner, Machine& watcher, float maxStep)
	{
		const Entity entity = owner.app.CreateEntityAt("moving", { 0.0f, 0.0f, 0.0f });
		const std::size_t index = watcher.replicas.size();
		owner.replicator->Replicate(entity, "plain");
		REQUIRE(StepUntil({ &owner, &watcher }, [&]() { return watcher.Has(index); }));
		Run({ &owner, &watcher }, 0.5f);

		float x = 0.0f;
		owner.move = [&]()
			{
				x = (std::min)(x + 2.0f * frameTime, 2.0f);
				owner.SetX(entity, x);
			};

		const Entity replica = watcher.replicas[index];
		float last = 0.0f;
		float largestStep = 0.0f;
		float smallestStep = 0.0f;

		for (int frame = 0; frame < 240; frame++)
		{
			Step({ &owner, &watcher });

			const float step = watcher.GetX(replica) - last;
			last += step;
			largestStep = (std::max)(largestStep, step);
			smallestStep = (std::min)(smallestStep, step);
		}

		owner.move = {};

		CHECK(smallestStep > -0.0001f);
		CHECK(largestStep < maxStep);
		CHECK(last == 2.0f);
	}
}

TEST_SUITE("Replication")
{
	TEST_CASE("spawn carries data and transform, over UDP and TCP")
	{
		for (const NetworkProtocol protocol : { NetworkProtocol::Udp, NetworkProtocol::Tcp })
		{
			Session session(protocol);
			Machine& server = session.server;
			Machine& client = session.client;

			const Entity entity = server.app.CreateEntityAt("box", { 1.0f, 2.0f, 3.0f });
			server.app.GetTransform(entity).SetScale({ 2.0f, 2.0f, 2.0f });
			const std::array<std::byte, 3> data = { { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 } } };
			const NetworkEntityId id = server.replicator->Replicate(entity, "plain", data);

			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(0); }));

			const Entity replica = client.replicas[0];
			CHECK(client.app.GetTransform(replica).GetPosition().y == 2.0f);
			CHECK(client.app.GetTransform(replica).GetScale().z == 2.0f);
			CHECK(client.spawnData == std::vector<std::byte>(data.begin(), data.end()));
			CHECK(client.replicator->FindEntity(id) == replica);
			CHECK(client.replicator->GetId(replica) == id);
			CHECK_FALSE(client.replicator->IsOwned(replica));
			CHECK(server.replicator->IsOwned(entity));
			CHECK(server.replicator->FindEntity(id) == entity);

			CheckMovement(server, client, 0.15f);
		}
	}

	TEST_CASE("movement is smooth on a bad network")
	{
		Session session(NetworkProtocol::Udp, GetBadNetwork());
		CheckMovement(session.server, session.client, 0.6f);
	}

	TEST_CASE("resting entities cause no traffic beyond heartbeats")
	{
		Session session;
		Machine& server = session.server;

		for (int i = 0; i < 10; i++)
			server.replicator->Replicate(server.app.CreateEntityAt("box", { static_cast<float>(i), 0.0f, 0.0f }), "plain");

		Run({ &server, &session.client }, 1.0f);

		const ConnectionId connection = server.endpoint->GetConnections()[0];
		const std::uint64_t before = server.endpoint->GetStatistics(connection).bytesSent;
		Run({ &server, &session.client }, 3.0f);

		CHECK(server.endpoint->GetStatistics(connection).bytesSent - before < 600);
		CHECK(session.client.replicas.size() == 10);
	}

	TEST_CASE("late joiner, StopReplicating and destroy")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		const Entity first = server.app.CreateEntityAt("first", { 1.0f, 0.0f, 0.0f });
		const Entity second = server.app.CreateEntityAt("second", { 2.0f, 0.0f, 0.0f });
		server.replicator->Replicate(first, "plain");
		const NetworkEntityId secondId = server.replicator->Replicate(second, "plain");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(1); }));
		server.SetX(second, 4.0f);
		Run({ &server, &client }, 0.5f);

		Machine late;
		session.Connect(late);
		REQUIRE(StepUntil({ &server, &client, &late }, [&]() { return late.Has(1); }));
		CHECK(late.GetX(late.replicator->FindEntity(secondId)) == 4.0f);

		// destroyed by the application: only dropped there
		late.app.scene.DestroyEntity(late.replicas[0]);
		server.SetX(first, 1.5f);
		Run({ &server, &client, &late }, 0.3f);
		CHECK_FALSE(late.app.scene.IsAlive(late.replicas[0]));
		CHECK(client.GetX(client.replicas[0]) == 1.5f);

		server.replicator->StopReplicating(first);
		server.app.scene.DestroyEntity(second);

		REQUIRE(StepUntil({ &server, &client, &late }, [&]() { return !client.Has(0) && !client.Has(1) && !late.Has(1); }));
		CHECK(server.app.scene.IsAlive(first));
		CHECK(server.replicator->GetId(first).IsNull());
		CHECK(client.replicator->FindEntity(secondId).IsNull());
		CHECK(client.disconnects.count == 0);
		CHECK(late.disconnects.count == 0);
	}

	TEST_CASE("a lost server takes its replicas with it")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		server.replicator->Replicate(server.app.CreateEntityAt("box", {}), "plain");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(0); }));

		server.endpoint->Disconnect(server.endpoint->GetConnections()[0]);
		CHECK(StepUntil({ &server, &client }, [&]() { return !client.Has(0); }));
	}

	TEST_CASE("three peers own entities, ids mean the same everywhere")
	{
		for (const bool isBad : { false, true })
		{
			NetworkOptions options;

			if (isBad)
				options.SetSimulation(GetBadNetwork());

			std::array<Machine, 3> machines;
			std::array<NetworkPeer*, 3> peers = {};

			for (std::size_t i = 0; i < 3; i++)
			{
				std::unique_ptr<NetworkPeer> pPeer = NetworkPeer::Create(options);
				peers[i] = pPeer.get();
				machines[i].Start(std::move(pPeer));
			}

			const Machines all = { &machines[0], &machines[1], &machines[2] };

			peers[0]->HostSession();
			peers[1]->JoinSession("127.0.0.1", peers[0]->GetPort());
			peers[2]->JoinSession("127.0.0.1", peers[0]->GetPort());
			REQUIRE(StepUntil(all, [&]() { return std::all_of(peers.begin(), peers.end(), [](NetworkPeer* pPeer) { return pPeer->GetConnections().size() == 2; }); }));

			std::array<Entity, 3> entities;
			std::array<NetworkEntityId, 3> ids;

			for (std::size_t i = 0; i < 3; i++)
			{
				entities[i] = machines[i].app.CreateEntityAt("own", { static_cast<float>(i), 0.0f, 0.0f });
				ids[i] = machines[i].replicator->Replicate(entities[i], "plain");
			}

			REQUIRE(StepUntil(all, [&]() { return std::all_of(machines.begin(), machines.end(), [](Machine& machine) { return machine.Has(1); }); }));

			for (std::size_t i = 0; i < 3; i++)
				machines[i].SetX(entities[i], 1.0f + static_cast<float>(i));

			Run(all, 1.5f);

			for (Machine& machine : machines)
			{
				for (std::size_t i = 0; i < 3; i++)
				{
					const Entity entity = machine.replicator->FindEntity(ids[i]);
					REQUIRE_FALSE(entity.IsNull());
					CHECK(machine.GetX(entity) == 1.0f + static_cast<float>(i));
				}
			}

			CheckMovement(machines[2], machines[1], isBad ? 0.6f : 0.15f);

			peers[2]->LeaveSession();
			CHECK(StepUntil(all, [&]() { return machines[0].replicator->FindEntity(ids[2]).IsNull() && machines[1].replicator->FindEntity(ids[2]).IsNull(); }));
			CHECK(machines[2].replicator->FindEntity(ids[0]).IsNull());
		}
	}

	TEST_CASE("movement after a rest is not stretched, long jumps snap")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		const Entity entity = server.app.CreateEntityAt("box", {});
		server.replicator->Replicate(entity, "plain");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(0); }));
		Run({ &server, &client }, 2.0f);

		float x = 0.0f;
		server.move = [&]()
			{
				x = (std::min)(x + 2.0f * frameTime, 1.0f);
				server.SetX(entity, x);
			};

		float last = 0.0f;
		float largestStep = 0.0f;

		for (int frame = 0; frame < 90; frame++)
		{
			Step({ &server, &client });
			largestStep = (std::max)(largestStep, client.GetX(client.replicas[0]) - last);
			last = client.GetX(client.replicas[0]);
		}

		CHECK(largestStep < 0.15f);
		CHECK(last == 1.0f);

		server.move = {};
		server.SetX(entity, 100.0f);

		bool isBetween = false;

		for (int frame = 0; frame < 60; frame++)
		{
			Step({ &server, &client });
			const float position = client.GetX(client.replicas[0]);
			isBetween = isBetween || (position != 1.0f && position != 100.0f);
		}

		CHECK_FALSE(isBetween);
		CHECK(client.GetX(client.replicas[0]) == 100.0f);
	}

	TEST_CASE("a kinematic replica follows and queries see it")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		const Entity entity = server.app.CreateEntityAt("box", { 0.0f, 5.0f, 0.0f });
		server.replicator->Replicate(entity, "kinematic");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(0); }));
		Run({ &server, &client }, 0.2f);
		CHECK(client.app.physics->OverlapSphere({ 0.0f, 5.0f, 0.0f }, 0.1f).size() == 1);

		for (int i = 1; i <= 30; i++)
		{
			server.app.GetTransform(entity).SetPosition({ static_cast<float>(i) * 0.1f, 5.0f, 0.0f });
			Step({ &server, &client });
		}

		Run({ &server, &client }, 1.0f);
		CHECK(client.GetX(client.replicas[0]) == doctest::Approx(3.0f));
		CHECK(client.app.physics->OverlapSphere({ 3.0f, 5.0f, 0.0f }, 0.1f).size() == 1);
		CHECK(client.app.physics->OverlapSphere({ 0.0f, 5.0f, 0.0f }, 0.1f).empty());

		server.app.GetTransform(entity).SetPosition({ 50.0f, 5.0f, 0.0f });
		Run({ &server, &client }, 0.5f);
		CHECK(client.app.physics->OverlapSphere({ 50.0f, 5.0f, 0.0f }, 0.1f).size() == 1);
	}

	TEST_CASE("wrong use throws, replicas can't be dynamic")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		CHECK_THROWS(client.replicator->Replicate(client.app.CreateEntityAt("box", {}), "plain"));
		CHECK_THROWS(EntityReplicator::Create(server.app.scene, *server.endpoint));
		CHECK_THROWS(server.replicator->RegisterPrefab("plain", [](Scene&, const NetworkSpawn&) { return Entity{}; }));

		const Entity entity = server.app.CreateEntityAt("box", {});
		CHECK_THROWS(server.replicator->Replicate(entity, "unknown"));

		server.replicator->Replicate(entity, "dynamic");
		CHECK_THROWS(server.replicator->Replicate(entity, "plain"));

		CHECK_THROWS(Run({ &server, &client }, 1.0f));
		CHECK_NOTHROW(Run({ &server, &client }, 0.5f));
		CHECK_FALSE(client.Has(0));
	}

	TEST_CASE("unknown prefab is a protocol error")
	{
		Session session;
		Machine& server = session.server;

		server.replicator->RegisterPrefab("only on the server", [](Scene& scene, const NetworkSpawn&) { return scene.CreateEntity("replica"); });
		server.replicator->Replicate(server.app.CreateEntityAt("box", {}), "only on the server");

		REQUIRE(StepUntil({ &server, &session.client }, [&]() { return session.client.disconnects.count == 1; }));
		CHECK(session.client.disconnects.reason == DisconnectReason::ProtocolError);
	}

	TEST_CASE("a client which sends entity messages is disconnected")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		ReplicationProtocol::Despawn packet;
		packet.id = { client.endpoint->GetMachineId(), 1 };

		PacketWriter writer;
		packet.Write(writer);
		NetworkEngineAccess::Send(*client.endpoint, client.endpoint->GetConnections()[0], packet.packetId, writer.GetData(), NetworkDelivery::Reliable);

		REQUIRE(StepUntil({ &server, &client }, [&]() { return server.disconnects.count == 1; }));
		CHECK(server.disconnects.reason == DisconnectReason::ProtocolError);
	}

	TEST_CASE("malformed values are a protocol error")
	{
		const float notANumber = std::numeric_limits<float>::quiet_NaN();

		for (int variant = 0; variant < 9; variant++)
		{
			CAPTURE(variant);

			Session session;
			Machine& server = session.server;
			Machine& client = session.client;

			ReplicationProtocol::Spawn spawn;
			spawn.id = { serverMachineId, 1000 };
			spawn.prefab = 0x12345678;

			if (variant == 0)
				spawn.transform.position.x = notANumber;
			else if (variant == 1)
				spawn.transform.rotation = { 0.0f, 0.0f, 0.0f, 0.0f };
			else if (variant == 2)
				spawn.id.machine = MachineId{ 9 };
			else if (variant == 5)
				spawn.transform.position.z = -2e9f;
			else if (variant == 6)
				spawn.transform.scale.x = (std::numeric_limits<float>::max)();
			else if (variant == 7)
				spawn.time = 1e300;

			PacketWriter writer;
			std::uint16_t packetId = spawn.packetId;

			if (variant < 3 || (variant >= 5 && variant <= 7))
				spawn.Write(writer);
			else
			{
				ReplicationProtocol::States states;
				states.machine = variant == 4 ? MachineId{ 9 } : serverMachineId;
				states.states.push_back({ 1, 1, false, false, {} });

				if (variant == 3)
					states.states[0].transform.position.y = std::numeric_limits<float>::infinity();
				else if (variant == 8)
					states.time = -1e10;

				packetId = states.packetId;
				states.Write(writer);
			}

			NetworkEngineAccess::Send(*server.endpoint, server.endpoint->GetConnections()[0], packetId, writer.GetData(), NetworkDelivery::Reliable);

			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.disconnects.count == 1; }));
			CHECK(client.disconnects.reason == DisconnectReason::ProtocolError);
		}
	}

	TEST_CASE("a prefab can refuse a spawn")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		server.replicator->RegisterPrefab("refused", [](Scene& scene, const NetworkSpawn&) { return scene.CreateEntity("replica"); });
		client.replicator->RegisterPrefab("refused", [](Scene&, const NetworkSpawn&) { return Entity{}; });
		server.replicator->Replicate(server.app.CreateEntityAt("box", {}), "refused");

		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.disconnects.count == 1; }));
		CHECK(client.disconnects.reason == DisconnectReason::ProtocolError);
		CHECK(client.disconnects.text == "the application refused a spawn");
	}

	TEST_CASE("limits of the receiver and a spawn id used twice")
	{
		for (int variant = 0; variant < 3; variant++)
		{
			CAPTURE(variant);

			Session session;
			Machine& server = session.server;
			Machine& client = session.client;

			EntityReplicatorOptions options;
			options.SetMaxRemoteEntities(2);
			options.SetMaxSpawnDataSize(4);
			client.CreateReplicator(options);

			const std::array<std::byte, 8> data = {};
			const NetworkEntityId id = server.replicator->Replicate(server.app.CreateEntityAt("box", {}), "plain",
				std::span<const std::byte>(data).first(variant == 1 ? 8 : 4));

			if (variant != 1)
			{
				server.replicator->Replicate(server.app.CreateEntityAt("box", {}), "plain");
				REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(1); }));
			}

			if (variant == 0)
				server.replicator->Replicate(server.app.CreateEntityAt("box", {}), "plain");
			else if (variant == 2)
			{
				ReplicationProtocol::Spawn spawn;
				spawn.id = id;

				PacketWriter writer;
				spawn.Write(writer);
				NetworkEngineAccess::Send(*server.endpoint, server.endpoint->GetConnections()[0], spawn.packetId, writer.GetData(), NetworkDelivery::Reliable);
			}

			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.disconnects.count == 1; }));
			CHECK(client.disconnects.reason == DisconnectReason::ProtocolError);

			const char* const texts[] = { "received too many entities", "received too much spawn data", "received a spawn id twice" };
			CHECK(client.disconnects.text == texts[variant]);
		}
	}

	TEST_CASE("values which others would refuse can't be replicated")
	{
		Session session;
		Machine& server = session.server;

		CHECK_THROWS(server.replicator->Replicate(server.app.CreateEntityAt("far", { 2e9f, 0.0f, 0.0f }), "plain"));
	}

	TEST_CASE("replicas are interpolated after the owner replaced its replicator")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		// the clock of the first replicator has to be well ahead of the one of the second
		CheckMovement(server, client, 0.06f);
		Run({ &server, &client }, 3.0f);

		server.CreateReplicator();
		CheckMovement(server, client, 0.06f);
		CHECK(client.disconnects.count == 0);
	}

	TEST_CASE("the replicator can go before the endpoint")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		const Entity entity = server.app.CreateEntityAt("box", {});
		server.replicator->Replicate(entity, "plain");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(0); }));

		server.replicator.reset();
		CHECK(StepUntil({ &server, &client }, [&]() { return !client.Has(0); }));
		CHECK(server.app.scene.IsAlive(entity));

		client.replicator.reset();
		CHECK_NOTHROW(Run({ &server, &client }, 0.3f));
		CHECK(server.disconnects.count == 0);
		CHECK(client.disconnects.count == 0);
	}
}
