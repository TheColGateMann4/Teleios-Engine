// entity replication between applications in one process, over loopback
#include "TestApplication.h"
#include "NetworkTestTools.h"

#include "Networking/NetworkEngineAccess.h"
#include "Ecs/Registry.h"
#include "Networking/NetworkPeer.h"
#include "Physics/PhysicsBody.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Replication/EntityRelevance.h"
#include "Scene/Replication/EntityReplicator.h"
#include "Scene/Replication/ReplicationProtocol.h"
#include "Scene/Systems/PhysicsSystem.h"
#include "Scene/Systems/TransformSystem.h"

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
		std::vector<NetworkEntityId> spawnParents;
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
					spawnParents.push_back(spawn.parent);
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

	EntityReplicatorOptions GetNearOptions()
	{
		EntityReplicatorOptions options;
		options.SetVisibleDistance(10.0f);
		options.SetLeaveMargin(2.0f);
		options.SetRelevanceInterval(0.05f);
		return options;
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
			options.SetServerKey(pServer->GetPublicKey());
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
	Entity GetParent(Machine& machine, Entity entity)
	{
		return machine.app.scene.GetRegistry().Get<HierarchyComponent>(entity).parent;
	}

	float GetWorldX(Machine& machine, Entity entity)
	{
		return DirectX::XMVectorGetX(TransformSystem::CalculateWorldMatrix(machine.app.scene.GetRegistry(), entity).r[3]);
	}

	// the replica has the same parent and local position as the owned entity
	bool IsSameInTree(Machine& owner, Machine& watcher, Entity entity)
	{
		const Entity replica = watcher.replicator->FindEntity(owner.replicator->GetId(entity));

		if (replica.IsNull())
			return false;

		const Entity parent = GetParent(owner, entity);
		const Entity wanted = parent.IsNull() ? Entity{} : watcher.replicator->FindEntity(owner.replicator->GetId(parent));

		return (parent.IsNull() || !wanted.IsNull()) && GetParent(watcher, replica) == wanted && watcher.GetX(replica) == owner.GetX(entity);
	}

	void SendRaw(Machine& server, const auto& packet)
	{
		PacketWriter writer;
		packet.Write(writer);
		NetworkEngineAccess::Send(*server.endpoint, server.endpoint->GetConnections()[0], packet.packetId, writer.GetData(), NetworkDelivery::Reliable);
		server.endpoint->Flush();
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
				if (i > 0)
					options.SetServerKey(peers[0]->GetPublicKey());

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

	TEST_CASE("relevance: distance with hysteresis, and viewers spread over the interval")
	{
		EntityRelevance relevance(10.0f, 2.0f, 0.25f);

		CHECK(relevance.IsLimited());
		CHECK(relevance.IsNear(100.0f, false));
		CHECK_FALSE(relevance.IsNear(101.0f, false));
		CHECK(relevance.IsNear(144.0f, true));
		CHECK_FALSE(relevance.IsNear(145.0f, true));

		const EntityRelevance unlimited(std::numeric_limits<float>::infinity(), 0.0f, 0.25f);
		CHECK_FALSE(unlimited.IsLimited());
		CHECK(unlimited.IsNear(1e30f, false));

		// 50 viewers at 60 frames per second: a few in each frame, each one every interval
		std::array<int, 50> decisions = {};
		std::size_t most = 0;

		for (int frame = 0; frame < 150; frame++)
		{
			const EntityRelevance::Due due = relevance.Advance(frameTime, decisions.size());
			most = (std::max)(most, due.count);

			for (std::size_t i = 0; i < due.count; i++)
				decisions[(due.first + i) % decisions.size()]++;
		}

		CHECK(most <= 4);
		CHECK(*std::min_element(decisions.begin(), decisions.end()) >= 9);
		CHECK(*std::max_element(decisions.begin(), decisions.end()) <= 10);
		CHECK(relevance.Advance(10.0f, 3).count == 3);
		CHECK(relevance.Advance(frameTime, 0).count == 0);
	}

	TEST_CASE("far entities come and go with their exact transform, also on a bad network")
	{
		for (const bool isBad : { false, true })
		{
			CAPTURE(isBad);

			Session session(NetworkProtocol::Udp, isBad ? GetBadNetwork() : NetworkSimulation{});
			Machine& server = session.server;
			Machine& client = session.client;
			server.CreateReplicator(GetNearOptions());

			const ConnectionId connection = server.endpoint->GetConnections()[0];
			server.replicator->SetViewPosition(connection, { 0.0f, 0.0f, 0.0f });

			const std::array<std::byte, 2> data = { { std::byte{ 4 }, std::byte{ 5 } } };
			const Entity distant = server.app.CreateEntityAt("far", { 100.0f, 0.0f, 0.0f });
			const Entity close = server.app.CreateEntityAt("near", { 5.0f, 0.0f, 0.0f });
			const NetworkEntityId distantId = server.replicator->Replicate(distant, "plain", data);
			server.replicator->Replicate(close, "plain");

			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(0); }));
			Run({ &server, &client }, 0.5f);
			CHECK(client.replicas.size() == 1);
			CHECK(client.replicator->FindEntity(distantId).IsNull());
			CHECK(server.replicator->IsShownTo(connection, close));
			CHECK_FALSE(server.replicator->IsShownTo(connection, distant));

			server.app.GetTransform(distant).SetPosition({ 8.0f, 1.0f, 2.0f });
			server.app.GetTransform(distant).SetScale({ 2.0f, 3.0f, 4.0f });
			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(1); }));
			CHECK(client.spawnData == std::vector<std::byte>(data.begin(), data.end()));

			const auto isExact = [&]()
				{
					const Entity replica = client.replicator->FindEntity(distantId);

					if (replica.IsNull())
						return false;

					const TransformComponent& source = server.app.GetTransform(distant);
					const TransformComponent& copy = client.app.GetTransform(replica);

					return copy.GetPosition().x == source.GetPosition().x && copy.GetPosition().y == source.GetPosition().y
						&& copy.GetPosition().z == source.GetPosition().z && copy.GetScale().y == source.GetScale().y;
				};

			CHECK(StepUntil({ &server, &client }, isExact));

			// leaves and comes back again and again while it moves, so old states and new spawns cross
			int frame = 0;
			server.move = [&]()
				{
					frame++;
					const float x = (frame / 15) % 2 == 0 ? 8.0f : 30.0f;
					server.app.GetTransform(distant).SetPosition({ x + 0.01f * static_cast<float>(frame % 15), 1.0f, 2.0f });
				};
			Run({ &server, &client }, 2.0f);
			server.move = {};

			// gone, changed while nobody saw it, and back
			server.app.GetTransform(distant).SetPosition({ 40.0f, 0.0f, 0.0f });
			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.replicator->FindEntity(distantId).IsNull(); }));
			server.app.GetTransform(distant).SetScale({ 5.0f, 5.0f, 5.0f });
			Run({ &server, &client }, 0.3f);
			server.app.GetTransform(distant).SetPosition({ 7.0f, -1.0f, 0.5f });
			REQUIRE(StepUntil({ &server, &client }, isExact));
			Run({ &server, &client }, 0.5f);
			CHECK(isExact());
			CHECK(client.disconnects.count == 0);
		}
	}

	TEST_CASE("an entity which moves back before the next tick ends where it is")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		EntityReplicatorOptions options = GetNearOptions();
		options.SetSendInterval(0.5f);
		server.CreateReplicator(options);
		client.CreateReplicator(options);

		const ConnectionId connection = server.endpoint->GetConnections()[0];
		server.replicator->SetViewPosition(connection, { 100.0f, 0.0f, 0.0f });

		const Entity entity = server.app.CreateEntityAt("box", {});
		server.replicator->Replicate(entity, "plain");
		Run({ &server, &client }, 0.7f);

		server.SetX(entity, 1.0f);
		server.replicator->SetViewPosition(connection, { 101.0f, 0.0f, 0.0f });
		Step({ &server, &client });
		CHECK_FALSE(server.replicator->IsShownTo(connection, entity));

		// a new viewer is decided in the next frame
		const Entity viewer = server.app.CreateEntityAt("viewer", {});
		server.replicator->SetViewer(connection, viewer);
		Step({ &server, &client });
		CHECK(server.replicator->IsShownTo(connection, entity));
		server.SetX(entity, 0.0f);

		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(0); }));
		Run({ &server, &client }, 1.5f);
		CHECK(client.GetX(client.replicas[0]) == 0.0f);
	}

	TEST_CASE("two clients get what is near to them, nearest first and without flicker")
	{
		Session session;
		Machine& server = session.server;
		Machine& first = session.client;
		server.CreateReplicator(GetNearOptions());

		std::vector<Entity> entities;

		for (const float x : { 5.0f, 1.0f, 3.0f, 100.0f, 11.0f })
		{
			entities.push_back(server.app.CreateEntityAt("box", { x, 0.0f, 0.0f }));
			server.replicator->Replicate(entities.back(), "plain");
		}

		Machine second;
		server.replicator->SetViewPosition(server.endpoint->GetConnections()[0], { 0.0f, 0.0f, 0.0f });
		server.endpoint->SetConnectedHandler([&](ConnectionId connection)
			{
				server.replicator->SetViewPosition(connection, { 101.0f, 0.0f, 0.0f });
			});
		session.Connect(second);

		const Machines all = { &server, &first, &second };
		REQUIRE(StepUntil(all, [&]() { return first.Has(2) && second.Has(0); }));
		Run(all, 0.3f);

		REQUIRE(first.replicas.size() == 3);
		CHECK(first.GetX(first.replicas[0]) == 1.0f);
		CHECK(first.GetX(first.replicas[1]) == 3.0f);
		CHECK(first.GetX(first.replicas[2]) == 5.0f);
		REQUIRE(second.replicas.size() == 1);
		CHECK(second.GetX(second.replicas[0]) == 100.0f);

		// both move, so each gets batches of its own
		server.SetX(entities[0], 6.0f);
		server.SetX(entities[3], 102.0f);
		Run(all, 0.5f);
		CHECK(first.GetX(first.replicas[2]) == 6.0f);
		CHECK(second.GetX(second.replicas[0]) == 102.0f);

		// between the distance and the margin, only what was shown before stays
		int frame = 0;
		server.move = [&]()
			{
				const float x = (frame++ / 5) % 2 == 0 ? 9.5f : 11.5f;
				server.SetX(entities[0], x);
			};
		Run(all, 1.0f);
		CHECK(first.replicas.size() == 3);
		CHECK(first.app.scene.IsAlive(first.replicas[2]));
	}

	TEST_CASE("always relevant, filter, viewer, IsShownTo and entities which stay hidden")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;
		server.CreateReplicator(GetNearOptions());

		EntityReplicatorOptions limit;
		limit.SetMaxRemoteEntities(2);
		client.CreateReplicator(limit);

		const ConnectionId connection = server.endpoint->GetConnections()[0];
		const Entity player = server.app.CreateEntityAt("player", {});
		const Entity flag = server.app.CreateEntityAt("flag", { 500.0f, 0.0f, 0.0f });
		const Entity house = server.app.CreateEntityAt("house", { 3000.0f, 0.0f, 0.0f });
		server.replicator->Replicate(player, "plain");
		server.replicator->Replicate(flag, "plain");
		server.replicator->SetRelevance(flag, NetworkRelevance::Always);
		server.replicator->SetViewer(connection, player);

		// not more than the receiver takes, since hidden ones don't count
		server.replicator->Replicate(house, "plain");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(1); }));
		Run({ &server, &client }, 0.3f);
		CHECK(client.replicas.size() == 2);
		CHECK(server.replicator->IsShownTo(connection, player));
		CHECK(server.replicator->IsShownTo(connection, flag));
		CHECK_FALSE(server.replicator->IsShownTo(connection, house));

		// nothing is sent about one which the connection does not know
		const std::uint64_t before = server.endpoint->GetStatistics(connection).bytesSent;
		server.replicator->StopReplicating(house);
		CHECK(server.endpoint->GetStatistics(connection).bytesSent == before);
		server.replicator->Replicate(house, "plain");

		bool wasAsked = false;
		server.replicator->SetFilter([&](ConnectionId asked, Entity entity)
			{
				wasAsked = wasAsked || entity == player;
				CHECK(asked == connection);
				return entity != flag && entity != player;
			});
		REQUIRE(StepUntil({ &server, &client }, [&]() { return !server.replicator->IsShownTo(connection, flag); }));
		Run({ &server, &client }, 0.3f);
		CHECK(server.replicator->IsShownTo(connection, player));
		CHECK_FALSE(wasAsked);

		server.replicator->SetFilter({});
		REQUIRE(StepUntil({ &server, &client }, [&]() { return server.replicator->IsShownTo(connection, flag); }));

		// the last position of a destroyed viewer stays
		const Entity camera = server.app.CreateEntityAt("camera", { 3000.0f, 0.0f, 0.0f });
		server.replicator->SetRelevance(flag, NetworkRelevance::ByDistance);
		server.replicator->SetViewer(connection, camera);
		Step({ &server, &client });
		server.app.scene.DestroyEntity(camera);
		Run({ &server, &client }, 0.3f);
		CHECK(server.replicator->IsShownTo(connection, house));
		CHECK_FALSE(server.replicator->IsShownTo(connection, player));
		CHECK(client.disconnects.count == 0);

		server.endpoint->Disconnect(connection);
		CHECK(StepUntil({ &server, &client }, [&]() { return client.disconnects.count == 1; }));
		Run({ &server, &client }, 0.2f);
		server.replicator->StopReplicating(flag);
		server.app.scene.DestroyEntity(house);
		CHECK_NOTHROW(Run({ &server, &client }, 0.2f));
	}

	TEST_CASE("peers filter what they own, the viewer is the replica of the other player")
	{
		std::array<Machine, 2> machines;
		std::array<NetworkPeer*, 2> peers = {};

		for (std::size_t i = 0; i < 2; i++)
		{
			NetworkOptions options;

			if (i > 0)
				options.SetServerKey(peers[0]->GetPublicKey());

			std::unique_ptr<NetworkPeer> pPeer = NetworkPeer::Create(options);
			peers[i] = pPeer.get();
			machines[i].Start(std::move(pPeer));
			machines[i].CreateReplicator(GetNearOptions());
		}

		const Machines all = { &machines[0], &machines[1] };
		peers[0]->HostSession();
		peers[1]->JoinSession("127.0.0.1", peers[0]->GetPort());
		REQUIRE(StepUntil(all, [&]() { return peers[0]->GetConnections().size() == 1 && peers[1]->GetConnections().size() == 1; }));

		const NetworkEntityId playerId = machines[1].replicator->Replicate(machines[1].app.CreateEntityAt("player", { 100.0f, 0.0f, 0.0f }), "plain");
		REQUIRE(StepUntil(all, [&]() { return !machines[0].replicator->FindEntity(playerId).IsNull(); }));

		machines[0].replicator->SetViewer(peers[0]->GetConnections()[0], machines[0].replicator->FindEntity(playerId));
		machines[0].replicator->Replicate(machines[0].app.CreateEntityAt("near", { 101.0f, 0.0f, 0.0f }), "plain");
		machines[0].replicator->Replicate(machines[0].app.CreateEntityAt("far", {}), "plain");

		REQUIRE(StepUntil(all, [&]() { return machines[1].Has(0); }));
		Run(all, 0.3f);
		CHECK(machines[1].replicas.size() == 1);
		CHECK(machines[1].GetX(machines[1].replicas[0]) == 101.0f);
	}

	TEST_CASE("wrong use of relevance throws")
	{
		EntityReplicatorOptions options;
		CHECK_THROWS(options.SetVisibleDistance(0.0f));
		CHECK_THROWS(options.SetVisibleDistance(std::numeric_limits<float>::quiet_NaN()));
		CHECK_THROWS(options.SetLeaveMargin(-1.0f));
		CHECK_THROWS(options.SetRelevanceInterval(0.0f));

		Session session;
		Machine& server = session.server;
		Machine& client = session.client;
		const ConnectionId connection = server.endpoint->GetConnections()[0];
		const ConnectionId toServer = client.endpoint->GetConnections()[0];

		const Entity own = client.app.CreateEntityAt("box", {});
		CHECK_THROWS(client.replicator->SetViewer(toServer, own));
		CHECK_THROWS(client.replicator->SetViewPosition(toServer, {}));
		CHECK_THROWS(client.replicator->SetRelevance(own, NetworkRelevance::Always));
		CHECK_THROWS(client.replicator->SetFilter({}));
		CHECK_THROWS(client.replicator->IsShownTo(toServer, own));

		const Entity entity = server.app.CreateEntityAt("box", {});
		const Entity other = server.app.CreateEntityAt("other", {});
		const Entity dead = server.app.CreateEntityAt("dead", {});
		server.app.scene.DestroyEntity(dead);
		server.replicator->Replicate(entity, "plain");

		CHECK_THROWS(server.replicator->SetViewer(ConnectionId{ 999 }, entity));
		CHECK_THROWS(server.replicator->SetViewer(connection, dead));
		CHECK_THROWS(server.replicator->SetViewPosition(ConnectionId{ 999 }, {}));
		CHECK_THROWS(server.replicator->SetViewPosition(connection, { std::numeric_limits<float>::infinity(), 0.0f, 0.0f }));
		CHECK_THROWS(server.replicator->SetRelevance(other, NetworkRelevance::Always));
		CHECK_THROWS(server.replicator->SetRelevance(dead, NetworkRelevance::Always));
		CHECK_THROWS(server.replicator->IsShownTo(ConnectionId{ 999 }, entity));
		CHECK_THROWS(server.replicator->IsShownTo(connection, other));

		server.replicator->SetFilter([&](ConnectionId, Entity)
			{
				server.replicator->StopReplicating(entity);
				return true;
			});
		CHECK_THROWS(Run({ &server, &client }, 0.5f));

		server.replicator->SetFilter({});
		CHECK(StepUntil({ &server, &client }, [&]() { return client.Has(0); }));
	}

	TEST_CASE("children spawn after their parents, also for a late joiner, and move exactly with them")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		// the weapon and the player are older than the vehicle they are in
		const Entity weapon = server.app.CreateEntityAt("weapon", { 0.5f, 0.0f, 0.0f });
		const Entity player = server.app.CreateEntityAt("player", { 1.0f, 0.0f, 0.0f });
		const Entity vehicle = server.app.CreateEntityAt("vehicle", { 10.0f, 0.0f, 0.0f });
		server.app.scene.SetParent(player, vehicle);
		server.app.scene.SetParent(weapon, player);

		CHECK_THROWS(server.replicator->Replicate(player, "plain"));
		server.replicator->Replicate(vehicle, "plain");
		CHECK_THROWS(server.replicator->Replicate(weapon, "plain"));
		server.replicator->Replicate(player, "plain");
		server.replicator->Replicate(weapon, "plain");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(2); }));

		const auto checkTree = [&](Machine& machine)
			{
				CHECK(GetParent(machine, machine.replicas[0]).IsNull());
				CHECK(GetParent(machine, machine.replicas[1]) == machine.replicas[0]);
				CHECK(GetParent(machine, machine.replicas[2]) == machine.replicas[1]);
				CHECK(machine.GetX(machine.replicas[1]) == 1.0f);
				CHECK(machine.GetX(machine.replicas[2]) == 0.5f);
				CHECK(GetWorldX(machine, machine.replicas[2]) == 11.5f);
				CHECK(machine.spawnParents[0].IsNull());
				CHECK(machine.spawnParents[1] == server.replicator->GetId(vehicle));
				CHECK(machine.spawnParents[2] == server.replicator->GetId(player));
			};
		checkTree(client);

		Machine late;
		session.Connect(late);
		REQUIRE(StepUntil({ &server, &client, &late }, [&]() { return late.Has(2); }));
		checkTree(late);

		float x = 10.0f;
		server.move = [&]()
			{
				x += 3.0f * frameTime;
				server.SetX(vehicle, x);
			};

		for (int frame = 0; frame < 120; frame++)
		{
			Step({ &server, &client, &late });
			CHECK(std::abs(GetWorldX(client, client.replicas[1]) - GetWorldX(client, client.replicas[0]) - 1.0f) < 0.0001f);
		}

		CHECK(client.GetX(client.replicas[0]) > 12.0f);
		CHECK(client.disconnects.count == 0);
	}

	TEST_CASE("attaching, detaching and changing the parent never mixes the spaces, also on a bad network")
	{
		for (int variant = 0; variant < 3; variant++)
		{
			CAPTURE(variant);

			NetworkSimulation simulation;

			if (variant == 1)
			{
				simulation = GetBadNetwork();
				simulation.duplication = 0.2f;
				simulation.jitter = 0.08f;
			}

			Session session(variant == 2 ? NetworkProtocol::Tcp : NetworkProtocol::Udp, simulation);
			Machine& server = session.server;
			Machine& client = session.client;

			const Entity first = server.app.CreateEntityAt("first", { 100.0f, 0.0f, 0.0f });
			const Entity second = server.app.CreateEntityAt("second", { -100.0f, 0.0f, 0.0f });
			const Entity player = server.app.CreateEntityAt("player", { 50.0f, 0.0f, 0.0f });
			server.replicator->Replicate(first, "plain");
			server.replicator->Replicate(second, "plain");
			server.replicator->Replicate(player, "plain");
			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(2); }));

			// the local position tells which space it belongs to: about 50 in the world, about 1 and 2 under the parents
			const Entity parents[] = { Entity{}, first, second };
			const float bases[] = { 50.0f, 1.0f, 2.0f };
			int space = 0;
			int frames = 0;
			server.move = [&]()
				{
					const float offset = 0.002f * static_cast<float>(frames % 50);
					server.SetX(player, bases[space] + offset);
					server.SetX(first, 100.0f + offset);
					server.SetX(second, -100.0f + offset);
				};

			int wrong = 0;
			const auto check = [&]()
				{
					const Entity replica = client.replicas[2];
					const Entity parent = GetParent(client, replica);
					const int shown = parent.IsNull() ? 0 : parent == client.replicas[0] ? 1 : 2;

					if (std::abs(client.GetX(replica) - bases[shown]) > 0.11f)
						wrong++;
				};

			const int order[] = { 1, 2, 0, 2, 1, 0 };

			for (int change = 0; change < 36; change++)
			{
				space = order[change % 6];
				server.app.scene.SetParent(player, parents[space]);
				server.SetX(player, bases[space]);

				// some changes follow each other at once
				for (int frame = 0; frame < (change % 4 == 0 ? 2 : 14); frame++, frames++)
				{
					Step({ &server, &client });
					check();
				}
			}

			CHECK(wrong == 0);
			server.move = {};
			REQUIRE(StepUntil({ &server, &client }, [&]() { return IsSameInTree(server, client, player) && IsSameInTree(server, client, first); }));
			CHECK(client.replicas.size() == 3);
			CHECK(client.disconnects.count == 0);

			// parent and child change places within one frame
			server.app.scene.SetParent(player, first);
			REQUIRE(StepUntil({ &server, &client }, [&]() { return IsSameInTree(server, client, player); }));
			server.app.scene.SetParent(player, {});
			server.app.scene.SetParent(first, player);
			REQUIRE(StepUntil({ &server, &client }, [&]() { return IsSameInTree(server, client, player) && IsSameInTree(server, client, first); }));
			CHECK(client.disconnects.count == 0);
		}
	}

	TEST_CASE("states of another parent are not used")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		const Entity vehicle = server.app.CreateEntityAt("vehicle", { 100.0f, 0.0f, 0.0f });
		const Entity player = server.app.CreateEntityAt("player", { 1.0f, 0.0f, 0.0f });
		server.app.scene.SetParent(player, vehicle);
		server.replicator->Replicate(vehicle, "plain");
		const NetworkEntityId id = server.replicator->Replicate(player, "plain");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(1); }));

		// newer than everything, but of a parent which the receiver doesn't know about
		ReplicationProtocol::States states;
		states.machine = serverMachineId;
		states.time = 1000.0;
		states.states.push_back({ id.index, 1000, true, false, {}, 5 });
		states.states[0].transform.position.x = 77.0f;
		SendRaw(server, states);
		Run({ &server, &client }, 0.5f);

		CHECK(client.GetX(client.replicas[1]) == 1.0f);
		CHECK(client.disconnects.count == 0);
	}

	TEST_CASE("destroying and StopReplicating of parents")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		const auto create = [&](float x, Entity parent)
			{
				const Entity entity = server.app.CreateEntityAt("box", { x, 0.0f, 0.0f });
				server.app.scene.SetParent(entity, parent);
				server.replicator->Replicate(entity, "plain");
				return entity;
			};

		const Entity vehicle = create(10.0f, {});
		const Entity player = create(1.0f, vehicle);
		const Entity weapon = create(0.5f, player);
		const Entity passenger = create(2.0f, vehicle);
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(3); }));

		// one leaves in the same frame in which the vehicle is destroyed
		server.app.scene.SetParent(passenger, {});
		server.app.scene.DestroyEntity(vehicle);
		REQUIRE(StepUntil({ &server, &client }, [&]() { return !client.Has(0); }));
		CHECK_FALSE(client.Has(1));
		// spawned by depth: the passenger before the weapon
		CHECK(client.Has(2));
		CHECK_FALSE(client.Has(3));
		CHECK(IsSameInTree(server, client, passenger));

		// StopReplicating takes the children along, but not one which just left
		const Entity truck = create(20.0f, {});
		const Entity driver = create(1.0f, truck);
		const Entity gun = create(0.5f, driver);
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(6); }));
		server.app.scene.SetParent(passenger, truck);
		REQUIRE(StepUntil({ &server, &client }, [&]() { return IsSameInTree(server, client, passenger); }));
		server.app.scene.SetParent(passenger, {});
		server.replicator->StopReplicating(truck);

		CHECK(server.replicator->GetId(truck).IsNull());
		CHECK(server.replicator->GetId(driver).IsNull());
		CHECK(server.replicator->GetId(gun).IsNull());
		CHECK_FALSE(server.replicator->GetId(passenger).IsNull());
		CHECK(server.app.scene.IsAlive(gun));
		REQUIRE(StepUntil({ &server, &client }, [&]() { return !client.Has(4) && !client.Has(5) && !client.Has(6); }));
		CHECK(client.Has(2));
		CHECK(IsSameInTree(server, client, passenger));

		// a parent which is not replicated ends the replication, also of the children
		const Entity bag = create(0.25f, passenger);
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(7); }));
		server.app.scene.SetParent(passenger, server.app.CreateEntityAt("static", {}));
		REQUIRE(StepUntil({ &server, &client }, [&]() { return !client.Has(2) && !client.Has(7); }));
		CHECK(server.replicator->GetId(bag).IsNull());
		CHECK(client.disconnects.count == 0);
		CHECK_NOTHROW(Run({ &server, &client }, 0.3f));
	}

	TEST_CASE("relevance of trees")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;
		server.CreateReplicator(GetNearOptions());
		const ConnectionId connection = server.endpoint->GetConnections()[0];

		const Entity vehicle = server.app.CreateEntityAt("vehicle", { 500.0f, 0.0f, 0.0f });
		const Entity cargo = server.app.CreateEntityAt("cargo", { 1.0f, 0.0f, 0.0f });
		const Entity player = server.app.CreateEntityAt("player", {});
		const Entity hat = server.app.CreateEntityAt("hat", { 1000.0f, 0.0f, 0.0f });
		server.app.scene.SetParent(cargo, vehicle);
		server.app.scene.SetParent(hat, player);
		server.replicator->Replicate(vehicle, "plain");
		server.replicator->Replicate(cargo, "plain");
		server.replicator->Replicate(player, "plain");
		server.replicator->Replicate(hat, "plain");
		server.replicator->SetViewPosition(connection, {});

		const auto isShown = [&](Entity entity) { return server.replicator->IsShownTo(connection, entity); };
		const auto settle = [&]() { Run({ &server, &client }, 0.3f); };

		// the distance is the one of the root
		settle();
		CHECK((isShown(player) && isShown(hat) && !isShown(vehicle) && !isShown(cargo)));

		// attaching to a hidden parent hides, detaching decides anew
		server.app.scene.SetParent(hat, vehicle);
		server.SetX(hat, 0.0f);
		settle();
		CHECK_FALSE(isShown(hat));
		server.app.scene.SetParent(hat, player);
		server.SetX(hat, 1000.0f);
		settle();
		CHECK(isShown(hat));

		// always relevant counts for the whole tree
		server.replicator->SetRelevance(cargo, NetworkRelevance::Always);
		settle();
		CHECK((isShown(vehicle) && isShown(cargo)));

		// the filter hides single children, and with a parent all below
		server.replicator->SetFilter([&](ConnectionId, Entity entity) { return entity != cargo; });
		settle();
		CHECK((isShown(vehicle) && !isShown(cargo)));
		server.replicator->SetFilter([&](ConnectionId, Entity entity) { return entity != vehicle; });
		settle();
		CHECK((!isShown(vehicle) && !isShown(cargo) && isShown(player)));
		server.replicator->SetFilter({});
		server.replicator->SetRelevance(cargo, NetworkRelevance::ByDistance);
		settle();
		CHECK_FALSE(isShown(vehicle));

		// the viewer gets into a far vehicle: it is not built again, and the whole tree is shown
		server.replicator->SetViewer(connection, player);
		server.replicator->SetFilter([&](ConnectionId, Entity entity) { return entity != vehicle; });
		settle();
		const Entity replica = client.replicator->FindEntity(server.replicator->GetId(player));
		const std::size_t built = client.replicas.size();
		server.app.scene.SetParent(player, vehicle);
		server.SetX(player, 2.0f);
		settle();
		CHECK((isShown(vehicle) && isShown(cargo) && isShown(player) && isShown(hat)));
		CHECK(client.app.scene.IsAlive(replica));
		CHECK(client.replicas.size() == built + 2);
		CHECK(IsSameInTree(server, client, player));
		CHECK(IsSameInTree(server, client, hat));

		// a far new parent takes a tree away
		server.replicator->SetViewPosition(connection, {});
		server.replicator->SetFilter({});
		server.app.scene.SetParent(player, {});
		server.SetX(player, 0.0f);
		settle();
		CHECK((isShown(player) && !isShown(vehicle)));
		server.app.scene.SetParent(player, vehicle);
		settle();
		CHECK((!isShown(player) && !isShown(hat)));
		CHECK(client.disconnects.count == 0);
	}

	TEST_CASE("the body of a replica goes with its parent and comes back")
	{
		Session session;
		Machine& server = session.server;
		Machine& client = session.client;

		const Entity vehicle = server.app.CreateEntityAt("vehicle", { 20.0f, 0.0f, 0.0f });
		const Entity player = server.app.CreateEntityAt("player", { 5.0f, 0.0f, 0.0f });
		server.replicator->Replicate(vehicle, "plain");
		server.replicator->Replicate(player, "kinematic");
		REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(1); }));

		const Entity replica = client.replicas[1];
		Registry& registry = client.app.scene.GetRegistry();
		const auto isHit = [&](float x)
			{
				const auto hit = client.app.physics->Raycast({ x, 5.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f);
				return hit.has_value();
			};

		server.app.scene.SetParent(player, vehicle);
		server.SetX(player, 1.0f);
		Run({ &server, &client }, 0.5f);
		CHECK_FALSE(registry.Has<PhysicsComponent>(replica));
		CHECK(GetWorldX(client, replica) == 21.0f);
		CHECK((isHit(21.0f) && !isHit(5.0f)));

		server.SetX(vehicle, 22.0f);
		Run({ &server, &client }, 0.5f);
		CHECK((isHit(23.0f) && !isHit(21.0f)));

		server.app.scene.SetParent(player, {});
		server.SetX(player, 7.0f);
		Run({ &server, &client }, 0.5f);
		REQUIRE(registry.Has<PhysicsComponent>(replica));
		CHECK(client.GetX(replica) == 7.0f);
		CHECK((isHit(7.0f) && !isHit(23.0f)));

		// destroyed with its parent while the body was kept aside
		server.app.scene.SetParent(player, vehicle);
		server.SetX(player, 1.0f);
		Run({ &server, &client }, 0.5f);
		server.app.scene.DestroyEntity(vehicle);
		Run({ &server, &client }, 0.5f);
		CHECK_FALSE(isHit(23.0f));
		CHECK(client.disconnects.count == 0);
	}

	TEST_CASE("bad parents are a protocol error")
	{
		for (int variant = 0; variant < 6; variant++)
		{
			CAPTURE(variant);

			Session session;
			Machine& server = session.server;
			Machine& client = session.client;

			const Entity vehicle = server.app.CreateEntityAt("vehicle", {});
			const Entity player = server.app.CreateEntityAt("player", {});
			server.app.scene.SetParent(player, vehicle);
			const NetworkEntityId vehicleId = server.replicator->Replicate(vehicle, "plain");
			const NetworkEntityId playerId = server.replicator->Replicate(player, "plain");
			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.Has(1); }));

			ReplicationProtocol::Spawn spawn;
			spawn.id = { serverMachineId, 1000 };
			spawn.prefab = 2166136261u;
			client.replicator->RegisterPrefab("", [&](Scene& scene, const NetworkSpawn&) { return scene.CreateEntity("replica"); });

			ReplicationProtocol::Parent change;
			change.id = vehicleId;

			if (variant == 0)
				spawn.parent = 999;
			else if (variant == 1)
				spawn.parent = spawn.id.index;
			else if (variant == 2)
				change.parent = 999;
			else if (variant == 3)
				change.parent = playerId.index;
			else if (variant == 4)
				change.parent = vehicleId.index;

			if (variant < 2)
				SendRaw(server, spawn);
			else if (variant < 5)
				SendRaw(server, change);
			else
			{
				// a chain which gets too deep
				for (std::uint32_t i = 0; i < 70; i++)
				{
					spawn.id.index = 1000 + i;
					spawn.parent = i == 0 ? playerId.index : 999 + i;
					SendRaw(server, spawn);
				}
			}

			REQUIRE(StepUntil({ &server, &client }, [&]() { return client.disconnects.count == 1; }));
			CHECK(client.disconnects.reason == DisconnectReason::ProtocolError);
			CHECK_NOTHROW(Run({ &server, &client }, 0.2f));
		}
	}
}
