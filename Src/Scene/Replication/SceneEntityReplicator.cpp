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
#include <numeric>
#include <tuple>

namespace
{
	constexpr std::size_t maxSnapshots = 64;
	constexpr double offsetSmoothing = 0.05;
	constexpr double maxOffsetError = 0.5; // larger ones are taken at once
	constexpr std::size_t maxBatchSize = 1200;
	// of positions, scales and sender times, so calculations with them can't overflow
	constexpr float maxValue = 1e9f;

	// true while it lives, also when an exception leaves the scope
	struct FlagScope
	{
		explicit FlagScope(bool& flag_) : flag(flag_) { flag = true; }
		FlagScope(const FlagScope&) = delete;
		FlagScope& operator=(const FlagScope&) = delete;
		~FlagScope() { flag = false; }

		bool& flag;
	};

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
	m_sinceTick(options.GetSendInterval()),
	m_relevance(options.GetVisibleDistance(), options.GetLeaveMargin(), options.GetRelevanceInterval())
{
	THROW_OBJECT_STATE_ERROR_IF("Network endpoint already has an entity replicator", !NetworkEngineAccess::Claim(m_endpoint));

	SetHandler(&SceneEntityReplicator::HandleSpawn);
	SetHandler(&SceneEntityReplicator::HandleDespawn);
	SetHandler(&SceneEntityReplicator::HandleStates);
	SetHandler(&SceneEntityReplicator::HandleParent);
}

SceneEntityReplicator::~SceneEntityReplicator()
{
	NetworkEngineAccess::SetHandler(m_endpoint, ReplicationProtocol::Spawn::packetId, {});
	NetworkEngineAccess::SetHandler(m_endpoint, ReplicationProtocol::Despawn::packetId, {});
	NetworkEngineAccess::SetHandler(m_endpoint, ReplicationProtocol::States::packetId, {});
	NetworkEngineAccess::SetHandler(m_endpoint, ReplicationProtocol::Parent::packetId, {});

	for (auto iterator = m_owned.begin(); iterator != m_owned.end();)
		iterator = RemoveOwned(iterator);

	for (auto& [connection, remote] : m_remotes)
		DestroyReplicas(remote);

	m_endpoint.Flush();
	NetworkEngineAccess::Release(m_endpoint);
}

void SceneEntityReplicator::RegisterPrefab(std::string_view name, PrefabFunction function)
{
	CheckChange();
	THROW_INTERNAL_ERROR_IF("Prefab function is empty", !function);

	const bool isAdded = m_prefabs.try_emplace(HashName(name), std::move(function)).second;

	THROW_INTERNAL_ERROR_IF("Prefab was registered already, or its name has the same hash as another one", !isAdded);
}

NetworkEntityId SceneEntityReplicator::Replicate(Entity entity, std::string_view prefab, std::span<const std::byte> data)
{
	CheckChange();
	THROW_OBJECT_STATE_ERROR_IF("Clients can't own replicated entities", m_endpoint.GetRole() == NetworkRole::Client);
	THROW_OBJECT_STATE_ERROR_IF("Entities can only be replicated in a session", !m_endpoint.GetMachineId());
	THROW_INTERNAL_ERROR_IF("Tried to replicate a destroyed entity", !m_scene.IsAlive(entity));
	std::uint32_t depth = 0;
	THROW_OBJECT_STATE_ERROR_IF("A child entity can only be replicated if its parents are replicated by this machine, at most 16 deep",
		!FindDepth(entity, {}, depth));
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

	if (m_freeSlots.empty())
	{
		owned.slot = static_cast<std::uint32_t>(m_slots.size());
		m_slots.emplace_back();
	}
	else
	{
		owned.slot = m_freeSlots.back();
		m_freeSlots.pop_back();
	}

	m_slots[owned.slot] = { transform->position, index, &owned };

	if (depth > 0)
		SetOwnedParent(owned, m_ids.at(m_scene.GetRegistry().Get<HierarchyComponent>(entity).parent).index, depth);

	const NetworkEntityId id{ m_endpoint.GetMachineId(), index };
	m_ids[entity] = id;

	return id;
}

void SceneEntityReplicator::StopReplicating(Entity entity)
{
	CheckChange();

	const auto id = m_ids.find(entity);

	if (id == m_ids.end())
		return;

	const auto iterator = m_owned.find(id->second.index);

	// a replica may have the same index as an owned one
	if (iterator == m_owned.end() || iterator->second.entity != entity)
		return;

	const HierarchyComponent* hierarchy = m_scene.GetRegistry().TryGet<HierarchyComponent>(entity);

	// its children go with it, and one which just left it has to be told first
	if (m_childCount > 0 || (hierarchy != nullptr && !hierarchy->children.empty()))
		UpdateOwned(entity);
	else
		RemoveOwned(iterator);

	m_endpoint.Flush();
}

void SceneEntityReplicator::Update(float deltaTime)
{
	CheckChange();

	m_time += deltaTime;
	m_sinceTick += deltaTime;

	RemoveDisconnected();
	UpdateViewers();
	UpdateOwned();
	UpdateConnections();
	UpdateRelevance(deltaTime);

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

void SceneEntityReplicator::RemoveDisconnected()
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
}

void SceneEntityReplicator::UpdateConnections()
{
	for (const ConnectionId connection : m_endpoint.GetConnections())
	{
		// one which sent something already is known, but was told nothing yet
		Remote& remote = m_remotes[connection];

		if (remote.knowsOwned)
			continue;

		remote.knowsOwned = true;
		remote.isDue = false;
		Decide(connection, remote);
	}
}

void SceneEntityReplicator::SendNewSpawns()
{
	m_new.clear();

	for (auto& [index, owned] : m_owned)
	{
		if (!owned.isNew)
			continue;

		Slot& slot = m_slots[owned.slot];

		// it may have been moved since Replicate
		if (const auto transform = GetTransform(owned.entity))
		{
			owned.sent = *transform;
			owned.reliableScale = transform->scale;
			slot.position = transform->position;
		}

		owned.isNew = false;
		slot.isAnnounced = true;
		m_new.push_back(owned.slot);
	}

	if (m_new.empty())
		return;

	for (auto& [connection, remote] : m_remotes)
	{
		if (!remote.knowsOwned)
			continue;

		m_entering.clear();

		{
			const FlagScope scope(m_isDeciding);
			const std::uint32_t viewerSlot = GetViewerSlot(remote);
			PrepareTrees(viewerSlot);

			for (const std::uint32_t slot : m_new)
			{
				float distanceSquared = 0.0f;

				if (IsRelevant(connection, remote, slot, viewerSlot, distanceSquared))
					m_entering.push_back({ distanceSquared, m_slots[slot].index, slot, m_slots[slot].depth });
			}
		}

		SendEntering(connection, remote);
	}
}

void SceneEntityReplicator::SendStates()
{
	StateList moving;
	StateList resting;

	for (auto& [index, owned] : m_owned)
	{
		const auto transform = GetTransform(owned.entity);

		// not finite or too large values are not sent, others would not accept them
		if (!transform)
			continue;

		m_slots[owned.slot].position = transform->position;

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
		state.parentVersion = owned.parentVersion;

		if (state.isResting)
		{
			owned.reliableScale = transform->scale;
			owned.isScaleDirty = false;
			resting.states.push_back(state);
			resting.slots.push_back(owned.slot);
		}
		else
		{
			moving.states.push_back(state);
			moving.slots.push_back(owned.slot);
		}
	}

	SendBatches(moving, NetworkDelivery::Unreliable);
	SendBatches(resting, NetworkDelivery::Reliable);
}

void SceneEntityReplicator::SendBatches(const StateList& list, NetworkDelivery delivery)
{
	const std::size_t count = list.states.size();

	if (count == 0)
		return;

	const std::size_t size = (std::min)(m_endpoint.GetMaxUnreliableSize(), maxBatchSize);
	const std::size_t space = size > ReplicationProtocol::States::headerSize ? size - ReplicationProtocol::States::headerSize : 0;
	const std::size_t perBatch = (std::max)(space / ReplicationProtocol::States::maxStateSize, std::size_t{ 1 });

	// each state is written once, and put into as many batches as needed
	PacketWriter written;
	std::vector<std::size_t> offsets;
	offsets.reserve(count + 1);

	for (const ReplicationProtocol::State& state : list.states)
	{
		offsets.push_back(written.GetData().size());
		ReplicationProtocol::States::WriteState(written, state);
	}

	offsets.push_back(written.GetData().size());

	const std::span<const std::byte> bytes = written.GetData();

	const auto send = [&](const std::vector<std::uint32_t>& numbers, std::span<const ConnectionId> connections)
		{
			for (std::size_t first = 0; first < numbers.size(); first += perBatch)
			{
				const std::size_t end = (std::min)(first + perBatch, numbers.size());

				PacketWriter writer;
				ReplicationProtocol::States::WriteHeader(writer, m_endpoint.GetMachineId(), m_time, end - first);

				for (std::size_t i = first; i < end; i++)
					writer.WriteBytes(bytes.subspan(offsets[numbers[i]], offsets[numbers[i] + 1] - offsets[numbers[i]]));

				for (const ConnectionId connection : connections)
				{
					NetworkEngineAccess::Send(m_endpoint, connection, ReplicationProtocol::States::packetId, writer.GetData(), delivery);
					m_hasSent = true;
				}
			}
		};

	// those which know all of them share the batches, the others get their own
	std::vector<ConnectionId> knowingAll;
	std::vector<std::uint32_t> numbers;
	numbers.reserve(count);

	for (const auto& [connection, remote] : m_remotes)
	{
		if (!remote.knowsOwned)
			continue;

		numbers.clear();

		for (std::uint32_t i = 0; i < count; i++)
			if (IsShown(remote, list.slots[i]))
				numbers.push_back(i);

		if (numbers.size() == count)
			knowingAll.push_back(connection);
		else
			send(numbers, { &connection, 1 });
	}

	if (knowingAll.empty())
		return;

	numbers.resize(count);
	std::iota(numbers.begin(), numbers.end(), 0u);
	send(numbers, knowingAll);
}

void SceneEntityReplicator::SendSpawn(ConnectionId connection, Owned& owned)
{
	ReplicationProtocol::Spawn packet;
	packet.id = m_ids.at(owned.entity);
	packet.prefab = owned.prefab;
	packet.sequence = owned.sequence;
	packet.time = m_time;
	packet.transform = GetTransform(owned.entity).value_or(owned.sent);
	packet.data = owned.data;
	packet.parent = owned.parent;
	packet.parentVersion = owned.parentVersion;

	// it may be moved back before the next tick, which would then see no change. So a resting state has to follow
	if (!IsSame(packet.transform.position, owned.sent.position) || !IsSame(packet.transform.rotation, owned.sent.rotation)
		|| !IsSame(packet.transform.scale, owned.sent.scale))
		owned.isResting = false;

	packet.isResting = owned.isResting;

	PacketWriter writer;
	packet.Write(writer);
	NetworkEngineAccess::Send(m_endpoint, connection, packet.packetId, writer.GetData(), NetworkDelivery::Reliable);
	m_hasSent = true;
}

void SceneEntityReplicator::SendDespawn(ConnectionId connection, std::uint32_t index)
{
	ReplicationProtocol::Despawn packet;
	packet.id = m_ids.at(m_owned.at(index).entity);

	PacketWriter writer;
	packet.Write(writer);
	NetworkEngineAccess::Send(m_endpoint, connection, packet.packetId, writer.GetData(), NetworkDelivery::Reliable);
	m_hasSent = true;
}

std::map<std::uint32_t, SceneEntityReplicator::Owned>::iterator SceneEntityReplicator::RemoveOwned(std::map<std::uint32_t, Owned>::iterator iterator)
{
	const std::uint32_t slot = iterator->second.slot;

	for (auto& [connection, remote] : m_remotes)
	{
		if (!IsShown(remote, slot))
			continue;

		SendDespawn(connection, iterator->first);
		SetShown(remote, slot, false);
	}

	if (iterator->second.parent != 0)
		m_childCount--;

	m_slots[slot] = {};
	m_freeSlots.push_back(slot);
	m_ids.erase(iterator->second.entity);

	return m_owned.erase(iterator);
}

void SceneEntityReplicator::SetViewer(ConnectionId connection, Entity entity)
{
	CheckChange();
	CheckSendingSide(connection);
	THROW_INTERNAL_ERROR_IF("Viewer of a connection is destroyed", !m_scene.IsAlive(entity));

	const std::optional<DirectX::XMFLOAT3> position = GetViewPosition(entity);
	THROW_INTERNAL_ERROR_IF("Position of a viewer has to be finite and at most 1e9", !position.has_value());

	Remote& remote = GetViewingRemote(connection);
	remote.viewer = entity;
	remote.viewPosition = position;
}

void SceneEntityReplicator::SetViewPosition(ConnectionId connection, const DirectX::XMFLOAT3& position)
{
	CheckChange();
	CheckSendingSide(connection);
	THROW_INTERNAL_ERROR_IF("View position has to be finite and at most 1e9", !IsInRange(position));

	const auto iterator = m_remotes.find(connection);
	const bool isFirst = iterator == m_remotes.end() || !iterator->second.viewPosition.has_value() || !iterator->second.viewer.IsNull();

	// spectators may be moved every frame, which leaves the decision to the interval
	Remote& remote = isFirst ? GetViewingRemote(connection) : iterator->second;
	remote.viewer = {};
	remote.viewPosition = position;
}

void SceneEntityReplicator::SetRelevance(Entity entity, NetworkRelevance relevance)
{
	CheckChange();
	THROW_OBJECT_STATE_ERROR_IF("Clients can't own replicated entities", m_endpoint.GetRole() == NetworkRole::Client);

	m_slots[GetOwned(entity).slot].isAlwaysRelevant = relevance == NetworkRelevance::Always;
}

void SceneEntityReplicator::SetFilter(FilterFunction function)
{
	CheckChange();
	THROW_OBJECT_STATE_ERROR_IF("Clients can't own replicated entities", m_endpoint.GetRole() == NetworkRole::Client);

	m_filter = std::move(function);

	for (auto& [connection, remote] : m_remotes)
		remote.isDue = true;
}

bool SceneEntityReplicator::IsShownTo(ConnectionId connection, Entity entity) const
{
	CheckSendingSide(connection);

	const Owned& owned = GetOwned(entity);
	const auto iterator = m_remotes.find(connection);

	return iterator != m_remotes.end() && IsShown(iterator->second, owned.slot);
}

void SceneEntityReplicator::UpdateViewers()
{
	for (auto& [connection, remote] : m_remotes)
	{
		if (remote.viewer.IsNull())
			continue;

		// the last position stays
		if (!m_scene.IsAlive(remote.viewer))
			remote.viewer = {};
		else if (const auto position = GetViewPosition(remote.viewer))
			remote.viewPosition = position;
	}
}

void SceneEntityReplicator::UpdateRelevance(float deltaTime)
{
	const std::size_t count = m_remotes.size();
	const EntityRelevance::Due due = m_relevance.Advance(deltaTime, count);
	std::size_t number = 0;

	for (auto& [connection, remote] : m_remotes)
	{
		const bool isScheduled = (number + count - due.first) % count < due.count;
		number++;

		// the others know everything, and new entities are sent to them at once
		const bool isFiltered = m_filter || (m_relevance.IsLimited() && remote.viewPosition.has_value());

		if (!remote.knowsOwned || !(remote.isDue || (isScheduled && isFiltered)))
			continue;

		remote.isDue = false;
		Decide(connection, remote);
	}
}

void SceneEntityReplicator::Decide(ConnectionId connection, Remote& remote, bool isEnteringOnly)
{
	m_entering.clear();
	m_leaving.clear();

	{
		const FlagScope scope(m_isDeciding);
		const std::uint32_t viewerSlot = GetViewerSlot(remote);
		PrepareTrees(viewerSlot);

		for (std::uint32_t slot = 0; slot < m_slots.size(); slot++)
		{
			if (!m_slots[slot].isAnnounced)
				continue;

			float distanceSquared = 0.0f;
			const bool isRelevant = IsRelevant(connection, remote, slot, viewerSlot, distanceSquared);

			if (isRelevant == IsShown(remote, slot))
				continue;

			if (isRelevant)
				m_entering.push_back({ distanceSquared, m_slots[slot].index, slot, m_slots[slot].depth });
			else if (!isEnteringOnly)
				m_leaving.push_back(slot);
		}
	}

	// children leave before their parents
	if (m_childCount > 0)
		std::sort(m_leaving.begin(), m_leaving.end(), [this](std::uint32_t left, std::uint32_t right) { return m_slots[left].depth > m_slots[right].depth; });

	// removals go first, so that the other one does not exceed its limit in between
	for (const std::uint32_t slot : m_leaving)
	{
		SendDespawn(connection, m_slots[slot].index);
		SetShown(remote, slot, false);
	}

	SendEntering(connection, remote);
}

bool SceneEntityReplicator::IsRelevant(ConnectionId connection, const Remote& remote, std::uint32_t slot, std::uint32_t viewerSlot, float& distanceSquared)
{
	if (m_childCount > 0)
		return IsTreeRelevant(connection, remote, slot, distanceSquared);

	const Slot& entity = m_slots[slot];

	if (remote.viewPosition)
	{
		const float x = entity.position.x - remote.viewPosition->x;
		const float y = entity.position.y - remote.viewPosition->y;
		const float z = entity.position.z - remote.viewPosition->z;
		distanceSquared = x * x + y * y + z * z;

		if (slot == viewerSlot)
		{
			distanceSquared = 0.0f;
			return true;
		}

		if (!entity.isAlwaysRelevant && !m_relevance.IsNear(distanceSquared, IsShown(remote, slot)))
			return false;
	}

	return !m_filter || m_filter(connection, entity.pOwned->entity);
}

void SceneEntityReplicator::SendEntering(ConnectionId connection, Remote& remote)
{
	// nearest first, without a view position in the order of their creation. Parents before their children
	std::sort(m_entering.begin(), m_entering.end(), [](const Entering& left, const Entering& right)
		{
			return std::tie(left.distanceSquared, left.depth, left.index) < std::tie(right.distanceSquared, right.depth, right.index);
		});

	for (const Entering& entering : m_entering)
	{
		const std::uint32_t parent = m_slots[entering.slot].parent;

		// a child is never shown without its parent
		if (parent != noSlot && !IsShown(remote, parent))
			continue;

		SendSpawn(connection, *m_slots[entering.slot].pOwned);
		SetShown(remote, entering.slot, true);
	}
}

std::uint32_t SceneEntityReplicator::GetViewerSlot(const Remote& remote) const
{
	return !remote.viewer.IsNull() && IsOwned(remote.viewer) ? GetOwned(remote.viewer).slot : noSlot;
}

std::optional<DirectX::XMFLOAT3> SceneEntityReplicator::GetViewPosition(Entity entity) const
{
	Registry& registry = m_scene.GetRegistry();
	const TransformComponent& component = registry.Get<TransformComponent>(entity);

	const DirectX::XMFLOAT3 position = registry.Get<HierarchyComponent>(entity).parent.IsNull()
		? component.GetPosition() : component.GetWorldPosition();

	return IsInRange(position) ? std::optional(position) : std::nullopt;
}

SceneEntityReplicator::Remote& SceneEntityReplicator::GetViewingRemote(ConnectionId connection)
{
	// also for one which Update has not seen yet, so that it is never sent everything
	Remote& remote = m_remotes[connection];
	remote.isDue = true;

	return remote;
}

const SceneEntityReplicator::Owned& SceneEntityReplicator::GetOwned(Entity entity) const
{
	THROW_INTERNAL_ERROR_IF("Entity is destroyed", !m_scene.IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Entity is not owned by this replicator", !IsOwned(entity));

	return m_owned.at(m_ids.at(entity).index);
}

void SceneEntityReplicator::CheckChange() const
{
	THROW_OBJECT_STATE_ERROR_IF("The filter must not change the entity replicator", m_isDeciding);
}

void SceneEntityReplicator::CheckSendingSide(ConnectionId connection) const
{
	THROW_OBJECT_STATE_ERROR_IF("Clients can't own replicated entities", m_endpoint.GetRole() == NetworkRole::Client);

	const std::vector<ConnectionId>& connections = m_endpoint.GetConnections();
	THROW_INTERNAL_ERROR_IF("Connection is not known", std::find(connections.begin(), connections.end(), connection) == connections.end());
}

bool SceneEntityReplicator::IsShown(const Remote& remote, std::uint32_t slot)
{
	return slot < remote.shown.size() && remote.shown[slot] != 0;
}

void SceneEntityReplicator::SetShown(Remote& remote, std::uint32_t slot, bool isShown) const
{
	if (slot >= remote.shown.size())
		remote.shown.resize(m_slots.size(), 0);

	remote.shown[slot] = isShown ? 1 : 0;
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

	if (spawn.parent != 0 && !CanLink(remote, spawn.id.index, spawn.parent))
		return Fail(connection, "received a spawn with a bad parent");

	// known before the prefab runs, so a failing one leaves a dropped replica
	Replica& replica = remote.replicas[spawn.id.index];
	replica.sequence = spawn.sequence;
	replica.scaleSequence = spawn.sequence;
	replica.applied = transform;
	replica.snapshots.push_back({ spawn.time, transform, spawn.isResting, false });
	SampleTime(remote, spawn.time, false);
	replica.parentVersion = spawn.parentVersion;

	if (spawn.parent != 0)
	{
		Link(remote, spawn.id.index, spawn.parent);

		// the application destroyed the parent here, so its children are dropped too
		if (!m_scene.IsAlive(remote.replicas.at(spawn.parent).entity))
			return;
	}

	NetworkSpawn description;
	description.id = spawn.id;
	description.owner = spawn.id.machine;
	description.position = transform.position;
	description.rotation = transform.rotation;
	description.scale = transform.scale;
	description.data = spawn.data;

	if (spawn.parent != 0)
		description.parent = { spawn.id.machine, spawn.parent };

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

	if (spawn.parent != 0)
		Attach(remote, replica);
}

void SceneEntityReplicator::HandleParent(ConnectionId connection, const ReplicationProtocol::Parent& packet)
{
	if (!CheckSender(connection, packet.id.machine))
		return;

	ReplicationProtocol::Transform transform = packet.transform;

	if (!IsInRange(packet.time) || !Validate(transform))
		return Fail(connection, "received a bad transform");

	Remote& remote = m_remotes[connection];
	const auto iterator = remote.replicas.find(packet.id.index);

	if (iterator == remote.replicas.end())
		return;

	if (packet.parent != 0 && !CanLink(remote, packet.id.index, packet.parent))
		return Fail(connection, "received a bad parent");

	Replica& replica = iterator->second;
	Link(remote, packet.id.index, packet.parent);

	// the movement starts again in the new space, older states are not used anymore
	replica.parentVersion = packet.parentVersion;
	replica.sequence = packet.sequence;
	replica.scaleSequence = packet.sequence;
	replica.applied = transform;
	replica.snapshots.clear();
	replica.snapshots.push_back({ packet.time, transform, true, false });
	SampleTime(remote, packet.time, false);

	Attach(remote, replica);

	if (m_scene.IsAlive(replica.entity))
		Apply(replica, transform, true);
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
	Link(remote, despawn.id.index, 0);

	// the entities of children were destroyed with it
	for (const std::uint32_t child : iterator->second.children)
		remote.replicas.at(child).parent = 0;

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

		// it is in the space of another parent, the change of which has not arrived yet or is newer
		if (state.parentVersion != replica.parentVersion)
			continue;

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
				replica.body.reset();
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

		// after all replicas moved, since parents move their children
		if (remote.hasAttachedBodies)
			for (auto& [index, replica] : remote.replicas)
				if (replica.body && m_scene.IsAlive(replica.entity))
					MoveAttachedBody(replica, false);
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
	replica.body.reset();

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
