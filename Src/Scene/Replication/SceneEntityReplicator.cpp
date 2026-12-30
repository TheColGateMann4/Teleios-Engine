#include "SceneEntityReplicator.h"

#include "Ecs/Registry.h"
#include "Macros/ErrorMacros.h"
#include "Networking/NetworkEngineAccess.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Scene.h"
#include "Scene/Systems/PhysicsSystem.h"

#include <cmath>

namespace
{
	constexpr std::size_t maxSnapshots = 64;
	constexpr double offsetSmoothing = 0.05;
	constexpr double maxOffsetError = 0.5; // larger ones are taken at once
	constexpr std::size_t maxBatchSize = 1200;
	// of positions, scales and sender times, so calculations with them can't overflow
	constexpr float maxValue = 1e9f;

	// FNV-1a
	std::uint32_t HashName(std::string_view name)
	{
		std::uint32_t hash = 2166136261u;

		for (const char character : name)
		{
			hash ^= static_cast<std::uint8_t>(character);
			hash *= 16777619u;
		}

		return hash;
	}

	bool IsSame(const DirectX::XMFLOAT3& left, const DirectX::XMFLOAT3& right)
	{
		return left.x == right.x && left.y == right.y && left.z == right.z;
	}

	bool IsSame(const DirectX::XMFLOAT4& left, const DirectX::XMFLOAT4& right)
	{
		return left.x == right.x && left.y == right.y && left.z == right.z && left.w == right.w;
	}

	// false for numbers which are not finite too
	bool IsInRange(double value)
	{
		return std::abs(value) <= maxValue;
	}

	bool IsInRange(const DirectX::XMFLOAT3& value)
	{
		return IsInRange(value.x) && IsInRange(value.y) && IsInRange(value.z);
	}

	// false for values which can't be used, the rotation is normalized
	bool Validate(ReplicationProtocol::Transform& transform)
	{
		DirectX::XMFLOAT4& rotation = transform.rotation;

		const double lengthSquared = static_cast<double>(rotation.x) * rotation.x + static_cast<double>(rotation.y) * rotation.y
			+ static_cast<double>(rotation.z) * rotation.z + static_cast<double>(rotation.w) * rotation.w;

		if (!IsInRange(transform.position) || !IsInRange(transform.scale) || !std::isfinite(lengthSquared) || lengthSquared < 1e-12)
			return false;

		// ones which are normalized already are left as they are, so they arrive exactly
		if (std::abs(lengthSquared - 1.0) > 1e-5)
		{
			const double inverseLength = 1.0 / std::sqrt(lengthSquared);

			rotation = { static_cast<float>(rotation.x * inverseLength), static_cast<float>(rotation.y * inverseLength),
				static_cast<float>(rotation.z * inverseLength), static_cast<float>(rotation.w * inverseLength) };
		}

		return true;
	}

	float GetDistance(const DirectX::XMFLOAT3& from, const DirectX::XMFLOAT3& to)
	{
		return DirectX::XMVectorGetX(DirectX::XMVector3Length(DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&to), DirectX::XMLoadFloat3(&from))));
	}
}

SceneEntityReplicator::SceneEntityReplicator(Scene& scene, NetworkEndpoint& endpoint, const EntityReplicatorOptions& options)
	:
	m_scene(scene),
	m_endpoint(endpoint),
	m_options(options),
	m_sinceTick(options.GetSendInterval())
{
	THROW_OBJECT_STATE_ERROR_IF("Network endpoint already has an entity replicator", !NetworkEngineAccess::Claim(m_endpoint));

	SetHandler(&SceneEntityReplicator::HandleSpawn);
	SetHandler(&SceneEntityReplicator::HandleDespawn);
	SetHandler(&SceneEntityReplicator::HandleStates);
}

