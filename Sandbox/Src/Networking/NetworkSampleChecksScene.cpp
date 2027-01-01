#include "NetworkSampleCheckTools.h"

#include "Ecs/Registry.h"
#include "Networking/NetworkClient.h"
#include "Networking/NetworkServer.h"
#include "Physics/PhysicsBody.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <limits>

namespace
{
	using Kind = NetworkSampleObjectKind;
	using State = NetworkSampleRequestState;

	float GetDistance(const DirectX::XMFLOAT3& left, const DirectX::XMFLOAT3& right)
	{
		const float x = left.x - right.x;
		const float y = left.y - right.y;
		const float z = left.z - right.z;

		return std::sqrt(x * x + y * y + z * z);
	}

	// without the static world
	std::size_t CountObjects(NetworkSampleCheckMachine& machine)
	{
		std::size_t count = 0;

		machine.GetRegistry().ForEach<NetworkSampleObject>([&](Entity entity, const NetworkSampleObject& object)
			{
				if (!object.isStatic && machine.GetScene().IsAlive(entity))
					count++;
			});

		return count;
	}

	NetworkSampleSpawnDescription MakeProp(DirectX::XMFLOAT3 position, PrimitiveType shape = PrimitiveType::Box, DirectX::XMFLOAT3 size = { 0.4f, 0.4f, 0.4f })
	{
		NetworkSampleSpawnDescription description;
		description.position = position;
		description.shape = shape;
		description.size = size;

		return description;
	}

	// spawns on the owner of the world and returns its entity
	Entity SpawnOn(NetworkSampleCheck& check, NetworkSampleCheckMachine& machine, const NetworkSampleSpawnDescription& description)
	{
		const NetworkSampleRequestInfo request = check.WaitRequest(machine, machine.GetSession().Spawn(description));
		check.Require(request.state == State::Confirmed, "a spawn was rejected: " + request.text);

		check.Wait("the spawned object is there", [&] { return !machine.GetSession().FindEntity(request.entity).IsNull(); });

		return machine.GetSession().FindEntity(request.entity);
	}

	bool IsResting(NetworkSampleCheckMachine& machine, Entity entity)
	{
		const PhysicsComponent& physics = machine.GetRegistry().Get<PhysicsComponent>(entity);
		const DirectX::XMFLOAT3 velocity = physics.body->GetLinearVelocity();

		return GetDistance(velocity, { 0.0f, 0.0f, 0.0f }) < 0.05f;
	}

	// true once every replicated object of the source is on the other machine at almost the same place
	bool IsConverged(NetworkSampleCheckMachine& source, NetworkSampleCheckMachine& other, float tolerance)
	{
		bool isConverged = true;

		source.GetRegistry().ForEach<NetworkSampleObject>([&](Entity entity, const NetworkSampleObject& object)
			{
				if (object.isStatic || object.kind == Kind::Lift || !source.GetScene().IsAlive(entity))
					return;

				const Entity replica = other.GetSession().FindEntity(source.GetSession().GetId(entity));

				if (replica.IsNull() || GetDistance(source.GetPosition(entity), other.GetPosition(replica)) > tolerance)
					isConverged = false;
			});

		return isConverged;
	}

	void CheckLateJoiner(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();

		const PrimitiveType shapes[] = { PrimitiveType::Box, PrimitiveType::Sphere, PrimitiveType::Capsule, PrimitiveType::Pyramid };

		for (int i = 0; i < 8; i++)
		{
			const PrimitiveType shape = shapes[i % 4];
			NetworkSampleSpawnDescription prop = MakeProp({ -6.0f + 1.5f * static_cast<float>(i), 3.0f, 2.0f }, shape,
				shape == PrimitiveType::Capsule ? DirectX::XMFLOAT3{ 0.3f, 1.2f, 0.3f } : DirectX::XMFLOAT3{ 0.4f, 0.3f, 0.5f });
			prop.color = { 0.1f * static_cast<float>(i), 0.5f, 0.5f };
			SpawnOn(check, server, prop);
		}

		NetworkSampleSpawnDescription lamp = MakeProp({ 0.0f, 4.0f, 0.0f });
		lamp.kind = Kind::Lamp;
		SpawnOn(check, server, lamp);

		NetworkSampleSpawnDescription speaker = MakeProp({ 2.0f, 1.0f, 2.0f });
		speaker.kind = Kind::Speaker;
		speaker.sound = NetworkSampleSound::Chime;
		SpawnOn(check, server, speaker);

		check.Run(0.5f);
		NetworkSampleCheckMachine& client = check.AddClient(server);

		// the objects, the lift and the client's player
		check.Wait("the late joiner has every object", [&] { return CountObjects(client) == CountObjects(server) && CountObjects(server) == 12; });

		server.GetRegistry().ForEach<NetworkSampleObject>([&](Entity entity, const NetworkSampleObject& object)
			{
				if (object.isStatic || !server.GetScene().IsAlive(entity))
					return;

				const NetworkEntityId id = server.GetSession().GetId(entity);
				const Entity replica = client.GetSession().FindEntity(id);
				check.Require(!id.IsNull() && !replica.IsNull(), "an entity has no replica with the same id");

				const NetworkSampleObject& copy = client.GetRegistry().Get<NetworkSampleObject>(replica);
				check.Require(copy.kind == object.kind && copy.shape.type == object.shape.type && copy.color.x == object.color.x
					&& copy.sound == object.sound && copy.creator == object.creator && copy.isReplica, "a replica differs from its entity");
				check.Require(client.GetSession().GetId(replica) == id, "ids differ");
			});
	}

