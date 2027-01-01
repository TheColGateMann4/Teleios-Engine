// replicated entities with a parent: their order, relevance of whole trees and the hierarchy of replicas
#include "SceneEntityReplicator.h"

#include "Ecs/Registry.h"
#include "Macros/ErrorMacros.h"
#include "Networking/NetworkEngineAccess.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Scene.h"
#include "Scene/Systems/TransformSystem.h"

#include <array>

void SceneEntityReplicator::UpdateOwned(Entity stopped)
{
	const MachineId machine = m_endpoint.GetMachineId();
	Registry& registry = m_scene.GetRegistry();

	m_doomed.clear();
	m_changed.clear();

	for (auto iterator = m_owned.begin(); iterator != m_owned.end();)
	{
		Owned& owned = iterator->second;
		std::uint32_t depth = 0;

		// ids belong to a session, and the others have to know the parent
		if (owned.entity != stopped && m_scene.IsAlive(owned.entity) && m_ids.at(owned.entity).machine == machine
			&& FindDepth(owned.entity, stopped, depth))
		{
			++iterator;
			continue;
		}

		// nobody knows a new one
		if (owned.isNew)
		{
			iterator = RemoveOwned(iterator);
			continue;
		}

		// the others are removed after children which left them were told
		m_slots[owned.slot].isAnnounced = false;
		m_doomed.push_back(iterator->first);
		++iterator;
	}

	std::size_t doomed = 0;

	for (auto& [index, owned] : m_owned)
	{
		// both are in the order of the indices
		if (doomed < m_doomed.size() && m_doomed[doomed] == index)
		{
			doomed++;
			continue;
		}

		const Entity parent = registry.Get<HierarchyComponent>(owned.entity).parent;

		if (parent.IsNull() && owned.parent == 0)
			continue;

		std::uint32_t depth = 0;
		FindDepth(owned.entity, stopped, depth);

		const std::uint32_t previous = owned.parent;
		SetOwnedParent(owned, parent.IsNull() ? 0 : m_ids.at(parent).index, depth);

		if (owned.parent == previous || owned.isNew)
			continue;

		// what was sent before is of the old space
		owned.sent = GetTransform(owned.entity).value_or(owned.sent);
		owned.reliableScale = owned.sent.scale;
		owned.isScaleDirty = false;
		owned.isResting = true;
		owned.sequence++;
		owned.parentVersion = static_cast<std::uint8_t>((owned.parentVersion + 1) & ReplicationProtocol::parentVersionMask);

		m_slots[owned.slot].position = owned.sent.position;
		m_changed.push_back(owned.slot);
	}

	SendNewSpawns();

	if (!m_changed.empty())
		SendParentChanges();

	for (const std::uint32_t index : m_doomed)
		RemoveOwned(m_owned.find(index));
}

bool SceneEntityReplicator::FindDepth(Entity entity, Entity stopped, std::uint32_t& depth) const
{
	Registry& registry = m_scene.GetRegistry();
	depth = 0;

	for (Entity parent = registry.Get<HierarchyComponent>(entity).parent; !parent.IsNull(); parent = registry.Get<HierarchyComponent>(parent).parent)
	{
		if (++depth > maxDepth || parent == stopped || !IsOwned(parent) || m_ids.at(parent).machine != m_endpoint.GetMachineId())
			return false;
	}

	return true;
}

void SceneEntityReplicator::SetOwnedParent(Owned& owned, std::uint32_t parent, std::uint32_t depth)
{
	if (owned.parent == 0 && parent != 0)
		m_childCount++;
	else if (owned.parent != 0 && parent == 0)
		m_childCount--;

	owned.parent = parent;
	owned.depth = depth;

	Slot& slot = m_slots[owned.slot];
	slot.parent = parent != 0 ? m_owned.at(parent).slot : noSlot;
	slot.depth = depth;
}