SceneEntityReplicator::~SceneEntityReplicator()
{
	NetworkEngineAccess::SetHandler(m_endpoint, ReplicationProtocol::Spawn::packetId, {});
	NetworkEngineAccess::SetHandler(m_endpoint, ReplicationProtocol::Despawn::packetId, {});
	NetworkEngineAccess::SetHandler(m_endpoint, ReplicationProtocol::States::packetId, {});

	for (auto iterator = m_owned.begin(); iterator != m_owned.end();)
		iterator = RemoveOwned(iterator);

	for (auto& [connection, remote] : m_remotes)
		DestroyReplicas(remote);

	m_endpoint.Flush();
	NetworkEngineAccess::Release(m_endpoint);
}

void SceneEntityReplicator::RegisterPrefab(std::string_view name, PrefabFunction function)
{
	THROW_INTERNAL_ERROR_IF("Prefab function is empty", !function);

	const bool isAdded = m_prefabs.try_emplace(HashName(name), std::move(function)).second;

	THROW_INTERNAL_ERROR_IF("Prefab was registered already, or its name has the same hash as another one", !isAdded);
}

NetworkEntityId SceneEntityReplicator::Replicate(Entity entity, std::string_view prefab, std::span<const std::byte> data)
{
	THROW_OBJECT_STATE_ERROR_IF("Clients can't own replicated entities", m_endpoint.GetRole() == NetworkRole::Client);
	THROW_OBJECT_STATE_ERROR_IF("Entities can only be replicated in a session", !m_endpoint.GetMachineId());
	THROW_INTERNAL_ERROR_IF("Tried to replicate a destroyed entity", !m_scene.IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Child entities can't be replicated", !m_scene.GetRegistry().Get<HierarchyComponent>(entity).parent.IsNull());
	THROW_OBJECT_STATE_ERROR_IF("Entity is replicated already", m_ids.contains(entity));
	THROW_INTERNAL_ERROR_IF("Spawn data is too large", data.size() > m_options.GetMaxSpawnDataSize());

	const std::uint32_t hash = HashName(prefab);
	THROW_INTERNAL_ERROR_IF("Prefab was not registered", !m_prefabs.contains(hash));

	std::optional<ReplicationProtocol::Transform> transform = GetTransform(entity);
	THROW_INTERNAL_ERROR_IF("Position and scale of a replicated entity have to be finite and at most 1e9, its rotation usable", !transform.has_value());

	const std::uint32_t index = NetworkEngineAccess::GetNextNumber(m_endpoint);

	Owned& owned = m_owned[index];
	owned.entity = entity;
	owned.prefab = hash;
	owned.data.assign(data.begin(), data.end());
	owned.sent = *transform;
	owned.reliableScale = transform->scale;

	const NetworkEntityId id{ m_endpoint.GetMachineId(), index };
	m_ids[entity] = id;

	return id;
}

void SceneEntityReplicator::StopReplicating(Entity entity)
{
	const auto id = m_ids.find(entity);

	if (id == m_ids.end())
		return;

	const auto iterator = m_owned.find(id->second.index);

	// a replica may have the same index as an owned one
	if (iterator != m_owned.end() && iterator->second.entity == entity)
	{
		RemoveOwned(iterator);
		m_endpoint.Flush();
	}
}

void SceneEntityReplicator::Update(float deltaTime)
{
	m_time += deltaTime;
	m_sinceTick += deltaTime;

	UpdateOwned();
	UpdateConnections();
	SendNewSpawns();

	const float interval = m_options.GetSendInterval();

	if (m_sinceTick >= interval)
	{
		m_sinceTick = std::fmod(m_sinceTick, interval);
		SendStates();
	}

	UpdateReplicas();

	if (m_hasSent)
	{
		m_hasSent = false;
		m_endpoint.Flush();
	}
}

Entity SceneEntityReplicator::FindEntity(NetworkEntityId id) const
{
	if (id.IsNull())
		return {};

	if (id.machine == m_endpoint.GetMachineId())
	{
		const auto iterator = m_owned.find(id.index);

		if (iterator != m_owned.end() && m_scene.IsAlive(iterator->second.entity))
			return iterator->second.entity;
	}

	for (const auto& [connection, remote] : m_remotes)
	{
		if (m_endpoint.GetMachineId(connection) != id.machine)
			continue;

		const auto iterator = remote.replicas.find(id.index);

		if (iterator != remote.replicas.end() && m_scene.IsAlive(iterator->second.entity))
			return iterator->second.entity;
	}

	return {};
}

NetworkEntityId SceneEntityReplicator::GetId(Entity entity) const
{
	const auto iterator = m_ids.find(entity);

	return iterator != m_ids.end() && m_scene.IsAlive(entity) ? iterator->second : NetworkEntityId{};
}

bool SceneEntityReplicator::IsOwned(Entity entity) const
{
	const NetworkEntityId id = GetId(entity);
	const auto iterator = m_owned.find(id.index);

	return !id.IsNull() && iterator != m_owned.end() && iterator->second.entity == entity;
}

void SceneEntityReplicator::UpdateOwned()
{
	const MachineId machine = m_endpoint.GetMachineId();

	for (auto iterator = m_owned.begin(); iterator != m_owned.end();)
	{
		const Entity entity = iterator->second.entity;

		// ids belong to a session, and a child has no transform in the world
		if (!m_scene.IsAlive(entity) || m_ids.at(entity).machine != machine
			|| !m_scene.GetRegistry().Get<HierarchyComponent>(entity).parent.IsNull())
			iterator = RemoveOwned(iterator);
		else
			++iterator;
	}
}

void SceneEntityReplicator::UpdateConnections()
{
	const std::vector<ConnectionId>& connections = m_endpoint.GetConnections();

	for (auto iterator = m_remotes.begin(); iterator != m_remotes.end();)
	{
		if (std::find(connections.begin(), connections.end(), iterator->first) != connections.end())
		{
			++iterator;
			continue;
		}

		DestroyReplicas(iterator->second);
		iterator = m_remotes.erase(iterator);
	}

	for (const ConnectionId connection : connections)
	{
		// one which sent something already is known, but was told nothing yet
		Remote& remote = m_remotes[connection];

		if (remote.knowsOwned)
			continue;

		remote.knowsOwned = true;

		for (const auto& [index, owned] : m_owned)
			if (!owned.isNew)
				SendSpawn(connection, index, owned);
	}
}

void SceneEntityReplicator::SendNewSpawns()
{
	for (auto& [index, owned] : m_owned)
	{
		if (!owned.isNew)
			continue;

		// it may have been moved since Replicate
		if (const auto transform = GetTransform(owned.entity))
		{
			owned.sent = *transform;
			owned.reliableScale = transform->scale;
		}

		owned.isNew = false;

		for (const auto& [connection, remote] : m_remotes)
			if (remote.knowsOwned)
				SendSpawn(connection, index, owned);
	}
}

void SceneEntityReplicator::SendStates()
{
	std::vector<ReplicationProtocol::State> moving;
	std::vector<ReplicationProtocol::State> resting;

	for (auto& [index, owned] : m_owned)
	{
		const auto transform = GetTransform(owned.entity);

		// not finite or too large values are not sent, others would not accept them
		if (!transform)
			continue;

		const bool isChanged = !IsSame(transform->position, owned.sent.position)
			|| !IsSame(transform->rotation, owned.sent.rotation)
			|| !IsSame(transform->scale, owned.sent.scale);

		if (!isChanged && owned.isResting)
			continue;

		owned.sent = *transform;
		owned.isResting = !isChanged;
		owned.isScaleDirty = owned.isScaleDirty || !IsSame(transform->scale, owned.reliableScale);

		ReplicationProtocol::State state;
		state.index = index;
		state.sequence = ++owned.sequence;
		state.isResting = !isChanged;
		state.hasScale = state.isResting || owned.isScaleDirty;
		state.transform = *transform;

		if (state.isResting)
		{
			owned.reliableScale = transform->scale;
			owned.isScaleDirty = false;
			resting.push_back(state);
		}
		else
			moving.push_back(state);
	}

	SendBatches(moving, NetworkDelivery::Unreliable);
	SendBatches(resting, NetworkDelivery::Reliable);
}

void SceneEntityReplicator::SendBatches(const std::vector<ReplicationProtocol::State>& states, NetworkDelivery delivery)
{
	if (states.empty())
		return;

	const std::size_t size = (std::min)(m_endpoint.GetMaxUnreliableSize(), maxBatchSize);
	const std::size_t space = size > ReplicationProtocol::States::headerSize ? size - ReplicationProtocol::States::headerSize : 0;
	const std::size_t perBatch = (std::max)(space / ReplicationProtocol::States::maxStateSize, std::size_t{ 1 });

	for (std::size_t first = 0; first < states.size(); first += perBatch)
	{
		ReplicationProtocol::States packet;
		packet.machine = m_endpoint.GetMachineId();
		packet.time = m_time;
		const std::size_t end = (std::min)(first + perBatch, states.size());
		packet.states.assign(states.begin() + static_cast<std::ptrdiff_t>(first), states.begin() + static_cast<std::ptrdiff_t>(end));

		PacketWriter writer;
		packet.Write(writer);

		for (const auto& [connection, remote] : m_remotes)
		{
			if (!remote.knowsOwned)
				continue;

			NetworkEngineAccess::Send(m_endpoint, connection, packet.packetId, writer.GetData(), delivery);
			m_hasSent = true;
		}
	}
}

void SceneEntityReplicator::SendSpawn(ConnectionId connection, std::uint32_t index, const Owned& owned)
{
	ReplicationProtocol::Spawn packet;
	packet.id = m_ids.at(owned.entity);
	packet.prefab = owned.prefab;
	packet.sequence = owned.sequence;
	packet.time = m_time;
	packet.isResting = owned.isResting;
	packet.transform = GetTransform(owned.entity).value_or(owned.sent);
	packet.data = owned.data;

	PacketWriter writer;
	packet.Write(writer);
	NetworkEngineAccess::Send(m_endpoint, connection, packet.packetId, writer.GetData(), NetworkDelivery::Reliable);
	m_hasSent = true;
}

void SceneEntityReplicator::SendDespawn(std::uint32_t index)
{
	const Entity entity = m_owned.at(index).entity;

	ReplicationProtocol::Despawn packet;
	packet.id = m_ids.at(entity);

	PacketWriter writer;
	packet.Write(writer);

	for (const auto& [connection, remote] : m_remotes)
	{
		if (!remote.knowsOwned)
			continue;

		NetworkEngineAccess::Send(m_endpoint, connection, packet.packetId, writer.GetData(), NetworkDelivery::Reliable);
		m_hasSent = true;
	}
}

std::map<std::uint32_t, SceneEntityReplicator::Owned>::iterator SceneEntityReplicator::RemoveOwned(std::map<std::uint32_t, Owned>::iterator iterator)
{
	if (!iterator->second.isNew)
		SendDespawn(iterator->first);

	m_ids.erase(iterator->second.entity);

	return m_owned.erase(iterator);
}

std::optional<ReplicationProtocol::Transform> SceneEntityReplicator::GetTransform(Entity entity) const
{
	const TransformComponent& component = m_scene.GetRegistry().Get<TransformComponent>(entity);

	ReplicationProtocol::Transform transform;
	transform.position = component.GetPosition();
	DirectX::XMStoreFloat4(&transform.rotation, component.GetQuaternionRotation());
	transform.scale = component.GetScale();

	if (!Validate(transform))
		return std::nullopt;

	return transform;
}

template<typename T>
void SceneEntityReplicator::SetHandler(void (SceneEntityReplicator::*handler)(ConnectionId, const T&))
{
	NetworkEngineAccess::SetHandler(m_endpoint, T::packetId, [this, handler](ConnectionId connection, std::span<const std::byte> body)
		{
			PacketReader reader(body);
			T packet;
			packet.Read(reader);

			if (!reader.IsValid() || !reader.IsAtEnd())
				return false;

			(this->*handler)(connection, packet);
			return true;
		});
}

bool SceneEntityReplicator::CheckSender(ConnectionId connection, MachineId machine)
{
	if (m_endpoint.GetRole() == NetworkRole::Server)
	{
		Fail(connection, "clients can't own replicated entities");
		return false;
	}

	if (!machine || machine != m_endpoint.GetMachineId(connection))
	{
		Fail(connection, "received a message about an entity of another owner");
		return false;
	}

	return true;
}

void SceneEntityReplicator::Fail(ConnectionId connection, const std::string& text)
{
	// replicas go with the connection, in the next Update
	NetworkEngineAccess::Fail(m_endpoint, connection, text);
}

void SceneEntityReplicator::HandleSpawn(ConnectionId connection, const ReplicationProtocol::Spawn& spawn)
{
	if (!CheckSender(connection, spawn.id.machine))
		return;

	ReplicationProtocol::Transform transform = spawn.transform;

	if (spawn.id.IsNull() || !IsInRange(spawn.time) || !Validate(transform))
		return Fail(connection, "received a bad spawn");

	if (spawn.data.size() > m_options.GetMaxSpawnDataSize())
		return Fail(connection, "received too much spawn data");

	Remote& remote = m_remotes[connection];

	if (remote.replicas.contains(spawn.id.index))
		return Fail(connection, "received a spawn id twice");

	if (remote.replicas.size() >= m_options.GetMaxRemoteEntities())
		return Fail(connection, "received too many entities");

	const auto prefab = m_prefabs.find(spawn.prefab);

	if (prefab == m_prefabs.end())
		return Fail(connection, "received a spawn of an unknown prefab");

	// known before the prefab runs, so a failing one leaves a dropped replica
	Replica& replica = remote.replicas[spawn.id.index];
	replica.sequence = spawn.sequence;
	replica.scaleSequence = spawn.sequence;
	replica.applied = transform;
	replica.snapshots.push_back({ spawn.time, transform, spawn.isResting, false });
	SampleTime(remote, spawn.time, false);

	NetworkSpawn description;
	description.id = spawn.id;
	description.owner = spawn.id.machine;
	description.position = transform.position;
	description.rotation = transform.rotation;
	description.scale = transform.scale;
	description.data = spawn.data;

	const Entity entity = prefab->second(m_scene, description);

	// the replica stays dropped until the connection is gone
	if (entity.IsNull())
		return Fail(connection, "the application refused a spawn");

	THROW_INTERNAL_ERROR_IF("Prefab of a replicated entity returned a dead entity", !m_scene.IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Prefab returned an entity which is replicated already", m_ids.contains(entity));

	Registry& registry = m_scene.GetRegistry();
	const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity);
	const bool isDynamic = physics != nullptr && physics->body->GetMotionType() == PhysicsMotionType::Dynamic;
	const bool isChild = !registry.Get<HierarchyComponent>(entity).parent.IsNull();

	if (isDynamic || isChild)
		m_scene.DestroyEntity(entity);

	THROW_OBJECT_STATE_ERROR_IF("Prefab of a replicated entity can't give it a dynamic body, use a kinematic one", isDynamic);
	THROW_OBJECT_STATE_ERROR_IF("Prefab of a replicated entity can't give it a parent", isChild);

	replica.entity = entity;
	m_ids[entity] = spawn.id;

	registry.Get<TransformComponent>(entity).SetScale(transform.scale);

	if (physics != nullptr)
		PhysicsSystem::Teleport(registry, entity, transform.position, transform.rotation);
	else
	{
		TransformComponent& component = registry.Get<TransformComponent>(entity);
		component.SetPosition(transform.position);
		component.SetQuaternionRotation(DirectX::XMLoadFloat4(&transform.rotation));
	}
}

void SceneEntityReplicator::HandleDespawn(ConnectionId connection, const ReplicationProtocol::Despawn& despawn)
{
	if (!CheckSender(connection, despawn.id.machine))
		return;

	Remote& remote = m_remotes[connection];
	const auto iterator = remote.replicas.find(despawn.id.index);

	if (iterator == remote.replicas.end())
		return;

	DestroyReplica(iterator->second);
	remote.replicas.erase(iterator);
}

void SceneEntityReplicator::HandleStates(ConnectionId connection, const ReplicationProtocol::States& packet)
{
	if (!CheckSender(connection, packet.machine))
		return;

	if (!IsInRange(packet.time))
		return Fail(connection, "received a bad transform");

	std::vector<ReplicationProtocol::State> states = packet.states;

	for (ReplicationProtocol::State& state : states)
		if (!Validate(state.transform))
			return Fail(connection, "received a bad transform");

	Remote& remote = m_remotes[connection];

	// resting ones may have waited for a resend
	const bool isMoving = std::any_of(states.begin(), states.end(), [](const auto& state) { return !state.isResting; });
	SampleTime(remote, packet.time, isMoving);

	for (const ReplicationProtocol::State& state : states)
	{
		const auto iterator = remote.replicas.find(state.index);

		if (iterator == remote.replicas.end())
			continue;

		Replica& replica = iterator->second;

		// wrap safe
		const bool isNewScale = state.hasScale && static_cast<std::int32_t>(state.sequence - replica.scaleSequence) > 0;

		if (isNewScale)
			replica.scaleSequence = state.sequence;

		if (static_cast<std::int32_t>(state.sequence - replica.sequence) <= 0)
		{
			// a late one may still be the only one with the scale
			if (isNewScale)
				replica.snapshots.back().transform.scale = state.transform.scale;

			continue;
		}

		replica.sequence = state.sequence;

		Snapshot snapshot{ packet.time, state.transform, state.isResting, false };

		if (!isNewScale)
			snapshot.transform.scale = replica.snapshots.back().transform.scale;

		AddSnapshot(replica, snapshot);
	}
}

void SceneEntityReplicator::SampleTime(Remote& remote, double senderTime, bool isPreferred)
{
	if (remote.timeOffset && !isPreferred)
		return;

	const double sample = m_time - senderTime;

	if (!remote.timeOffset || std::abs(sample - *remote.timeOffset) > maxOffsetError)
	{
		// another clock, for example of a new replicator, so its time may also go back
		remote.timeOffset = sample;
		remote.renderTime.reset();
	}
	else
		*remote.timeOffset += (sample - *remote.timeOffset) * offsetSmoothing;
}

void SceneEntityReplicator::AddSnapshot(Replica& replica, Snapshot snapshot)
{
	const Snapshot newest = replica.snapshots.back();

	if (snapshot.time <= newest.time)
		return;

	// movement which starts again must not be stretched over the pause
	if (newest.isResting && snapshot.time - newest.time > m_options.GetSendInterval())
	{
		Snapshot resting = newest;
		resting.time = snapshot.time - m_options.GetSendInterval();
		resting.isSnap = false;
		replica.snapshots.push_back(resting);
	}

	snapshot.isSnap = GetDistance(replica.snapshots.back().transform.position, snapshot.transform.position) > m_options.GetSnapDistance();
	replica.snapshots.push_back(snapshot);

	while (replica.snapshots.size() > maxSnapshots)
		replica.snapshots.pop_front();
}

void SceneEntityReplicator::UpdateReplicas()
{
	for (auto& [connection, remote] : m_remotes)
	{
		if (!remote.timeOffset)
			continue;

		const double target = m_time - *remote.timeOffset - m_options.GetInterpolationDelay();
		const double renderTime = remote.renderTime ? (std::max)(*remote.renderTime, target) : target;
		remote.renderTime = renderTime;

		for (auto& [index, replica] : remote.replicas)
		{
			if (replica.entity.IsNull())
				continue;

			// destroyed by the application, later messages about it are ignored
			if (!m_scene.IsAlive(replica.entity))
			{
				m_ids.erase(replica.entity);
				replica.entity = {};
				continue;
			}

			std::deque<Snapshot>& snapshots = replica.snapshots;
			bool isTeleport = false;

			while (snapshots.size() > 1 && snapshots[1].time <= renderTime)
			{
				snapshots.pop_front();
				isTeleport = isTeleport || snapshots.front().isSnap;
			}

			ReplicationProtocol::Transform transform = snapshots.front().transform;

			if (snapshots.size() > 1 && renderTime > snapshots[0].time && !snapshots[1].isSnap)
			{
				const ReplicationProtocol::Transform& next = snapshots[1].transform;
				const float alpha = static_cast<float>((renderTime - snapshots[0].time) / (snapshots[1].time - snapshots[0].time));

				// equal values are kept as they are, so rounding does not move them
				if (!IsSame(transform.position, next.position))
					DirectX::XMStoreFloat3(&transform.position, DirectX::XMVectorLerp(DirectX::XMLoadFloat3(&transform.position), DirectX::XMLoadFloat3(&next.position), alpha));

				if (!IsSame(transform.rotation, next.rotation))
					DirectX::XMStoreFloat4(&transform.rotation, DirectX::XMQuaternionSlerp(DirectX::XMLoadFloat4(&transform.rotation), DirectX::XMLoadFloat4(&next.rotation), alpha));

				if (!IsSame(transform.scale, next.scale))
					DirectX::XMStoreFloat3(&transform.scale, DirectX::XMVectorLerp(DirectX::XMLoadFloat3(&transform.scale), DirectX::XMLoadFloat3(&next.scale), alpha));
			}

			Apply(replica, transform, isTeleport);
		}
	}
}

void SceneEntityReplicator::Apply(Replica& replica, const ReplicationProtocol::Transform& transform, bool isTeleport)
{
	Registry& registry = m_scene.GetRegistry();
	TransformComponent& component = registry.Get<TransformComponent>(replica.entity);
	const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(replica.entity);

	if (!IsSame(component.GetScale(), transform.scale))
		component.SetScale(transform.scale);

	if (physics != nullptr)
	{
		// the transform of a kinematic body is left to physics
		if (!isTeleport && IsSame(replica.applied.position, transform.position) && IsSame(replica.applied.rotation, transform.rotation))
			return;

		replica.applied = transform;

		// a static body does not drive its entity, so both are moved
		if (isTeleport || physics->body->GetMotionType() != PhysicsMotionType::Kinematic)
			PhysicsSystem::Teleport(registry, replica.entity, transform.position, transform.rotation);
		else
			physics->body->SetKinematicTarget(transform.position, transform.rotation);

		return;
	}

	if (!IsSame(component.GetPosition(), transform.position))
		component.SetPosition(transform.position);

	DirectX::XMFLOAT4 rotation;
	DirectX::XMStoreFloat4(&rotation, component.GetQuaternionRotation());

	if (!IsSame(rotation, transform.rotation))
		component.SetQuaternionRotation(DirectX::XMLoadFloat4(&transform.rotation));
}

void SceneEntityReplicator::DestroyReplica(Replica& replica)
{
	if (replica.entity.IsNull())
		return;

	m_ids.erase(replica.entity);
	m_scene.DestroyEntity(replica.entity);
	replica.entity = {};
}

void SceneEntityReplicator::DestroyReplicas(Remote& remote)
{
	for (auto& [index, replica] : remote.replicas)
		DestroyReplica(replica);
}