	void CheckConverge(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);

		std::vector<Entity> props;

		for (int i = 0; i < 6; i++)
			props.push_back(SpawnOn(check, server, MakeProp({ -3.0f + 0.3f * static_cast<float>(i), 2.0f + 1.0f * static_cast<float>(i), 2.0f },
				i % 2 == 0 ? PrimitiveType::Box : PrimitiveType::Sphere)));

		check.Wait("the props lie still", [&] { return std::all_of(props.begin(), props.end(), [&](Entity prop) { return IsResting(server, prop); }); }, 20.0f);
		check.Wait("positions converge", [&] { return IsConverged(server, client, 0.1f); });
	}

	void CheckVisibleDistance(NetworkSampleCheck& check)
	{
		NetworkSampleSessionOptions options;
		options.visibleDistance = 10.0f;
		NetworkSampleCheckMachine& server = check.AddServer(options);
		NetworkSampleCheckMachine& client = check.AddClient(server);

		SpawnOn(check, server, MakeProp({ 20.0f, 1.0f, 20.0f }));
		SpawnOn(check, server, MakeProp({ 0.0f, 1.0f, 4.0f }));
		check.Wait("the client sees the near prop", [&] { return client.GetSession().GetObjects(Kind::Prop).size() == 1; });
		check.Run(0.5f);

		const std::vector<Entity> props = client.GetSession().GetObjects(Kind::Prop);
		check.Require(props.size() == 1 && std::abs(client.GetPosition(props[0]).x) < 5.0f, "the client got a far prop");
	}

	void CheckRemoval(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);

		const Entity own = SpawnOn(check, client, MakeProp({ 0.0f, 2.0f, 3.0f }));
		const Entity serverProp = SpawnOn(check, server, MakeProp({ 2.0f, 2.0f, 3.0f }));
		check.Wait("the client sees both", [&] { return client.GetSession().GetObjects(Kind::Prop).size() == 2; });

		const Entity foreign = client.GetSession().FindEntity(server.GetSession().GetId(serverProp));
		const NetworkSampleRequestInfo refused = check.WaitRequest(client, client.GetSession().Remove(foreign));
		check.Require(refused.state == State::Rejected && refused.code == NetworkSampleRejection::NotAllowed, "a foreign object could be removed");

		check.Require(check.WaitRequest(client, client.GetSession().Remove(own)).state == State::Confirmed, "removing the own object failed");
		check.Wait("it is gone on both", [&] { return server.GetSession().GetObjects(Kind::Prop).size() == 1 && client.GetSession().GetObjects(Kind::Prop).size() == 1; });

		check.Require(check.WaitRequest(server, server.GetSession().Remove(serverProp)).state == State::Confirmed, "the server can't remove");
		check.Wait("all are gone", [&] { return server.GetSession().GetObjects(Kind::Prop).empty() && client.GetSession().GetObjects(Kind::Prop).empty(); });
	}

	void CheckStopReplicating(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);

		const Entity kept = SpawnOn(check, server, MakeProp({ 0.0f, 1.0f, 3.0f }));
		const Entity destroyed = SpawnOn(check, server, MakeProp({ 2.0f, 1.0f, 3.0f }));
		check.Wait("the client sees both", [&] { return client.GetSession().GetObjects(Kind::Prop).size() == 2; });

		server.GetSession().StopReplicating(kept);
		check.Wait("the client removed one", [&] { return client.GetSession().GetObjects(Kind::Prop).size() == 1; });
		check.Require(server.GetScene().IsAlive(kept) && server.GetSession().GetId(kept).IsNull(), "the server should keep the entity without an id");

		// the session is not told about this
		server.GetScene().DestroyEntity(destroyed);
		check.Wait("the replica of a destroyed entity is gone", [&] { return client.GetSession().GetObjects(Kind::Prop).empty(); });
		check.Run(0.3f);
		check.Require(server.GetSession().GetObjects(Kind::Prop).size() == 1, "wrong props on the server");
	}

	void CheckAttachment(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);

		const Entity carrier = SpawnOn(check, server, MakeProp({ 0.0f, 1.0f, 3.0f }));
		const Entity cargo = SpawnOn(check, server, MakeProp({ 2.0f, 1.0f, 3.0f }));
		check.Wait("the client sees both", [&] { return client.GetSession().GetObjects(Kind::Prop).size() == 2; });

		const Entity carrierReplica = client.GetSession().FindEntity(server.GetSession().GetId(carrier));
		const Entity cargoReplica = client.GetSession().FindEntity(server.GetSession().GetId(cargo));

		const auto isAttached = [&](Entity parent, DirectX::XMFLOAT3 position)
			{
				return client.GetRegistry().Get<HierarchyComponent>(cargoReplica).parent == parent
					&& GetDistance(client.GetPosition(cargoReplica), position) < 0.01f;
			};

		// children can't have physics bodies, the replica keeps its own one aside
		server.GetRegistry().Remove<PhysicsComponent>(cargo);
		server.GetScene().SetParent(cargo, carrier);
		server.GetRegistry().Get<TransformComponent>(cargo).SetPosition({ 0.0f, 1.0f, 0.0f });

		check.Wait("the cargo is on the carrier", [&] { return isAttached(carrierReplica, { 0.0f, 1.0f, 0.0f }); });
		check.Require(!client.GetRegistry().Has<PhysicsComponent>(cargoReplica), "a child replica has a body");

		server.GetScene().SetParent(cargo, {});
		server.GetRegistry().Get<TransformComponent>(cargo).SetPosition({ 4.0f, 1.0f, 3.0f });

		check.Wait("the cargo is on its own again", [&] { return isAttached({}, { 4.0f, 1.0f, 3.0f }); });
		check.Require(client.GetRegistry().Has<PhysicsComponent>(cargoReplica), "the replica did not get its body back");
	}

	void CheckTeleport(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);
		NetworkSampleCheckMachine& observer = check.AddClient(server);

		check.Wait("the observer sees both players", [&] { return observer.GetSession().GetPlayers().size() == 2; });
		check.Run(1.0f);

		const NetworkEntityId id = client.GetSession().GetId(client.GetSession().GetLocalPlayer());
		const Entity replica = observer.GetSession().FindEntity(id);
		const DirectX::XMFLOAT3 start = observer.GetPosition(replica);
		const DirectX::XMFLOAT3 target = { 15.0f, 1.2f, -15.0f };

		check.Require(check.WaitRequest(client, client.GetSession().Teleport(target)).state == State::Confirmed, "teleport failed");

		bool hasArrived = false;
		bool wasBetween = false;

		check.Wait("the replica arrives", [&]
			{
				const DirectX::XMFLOAT3 position = observer.GetPosition(replica);
				const bool isAtStart = std::hypot(position.x - start.x, position.z - start.z) < 1.0f;
				hasArrived = std::hypot(position.x - target.x, position.z - target.z) < 1.0f;
				wasBetween = wasBetween || (!isAtStart && !hasArrived);

				return hasArrived;
			});
		check.Require(!wasBetween, "the replica was drawn between start and target instead of snapping");
	}

	void CheckSessionStops(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& leaving = check.AddClient(server);
		NetworkSampleCheckMachine& staying = check.AddClient(server);

		SpawnOn(check, leaving, MakeProp({ 0.0f, 1.0f, 3.0f }));
		SpawnOn(check, server, MakeProp({ 2.0f, 1.0f, 3.0f }));
		check.Wait("all is visible", [&] { return CountObjects(staying) == 5; });

		leaving.GetSession().Stop();
		check.Run(0.2f);
		check.Require(CountObjects(leaving) == 0, "a stopped client keeps replicas");
		check.Wait("the player and the prop of the one who left are gone", [&] { return CountObjects(server) == 3 && CountObjects(staying) == 3; });

		server.GetSession().Stop();
		check.Require(CountObjects(server) == 0, "a stopped server keeps objects");
		check.Wait("the replicas are removed with the server", [&] { return CountObjects(staying) == 0; });
	}

	void CheckStartStop(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddMachine();
		NetworkSampleCheckMachine& client = check.AddMachine();
		check.Run(0.1f);

		const std::size_t serverEntities = server.GetRegistry().GetEntityCount();
		const std::size_t clientEntities = client.GetRegistry().GetEntityCount();
		const std::size_t serverBodies = server.CountBodies();
		const std::size_t clientBodies = client.CountBodies();

		for (int i = 0; i < 10; i++)
		{
			NetworkSampleSessionOptions options;
			options.role = NetworkSampleRole::Server;
			check.Require(server.GetSession().Start(options), "start of the server failed");

			options.role = NetworkSampleRole::Client;
			options.port = server.GetSession().GetPort();
			options.network.SetServerKey(*server.GetSession().GetPublicKey());
			check.Require(client.GetSession().Start(options), "start of the client failed");
			check.Wait("the client joined", [&] { return client.GetSession().IsReady() && !client.GetSession().GetLocalPlayer().IsNull(); });

			client.GetSession().Spawn(MakeProp({ 0.0f, 1.0f, 3.0f }));
			check.Wait("the prop arrived", [&] { return client.GetSession().GetObjects(Kind::Prop).size() == 1; });

			// in both orders
			(i % 2 == 0 ? client : server).GetSession().Stop();
			check.Run(0.05f);
			(i % 2 == 0 ? server : client).GetSession().Stop();
			check.Run(0.05f);

			check.Require(server.GetRegistry().GetEntityCount() == serverEntities && client.GetRegistry().GetEntityCount() == clientEntities,
				"entities are left after a stop");
			check.Require(server.CountBodies() == serverBodies && client.CountBodies() == clientBodies, "bodies are left after a stop");
		}
	}

	void CheckMovement(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);
		NetworkSampleCheckMachine& observer = check.AddClient(server);

		check.Run(1.0f);

		const NetworkEntityId id = client.GetSession().GetId(client.GetSession().GetLocalPlayer());
		const Entity onServer = server.GetSession().FindEntity(id);
		const DirectX::XMFLOAT3 start = server.GetPosition(onServer);

		client.GetSession().SetInput({ 1.0f, 0.0f, 0.0f, 0 });
		check.Run(1.0f);
		client.GetSession().SetInput({});

		check.Require(server.GetPosition(onServer).x > start.x + 2.0f, "input did not move the player on the server");
		check.Wait("the replicas follow", [&]
			{
				const DirectX::XMFLOAT3 position = server.GetPosition(onServer);

				return GetDistance(position, client.GetPosition(client.GetSession().FindEntity(id))) < 0.2f
					&& GetDistance(position, observer.GetPosition(observer.GetSession().FindEntity(id))) < 0.2f;
			});

		const float ground = server.GetPosition(onServer).y;
		float highest = ground;
		client.GetSession().SetInput({ 0.0f, 0.0f, 0.0f, NetworkSampleButtons::Jump });
		check.Wait("the player jumped", [&]
			{
				highest = (std::max)(highest, server.GetPosition(onServer).y);
				return highest > ground + 0.8f;
			}, 3.0f);
		client.GetSession().SetInput({});

		check.Require(server.GetSession().GetCounters().inputsReceived > 60, "too few inputs arrived");
	}

	void CheckPush(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);
		check.Run(1.0f);

		const DirectX::XMFLOAT3 player = client.GetPosition(client.GetSession().GetLocalPlayer());
		const Entity prop = SpawnOn(check, server, MakeProp({ player.x, 0.41f, player.z + 3.0f }));
		check.Run(1.0f);

		const DirectX::XMFLOAT3 before = server.GetPosition(prop);
		const DirectX::XMFLOAT3 direction = { before.x - player.x, before.y - (player.y + 0.5f), before.z - player.z };

		const NetworkSampleRequestInfo push = check.WaitRequest(client, client.GetSession().Push(direction));
		check.Require(push.state == State::Confirmed && push.entity == server.GetSession().GetId(prop) && push.distance > 1.0f && push.distance < 4.0f,
			"the push did not hit the prop");
		check.Wait("the prop moved", [&] { return GetDistance(server.GetPosition(prop), before) > 0.5f; });

		const NetworkSampleRequestInfo miss = check.WaitRequest(client, client.GetSession().Push({ 0.0f, 1.0f, 0.0f }));
		check.Require(miss.state == State::Confirmed && miss.text == "miss", "a push into the sky hit something: " + miss.text + " at " + std::to_string(miss.distance) + " entity " + std::to_string(miss.entity.index));
	}

	void CheckProjectile(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);
		check.Run(1.0f);

		const DirectX::XMFLOAT3 player = client.GetPosition(client.GetSession().GetLocalPlayer());
		const Entity prop = SpawnOn(check, server, MakeProp({ player.x, 1.01f, player.z + 4.0f }, PrimitiveType::Box, { 0.5f, 1.0f, 0.3f }));
		check.Run(1.0f);
		const DirectX::XMFLOAT3 before = server.GetPosition(prop);

		client.GetSession().SetInput({ 0.0f, 0.0f, 0.0f, NetworkSampleButtons::Shoot });
		check.Wait("a shot was fired", [&] { return server.GetSession().GetCounters().shots == 1; });
		client.GetSession().SetInput({});

		check.Wait("the projectile hit", [&] { return server.GetSession().GetCounters().hits == 1; });
		check.Wait("the prop was pushed", [&] { return GetDistance(server.GetPosition(prop), before) > 0.1f; });
		check.Wait("the score arrived", [&]
			{
				const std::vector<NetworkSamplePlayerInfo> players = client.GetSession().GetPlayers();

				return players.size() == 1 && players[0].score == 1;
			});
		check.Wait("the projectile is gone", [&]
			{
				return server.GetSession().GetObjects(Kind::Projectile).empty() && client.GetSession().GetObjects(Kind::Projectile).empty();
			});

		// one which hits nothing lives for 6 seconds
		client.GetSession().SetInput({ 0.0f, 0.0f, 3.14159f, NetworkSampleButtons::Shoot });
		check.Wait("a second shot", [&] { return server.GetSession().GetCounters().shots == 2; });
		client.GetSession().SetInput({});
		check.Wait("the client sees it", [&] { return client.GetSession().GetObjects(Kind::Projectile).size() == 1; });
		check.Wait("it expired", [&] { return client.GetSession().GetObjects(Kind::Projectile).empty(); }, 10.0f);
	}

	void CheckLimits(NetworkSampleCheck& check)
	{
		NetworkSampleSessionOptions serverOptions;
		serverOptions.spawnsPerSecond = 2000.0f;
		serverOptions.hasLift = false;

		NetworkSampleCheckMachine& server = check.AddServer(serverOptions);
		NetworkSampleCheckMachine& client = check.AddClient(server);

		NetworkSampleSpawnDescription lamp = MakeProp({ 0.0f, 4.0f, 0.0f });
		lamp.kind = Kind::Lamp;

		for (int i = 0; i < 8; i++)
			SpawnOn(check, client, lamp);

		const NetworkSampleRequestInfo ninth = check.WaitRequest(client, client.GetSession().Spawn(lamp));
		check.Require(ninth.state == State::Rejected && ninth.code == NetworkSampleRejection::LampLimit, "no limit of lamps");

		std::uint32_t last = 0;

		for (int i = 8; i < 200; i++)
		{
			last = client.GetSession().Spawn(MakeProp({ -10.0f + static_cast<float>(i % 20), 0.5f + static_cast<float>(i / 100),
				-12.0f + static_cast<float>((i / 20) % 5) }, PrimitiveType::Box, { 0.2f, 0.2f, 0.2f }));

			if (i % 10 == 9)
				check.Step();
		}

		check.Require(check.WaitRequest(client, last).state == State::Confirmed, "the 200th object was rejected");
		check.Wait("all props arrived", [&] { return client.GetSession().GetObjects(Kind::Prop).size() == 192; });

		const NetworkSampleRequestInfo over = check.WaitRequest(client, client.GetSession().Spawn(MakeProp({ 0.0f, 3.0f, 0.0f })));
		check.Require(over.state == State::Rejected && over.code == NetworkSampleRejection::ObjectLimit, "no limit of objects");

		// with the default rate a burst is cut off
		NetworkSampleCheckMachine& slowServer = check.AddServer();
		NetworkSampleCheckMachine& eager = check.AddClient(slowServer);
		std::vector<std::uint32_t> requests;

		for (int i = 0; i < 40; i++)
			requests.push_back(eager.GetSession().Spawn(MakeProp({ -10.0f + 0.5f * static_cast<float>(i), 1.0f, 3.0f })));

		unsigned int limited = 0;

		for (const std::uint32_t request : requests)
			if (check.WaitRequest(eager, request).code == NetworkSampleRejection::RateLimited)
				limited++;

		check.Require(limited >= 10 && limited <= 20, "the rate limit of spawns is wrong: " + std::to_string(limited));
	}

	// replicates spawn data which the sample never sends
	void CheckBadSpawn(NetworkSampleCheck& check)
	{
		const auto runCase = [&](bool isTruncated)
			{
				NetworkSampleCheckMachine& world = check.AddMachine();
				NetworkSampleCheckMachine& client = check.AddMachine();

				NetworkOptions options;
				options.SetApplicationVersion(networkSampleVersion);

				std::unique_ptr<NetworkServer> server = NetworkServer::Create(options);
				std::unique_ptr<EntityReplicator> replicator = EntityReplicator::Create(world.GetScene(), *server);
				replicator->RegisterPrefab("Prop", [](Scene&, const NetworkSpawn&) { return Entity{}; });

				NetworkSampleSpawnData data;
				data.creator = serverMachineId;
				data.size = { 1000.0f, 1.0f, 1.0f };

				PacketWriter writer;
				data.Write(writer);
				std::vector<std::byte> bytes = writer.TakeData();

				if (isTruncated)
					bytes.resize(3);

				replicator->Replicate(world.GetScene().CreateEntity("bad"), "Prop", bytes);

				std::optional<DisconnectReason> serverReason;
				server->SetDisconnectedHandler([&](ConnectionId, DisconnectReason reason, const std::string&) { serverReason = reason; });

				bool isActive = true;
				check.AddUpdate([&](float deltaTime)
					{
						if (!isActive)
							return;

						server->Update(deltaTime);
						replicator->Update(deltaTime);
					});

				NetworkSampleSessionOptions clientOptions;
				clientOptions.role = NetworkSampleRole::Client;
				clientOptions.port = server->GetPort();
				clientOptions.network.SetServerKey(server->GetPublicKey());
				check.Require(client.GetSession().Start(clientOptions), "the client did not start");

				check.Wait("the client refused the spawn", [&] { return client.GetSession().GetLastDisconnectReason().has_value() && serverReason.has_value(); });
				isActive = false;

				check.Require(client.GetSession().GetLastDisconnectReason() == DisconnectReason::ProtocolError, "not a protocol error");
				check.Require(client.GetSession().GetObjects(Kind::Prop).empty(), "the bad prop was built");
				check.Require(client.GetSession().IsRunning(), "the client session should survive");

				client.GetSession().Stop();
				replicator.reset();
			};

		runCase(false);
		runCase(true);
	}

	void CheckBadPackets(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& honest = check.AddClient(server);

		NetworkOptions options;
		options.SetApplicationVersion(networkSampleVersion);
		options.SetServerKey(*server.GetSession().GetPublicKey());
		std::unique_ptr<NetworkClient> client = NetworkClient::Create(options);
		bool isActive = true;
		check.AddUpdate([&](float deltaTime)
			{
				if (isActive)
					client->Update(deltaTime);
			});

		client->Connect("127.0.0.1", server.GetSession().GetPort());
		check.Wait("the raw client connected", [&] { return client->GetState() == NetworkClientState::Connected; });

		std::optional<NetworkResult<JoinConfirmationPacket>> join;
		const auto sendJoin = [&](const std::string& name)
			{
				join.reset();
				client->SendRequest<JoinConfirmationPacket>(JoinRequestPacket{ name, { 1.0f, 0.0f, 0.0f } },
					[&](const NetworkResult<JoinConfirmationPacket>& result) { join = result; });
				check.Wait("join was answered", [&] { return join.has_value(); });
			};

		sendJoin("bad\nname");
		check.Require(join->rejectionCode == NetworkSampleRejection::BadRequest, "a bad name was accepted");
		sendJoin("raw");
		check.Require(join->IsConfirmed(), "join failed");
		const Entity player = server.GetSession().FindEntity(join->value.player);
		check.Require(!player.IsNull(), "no player for the raw client");
		sendJoin("again");
		check.Require(join->rejectionCode == NetworkSampleRejection::NotAllowed, "a client joined twice");
		check.Run(1.0f);

		const DirectX::XMFLOAT3 before = server.GetPosition(player);
		const float nan = std::numeric_limits<float>::quiet_NaN();
		const std::uint32_t ignored = server.GetSession().GetCounters().ignoredPackets;

		client->Send(PlayerInputPacket{ 10, nan, 0.0f, 0.0f, 0 });
		client->Send(PlayerInputPacket{ 11, 50.0f, 0.0f, 0.0f, 0 });
		client->Send(PlayerInputPacket{ 12, 0.0f, 0.0f, std::numeric_limits<float>::infinity(), 0 });
		client->Send(ChatPacket{ serverMachineId, "" });
		client->Send(ChatPacket{ serverMachineId, std::string(maxSampleChatLength + 1, 'x') });
		client->Send(ChatPacket{ serverMachineId, "a\tb" });
		client->Send(EffectPacket{ static_cast<NetworkSampleEffectKind>(200), NetworkSampleSound::Beep, {}, {} });
		client->Send(EffectPacket{ NetworkSampleEffectKind::Shot, NetworkSampleSound::Beep, {}, {} });
		client->Send(EffectPacket{ NetworkSampleEffectKind::Marker, NetworkSampleSound::Beep, {}, { nan, 0.0f, 0.0f } });
		client->Send(HighlightPacket{});

		check.Wait("all bad packets were ignored", [&] { return server.GetSession().GetCounters().ignoredPackets >= ignored + 10; });

		// an older input than the last one
		client->Send(PlayerInputPacket{ 20, 0.0f, 0.0f, 0.0f, 0 });
		client->Send(PlayerInputPacket{ 19, 1.0f, 0.0f, 0.0f, 0 });
		check.Wait("the old input was noticed", [&] { return server.GetSession().GetCounters().oldInputs == 1; });

		std::optional<std::uint32_t> code;
		const auto onResult = [&](const auto& result) { code = result.IsConfirmed() ? 0 : result.rejectionCode; };
		const auto waitCode = [&](std::uint32_t expected, const std::string& what)
			{
				check.Wait(what + " was answered", [&] { return code.has_value(); });
				check.Require(*code == expected, what + " got the code " + std::to_string(*code));
				code.reset();
			};

		SpawnRequestPacket spawn;
		spawn.data.size = { nan, 1.0f, 1.0f };
		client->SendRequest<SpawnConfirmationPacket>(spawn, onResult);
		waitCode(NetworkSampleRejection::BadRequest, "a spawn with a bad size");
		spawn.data.size = { 0.5f, 0.5f, 0.5f };
		spawn.data.kind = Kind::Projectile;
		client->SendRequest<SpawnConfirmationPacket>(spawn, onResult);
		waitCode(NetworkSampleRejection::BadRequest, "a spawn of a projectile");
		spawn.data.kind = Kind::Prop;
		spawn.position = { 1e8f, 0.0f, 0.0f };
		client->SendRequest<SpawnConfirmationPacket>(spawn, onResult);
		waitCode(NetworkSampleRejection::BadRequest, "a spawn far away");
		client->SendRequest<TeleportConfirmationPacket>(TeleportRequestPacket{ { nan, 0.0f, 0.0f } }, onResult);
		waitCode(NetworkSampleRejection::BadRequest, "a teleport to NaN");
		client->SendRequest<PushConfirmationPacket>(PushRequestPacket{}, onResult);
		waitCode(NetworkSampleRejection::BadRequest, "a push without direction");
		client->SendRequest<RemoveConfirmationPacket>(RemoveRequestPacket{ server.GetSession().GetId(honest.GetSession().GetLocalPlayer()) }, onResult);
		waitCode(NetworkSampleRejection::NotAllowed, "removing a foreign entity");

		for (int i = 0; i < 300; i++)
			client->Send(ChatPacket{ {}, "flood" });

		check.Run(0.5f);
		const std::size_t chats = server.GetSession().GetChat().size();
		check.Require(chats >= 60 && chats <= 90, "the rate limit of chat is wrong: " + std::to_string(chats));

		check.Require(client->GetState() == NetworkClientState::Connected, "bad values must not close the connection");
		check.Require(server.GetSession().IsRunning() && GetDistance(server.GetPosition(player), before) < 0.2f, "bad values moved the player");
		check.Require(honest.GetSession().IsReady(), "the other client was disturbed");
		isActive = false;
	}

	void CheckLift(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleCheckMachine& client = check.AddClient(server);

		check.Require(server.GetSession().GetObjects(Kind::Lift).size() == 1 && client.GetSession().GetObjects(Kind::Lift).size() == 1, "no lift");

		const Entity lift = server.GetSession().GetObjects(Kind::Lift).front();
		const Entity replica = client.GetSession().GetObjects(Kind::Lift).front();
		const float start = client.GetPosition(replica).y;

		check.Wait("the lift moves on the client", [&] { return std::abs(client.GetPosition(replica).y - start) > 0.5f; });

		for (int i = 0; i < 60; i++)
		{
			check.Step();
			check.Require(std::abs(client.GetPosition(replica).y - server.GetPosition(lift).y) < 0.5f, "the replica of the lift is far off");
		}
	}

	class EventVisuals : public NetworkSampleVisuals
	{
	public:
		virtual void OnEffect(NetworkSampleEffectKind kind, const DirectX::XMFLOAT3&, NetworkSampleSound, MachineId sender) override
		{
			if (kind == NetworkSampleEffectKind::Marker)
			{
				markers++;
				markerSender = sender;
			}
		}

		virtual void OnHighlight(Entity) override
		{
			highlights++;
		}

		unsigned int markers = 0;
		unsigned int highlights = 0;
		MachineId markerSender;
	};

	void CheckEffects(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		EventVisuals firstVisuals;
		EventVisuals secondVisuals;
		NetworkSampleCheckMachine& first = check.AddClient(server, {}, &firstVisuals);
		NetworkSampleCheckMachine& second = check.AddClient(server, {}, &secondVisuals);

		check.Wait("both see both", [&] { return first.GetSession().GetPlayers().size() == 2 && second.GetSession().GetPlayers().size() == 2; });

		first.GetSession().SendEffect(NetworkSampleEffectKind::Marker, { 1.0f, 1.0f, 1.0f });
		check.Wait("the marker arrived", [&] { return secondVisuals.markers == 1 && server.GetSession().GetCounters().effects == 1; });
		check.Require(secondVisuals.markerSender == first.GetSession().GetMachineId(), "wrong sender of the marker");

		first.GetSession().SendHighlight(first.GetSession().GetLocalPlayer());
		check.Wait("the highlight arrived", [&] { return secondVisuals.highlights == 1 && server.GetSession().GetCounters().highlights == 1; });
		check.Run(0.3f);
		check.Require(firstVisuals.markers == 1 && firstVisuals.highlights == 1, "the sender got its own events twice");
	}

	void CheckBot(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		NetworkSampleSessionOptions options;
		options.isBot = true;
		NetworkSampleCheckMachine& bot = check.AddClient(server, options);

		const Entity player = server.GetSession().FindEntity(bot.GetSession().GetId(bot.GetSession().GetLocalPlayer()));
		const DirectX::XMFLOAT3 start = server.GetPosition(player);

		check.Wait("the bot walks and shoots", [&]
			{
				return GetDistance(server.GetPosition(player), start) > 2.0f && server.GetSession().GetCounters().shots >= 2;
			});
	}

	void CheckOffline(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& machine = check.AddMachine();
		NetworkSampleSession& session = machine.GetSession();

		check.Require(session.Start({}), "offline did not start");
		check.Wait("there is a player", [&] { return !session.GetLocalPlayer().IsNull(); });
		check.Run(1.0f);

		// without a session entities have no ids
		check.Require(check.WaitRequest(machine, session.Spawn(MakeProp({ 0.0f, 1.0f, 0.0f }))).state == State::Confirmed, "no spawn");
		check.Require(session.GetObjects(Kind::Prop).size() == 1, "the prop is not there");
		const Entity prop = session.GetObjects(Kind::Prop).front();
		check.Require(check.WaitRequest(machine, session.Teleport({ 0.0f, 1.0f, -3.0f })).state == State::Confirmed, "no teleport");
		check.Run(0.5f);
		const NetworkSampleRequestInfo push = check.WaitRequest(machine, session.Push({ 0.0f, -0.1f, 1.0f }));
		check.Require(push.state == State::Confirmed && push.text == "hit", "the push missed");
		check.Require(session.SendChat("alone") && session.GetChat().size() == 1, "no chat");
		check.Require(check.WaitRequest(machine, session.Remove(prop)).state == State::Confirmed, "no removal");
		check.Require(!session.SendBlob(10), "a blob was sent without anyone");

		session.Stop();
		check.Run(0.1f);
		check.Require(CountObjects(machine) == 0, "objects are left");
	}

	std::shared_ptr<AudioClip> CreateToneClip(AudioSystem& audio, float seconds)
	{
		constexpr unsigned int sampleRate = 48000;
		std::vector<float> samples(static_cast<std::size_t>(seconds * static_cast<float>(sampleRate)));

		for (std::size_t i = 0; i < samples.size(); i++)
			samples[i] = 0.5f * std::sin(2.0f * _pi * 440.0f * static_cast<float>(i) / static_cast<float>(sampleRate));

		return audio.CreateClip(samples, 1, sampleRate);
	}

	// gives speakers a looping sound and plays one shots
	class SoundVisuals : public NetworkSampleVisuals
	{
	public:
		virtual void OnEntityCreated(Scene& scene, Entity entity, const NetworkSampleObject& object) override
		{
			if (pAudio == nullptr || object.kind != Kind::Speaker)
				return;

			AudioSourceDescription description;
			description.isLooping = true;
			scene.AddAudioSource(entity, *pAudio, CreateToneClip(*pAudio, 0.5f), description).source->Play();
		}

		virtual void OnEffect(NetworkSampleEffectKind kind, const DirectX::XMFLOAT3& position, NetworkSampleSound, MachineId) override
		{
			if (pAudio == nullptr || kind != NetworkSampleEffectKind::Sound)
				return;

			pAudio->PlayOneShot(CreateToneClip(*pAudio, 0.3f), {}, { position });
		}

		AudioSystem* pAudio = nullptr;
	};

	void CheckAudio(NetworkSampleCheck& check)
	{
		NetworkSampleCheckMachine& server = check.AddServer();
		SoundVisuals visuals;
		NetworkSampleCheckMachine& client = check.AddClient(server, {}, &visuals);
		visuals.pAudio = &client.GetAudio();

		// pulls the sound, loudest sample since the last reset
		float peak = 0.0f;
		std::vector<float> samples(1600);
		check.AddUpdate([&](float)
			{
				client.GetAudio().Render(samples);

				for (const float sample : samples)
					peak = (std::max)(peak, std::abs(sample));
			});

		check.Run(0.5f);
		check.Require(peak < 0.001f, "sound before there is a speaker");

		NetworkSampleSpawnDescription speaker = MakeProp({ 0.0f, 1.0f, 2.0f });
		speaker.kind = Kind::Speaker;
		const Entity onServer = SpawnOn(check, server, speaker);

		check.Wait("the speaker is heard", [&] { return peak > 0.01f; });

		server.GetScene().DestroyEntity(onServer);
		check.Wait("the speaker is gone", [&] { return client.GetSession().GetObjects(Kind::Speaker).empty(); });
		check.Run(2.0f);
		peak = 0.0f;
		check.Run(0.5f);
		check.Require(peak < 0.001f, "sound after the speaker was removed: " + std::to_string(peak));

		server.GetSession().SendEffect(NetworkSampleEffectKind::Sound, { 1.0f, 1.0f, 1.0f });
		check.Wait("the one shot is heard", [&] { return peak > 0.01f; });
		visuals.pAudio = nullptr;
	}

	void CheckBadNetwork(NetworkSampleCheck& check)
	{
		NetworkSimulation simulation;
		simulation.loss = 0.1f;
		simulation.duplication = 0.05f;
		simulation.latency = 0.08f;
		simulation.jitter = 0.02f;
		simulation.seed = 7;

		NetworkSampleSessionOptions options;
		options.network.SetSimulation(simulation);

		NetworkSampleCheckMachine& server = check.AddServer(options);
		NetworkSampleCheckMachine& client = check.AddClient(server, options);

		constexpr int count = 40;

		for (int i = 0; i < count; i++)
		{
			client.GetSession().SendChat("client " + std::to_string(i));
			server.GetSession().SendChat("server " + std::to_string(i));
			check.Step();
		}

		const auto isComplete = [&](NetworkSampleCheckMachine& machine, const std::string& prefix)
			{
				int next = 0;

				for (const NetworkSampleChatLine& line : machine.GetSession().GetChat())
					if (line.text == prefix + std::to_string(next))
						next++;
					else if (line.text.starts_with(prefix))
						return false;

				return next == count;
			};

		check.Wait("the chat of the client is complete and in order", [&] { return isComplete(server, "client "); }, 15.0f);
		check.Wait("the chat of the server is complete and in order", [&] { return isComplete(client, "server "); }, 15.0f);

		std::vector<Entity> props;

		for (int i = 0; i < 5; i++)
			props.push_back(SpawnOn(check, server, MakeProp({ -4.0f + 2.0f * static_cast<float>(i), 2.0f, 3.0f })));

		check.Wait("the props lie still", [&] { return std::all_of(props.begin(), props.end(), [&](Entity prop) { return IsResting(server, prop); }); }, 20.0f);
		check.Wait("replicas converge", [&] { return IsConverged(server, client, 0.15f); }, 15.0f);

		const NetworkStatistics statistics = client.GetSession().GetConnections().front().statistics;
		check.Require(statistics.roundTripTime >= 0.12f, "the latency is not in the ping: " + std::to_string(statistics.roundTripTime));
	}
}