void SceneEntityReplicator::SendParentChanges()
{
	const auto isHigher = [this](std::uint32_t left, std::uint32_t right) { return m_slots[left].depth < m_slots[right].depth; };

	// from the roots on, so that the receiver never sees a cycle in between
	std::sort(m_changed.begin(), m_changed.end(), isHigher);

	m_children.clear();

	for (std::uint32_t slot = 0; slot < m_slots.size(); slot++)
		if (m_slots[slot].isAnnounced && m_slots[slot].parent != noSlot)
			m_children.push_back(slot);

	std::sort(m_children.begin(), m_children.end(), isHigher);

	for (auto& [connection, remote] : m_remotes)
	{
		if (!remote.knowsOwned)
			continue;

		// new parents which are relevant come first, so a child is not removed and built again
		Decide(connection, remote, true);

		m_leaving.clear();

		for (const std::uint32_t slot : m_children)
		{
			if (IsShown(remote, slot) && !IsShown(remote, m_slots[slot].parent))
			{
				SetShown(remote, slot, false);
				m_leaving.push_back(slot);
			}
		}

		for (const std::uint32_t slot : m_changed)
		{
			if (!IsShown(remote, slot))
				continue;

			const Owned& owned = *m_slots[slot].pOwned;

			ReplicationProtocol::Parent packet;
			packet.id = m_ids.at(owned.entity);
			packet.parent = owned.parent;
			packet.parentVersion = owned.parentVersion;
			packet.sequence = owned.sequence;
			packet.time = m_time;
			packet.transform = owned.sent;

			PacketWriter writer;
			packet.Write(writer);
			NetworkEngineAccess::Send(m_endpoint, connection, packet.packetId, writer.GetData(), NetworkDelivery::Reliable);
			m_hasSent = true;
		}

		// those which left a removed one were told above
		for (auto iterator = m_leaving.rbegin(); iterator != m_leaving.rend(); ++iterator)
			SendDespawn(connection, m_slots[*iterator].index);

		// the rest of the decision, what is not relevant in its new tree
		remote.isDue = true;
	}
}

void SceneEntityReplicator::PrepareTrees(std::uint32_t viewerSlot)
{
	if (m_childCount == 0)
		return;

	m_marks.assign(m_slots.size(), 0);

	for (std::uint32_t slot = 0; slot < m_slots.size(); slot++)
	{
		if (!m_slots[slot].isAlwaysRelevant && slot != viewerSlot)
			continue;

		std::uint32_t root = slot;

		while (m_slots[root].parent != noSlot)
		{
			if (slot == viewerSlot)
				m_marks[root] |= markViewer;

			root = m_slots[root].parent;
		}

		if (slot == viewerSlot)
			m_marks[root] |= markViewer | markViewerTree;

		if (m_slots[slot].isAlwaysRelevant)
			m_marks[root] |= markAlways;
	}
}

bool SceneEntityReplicator::IsTreeRelevant(ConnectionId connection, const Remote& remote, std::uint32_t slot, float& distanceSquared)
{
	// from the entity to its root
	std::array<std::uint32_t, maxDepth + 1> chain = {};
	std::size_t length = 0;

	for (std::uint32_t current = slot; current != noSlot && length < chain.size(); current = m_slots[current].parent)
		chain[length++] = current;

	const std::uint32_t root = chain[length - 1];

	if (remote.viewPosition)
	{
		const DirectX::XMFLOAT3& position = m_slots[root].position;
		const float x = position.x - remote.viewPosition->x;
		const float y = position.y - remote.viewPosition->y;
		const float z = position.z - remote.viewPosition->z;
		distanceSquared = x * x + y * y + z * z;

		if ((m_marks[root] & markViewerTree) != 0)
			distanceSquared = 0.0f;
		else if ((m_marks[root] & markAlways) == 0 && !m_relevance.IsNear(distanceSquared, IsShown(remote, root)))
			return false;
	}

	if (!m_filter)
		return true;

	while (length > 0)
	{
		const std::uint32_t current = chain[--length];
		std::uint8_t& mark = m_marks[current];

		// the viewer can't be shown without its parents
		if ((mark & markViewer) != 0)
			continue;

		if ((mark & markAsked) == 0)
			mark |= m_filter(connection, m_slots[current].pOwned->entity) ? markAsked : static_cast<std::uint8_t>(markAsked | markRefused);

		if ((mark & markRefused) != 0)
			return false;
	}

	return true;
}