void AddNetworkSampleSceneChecks(std::vector<NetworkSampleCheckCase>& checks)
{
	checks.insert(checks.end(), {
		{ "replication to a late joiner", &CheckLateJoiner },
		{ "replication positions converge", &CheckConverge },
		{ "replication of removal", &CheckRemoval },
		{ "replication of near entities only", &CheckVisibleDistance },
		{ "replication stops and destroyed entities", &CheckStopReplicating },
		{ "replication of a teleport snaps", &CheckTeleport },
		{ "replication of an attached object", &CheckAttachment },
		{ "replicas are removed when a session stops", &CheckSessionStops },
		{ "start and stop ten times", &CheckStartStop },
		{ "input moves a player", &CheckMovement },
		{ "push", &CheckPush },
		{ "projectile hits a prop", &CheckProjectile },
		{ "spawn limits", &CheckLimits },
		{ "bad spawn data is refused", &CheckBadSpawn },
		{ "packets with bad values are ignored", &CheckBadPackets },
		{ "lift moves for everyone", &CheckLift },
		{ "effects and highlights are relayed", &CheckEffects },
		{ "bot plays by itself", &CheckBot },
		{ "offline play", &CheckOffline },
		{ "audio plays", &CheckAudio },
		{ "bad network", &CheckBadNetwork } });
}