bool SceneEntityReplicator::CanLink(const Remote& remote, std::uint32_t index, std::uint32_t parent)
{
	std::uint32_t depth = 0;

	for (std::uint32_t current = parent; current != 0;)
	{
		const auto iterator = remote.replicas.find(current);

		if (current == index || iterator == remote.replicas.end() || ++depth > maxReplicaDepth)
			return false;

		current = iterator->second.parent;
	}

	return depth + GetHeight(remote, index) <= maxReplicaDepth;
}

std::uint32_t SceneEntityReplicator::GetHeight(const Remote& remote, std::uint32_t index)
{
	const auto iterator = remote.replicas.find(index);

	if (iterator == remote.replicas.end())
		return 0;

	// can't recurse deeper than maxReplicaDepth, which links never exceed
	std::uint32_t height = 0;

	for (const std::uint32_t child : iterator->second.children)
		height = (std::max)(height, GetHeight(remote, child) + 1);

	return height;
}

void SceneEntityReplicator::Link(Remote& remote, std::uint32_t index, std::uint32_t parent)
{
	Replica& replica = remote.replicas.at(index);

	if (replica.parent != 0)
		std::erase(remote.replicas.at(replica.parent).children, index);

	replica.parent = parent;

	if (parent != 0)
		remote.replicas.at(parent).children.push_back(index);
}

void SceneEntityReplicator::Attach(Remote& remote, Replica& replica)
{
	if (!m_scene.IsAlive(replica.entity))
		return;

	Registry& registry = m_scene.GetRegistry();

	if (replica.parent == 0)
	{
		m_scene.SetParent(replica.entity, {});

		if (replica.body)
		{
			// Apply teleports it to the new pose
			registry.Add<PhysicsComponent>(replica.entity, std::move(*replica.body));
			replica.body.reset();
		}

		return;
	}

	const Entity parent = remote.replicas.at(replica.parent).entity;

	// destroyed by the application, a child is not shown without it
	if (!m_scene.IsAlive(parent))
	{
		DestroyReplica(replica);
		return;
	}

	// children can't have physics bodies, so it is kept here and moved along
	if (PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(replica.entity))
	{
		replica.body = std::make_unique<PhysicsComponent>(std::move(*physics));
		registry.Remove<PhysicsComponent>(replica.entity);
		remote.hasAttachedBodies = true;
	}

	m_scene.SetParent(replica.entity, parent);

	if (replica.body)
		MoveAttachedBody(replica, true);
}

void SceneEntityReplicator::MoveAttachedBody(Replica& replica, bool isTeleport)
{
	DirectX::XMVECTOR scale;
	DirectX::XMVECTOR rotation;
	DirectX::XMVECTOR translation;

	if (!DirectX::XMMatrixDecompose(&scale, &rotation, &translation, TransformSystem::CalculateWorldMatrix(m_scene.GetRegistry(), replica.entity)))
		return;

	PhysicsPose pose;
	DirectX::XMStoreFloat3(&pose.position, translation);
	DirectX::XMStoreFloat4(&pose.rotation, rotation);

	PhysicsComponent& physics = *replica.body;
	const PhysicsPose& last = physics.appliedPose;

	if (!isTeleport && pose.position.x == last.position.x && pose.position.y == last.position.y && pose.position.z == last.position.z
		&& pose.rotation.x == last.rotation.x && pose.rotation.y == last.rotation.y && pose.rotation.z == last.rotation.z && pose.rotation.w == last.rotation.w)
		return;

	physics.appliedPose = pose;
	physics.previousPose = pose;

	if (isTeleport || physics.body->GetMotionType() != PhysicsMotionType::Kinematic)
		physics.body->SetPose(pose.position, pose.rotation);

	if (physics.body->GetMotionType() == PhysicsMotionType::Kinematic)
		physics.body->SetKinematicTarget(pose.position, pose.rotation);
}
