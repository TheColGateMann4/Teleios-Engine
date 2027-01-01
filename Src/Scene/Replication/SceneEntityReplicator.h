#pragma once
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Replication/EntityRelevance.h"
#include "Scene/Replication/EntityReplicator.h"
#include "Scene/Replication/ReplicationProtocol.h"

#include <deque>
#include <optional>
#include <unordered_map>

// the implementation of EntityReplicator
class SceneEntityReplicator : public EntityReplicator
{
public:
	SceneEntityReplicator(Scene& scene, NetworkEndpoint& endpoint, const EntityReplicatorOptions& options);
	SceneEntityReplicator(const SceneEntityReplicator&) = delete;
	SceneEntityReplicator& operator=(const SceneEntityReplicator&) = delete;
	SceneEntityReplicator(SceneEntityReplicator&&) = delete;
	SceneEntityReplicator& operator=(SceneEntityReplicator&&) = delete;
	virtual ~SceneEntityReplicator() override;

public:
	virtual void RegisterPrefab(std::string_view name, PrefabFunction function) override;
	virtual NetworkEntityId Replicate(Entity entity, std::string_view prefab, std::span<const std::byte> data) override;
	virtual void StopReplicating(Entity entity) override;
	virtual void Update(float deltaTime) override;

	virtual Entity FindEntity(NetworkEntityId id) const override;
	virtual NetworkEntityId GetId(Entity entity) const override;
	virtual bool IsOwned(Entity entity) const override;

	virtual void SetViewer(ConnectionId connection, Entity entity) override;
	virtual void SetViewPosition(ConnectionId connection, const DirectX::XMFLOAT3& position) override;
	virtual void SetRelevance(Entity entity, NetworkRelevance relevance) override;
	virtual void SetFilter(FilterFunction function) override;
	virtual bool IsShownTo(ConnectionId connection, Entity entity) const override;

private:
	static constexpr std::uint32_t noSlot = 0xFFFFFFFF;
	static constexpr std::uint32_t maxDepth = 16; // parents above an owned entity
	// of replicas. Larger, since changes of several parents arrive one after another
	static constexpr std::uint32_t maxReplicaDepth = 64;

	// of a slot while trees are decided for one connection
	static constexpr std::uint8_t markAlways = 1; // of a root, the tree has one which is always relevant
	static constexpr std::uint8_t markViewerTree = 2; // of a root
	static constexpr std::uint8_t markViewer = 4; // the viewer and its parents
	static constexpr std::uint8_t markAsked = 8; // the filter was asked
	static constexpr std::uint8_t markRefused = 16;

	struct Owned
	{
		Entity entity;
		std::uint32_t prefab = 0;
		std::vector<std::byte> data;
		bool isNew = true; // nobody was told about it yet
		bool isResting = true;
		std::uint32_t sequence = 0;
		ReplicationProtocol::Transform sent;
		DirectX::XMFLOAT3 reliableScale = { 1.0f, 1.0f, 1.0f };
		bool isScaleDirty = false; // the others may have another scale than reliableScale
		std::uint32_t slot = 0;
		std::uint32_t parent = 0; // index as the others know it, 0 is none
		std::uint32_t depth = 0; // number of parents
		std::uint8_t parentVersion = 0;
	};

	// an owned entity as relevance sees it, compact. Slots of removed ones are used again
	struct Slot
	{
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f }; // of the last tick
		std::uint32_t index = 0;
		Owned* pOwned = nullptr;
		bool isAnnounced = false; // not new anymore
		bool isAlwaysRelevant = false;
		std::uint32_t parent = noSlot;
		std::uint32_t depth = 0;
	};

	struct Entering
	{
		float distanceSquared = 0.0f;
		std::uint32_t index = 0;
		std::uint32_t slot = 0;
		std::uint32_t depth = 0;
	};

	// states of one tick, with the slot of each
	struct StateList
	{
		std::vector<ReplicationProtocol::State> states;
		std::vector<std::uint32_t> slots;
	};

	struct Snapshot
	{
		double time = 0.0; // of the sender
		ReplicationProtocol::Transform transform;
		bool isResting = false;
		bool isSnap = false; // too far from the previous one to interpolate
	};

	struct Replica
	{
		Entity entity; // null once it was destroyed here
		std::uint32_t sequence = 0;
		std::uint32_t scaleSequence = 0;
		std::deque<Snapshot> snapshots;
		ReplicationProtocol::Transform applied;
		std::uint32_t parent = 0; // index in the same remote, 0 is none
		std::uint8_t parentVersion = 0;
		std::vector<std::uint32_t> children;
		std::unique_ptr<PhysicsComponent> body; // taken from the entity while it has a parent
	};

	struct Remote
	{
		std::map<std::uint32_t, Replica> replicas; // by index
		std::optional<double> timeOffset; // local time minus the one of the sender
		std::optional<double> renderTime; // of the sender, never goes back
		bool knowsOwned = false;

		std::vector<std::uint8_t> shown; // by slot, not 0 if the other one was told about the owned entity
		Entity viewer; // null without one or once it was destroyed
		std::optional<DirectX::XMFLOAT3> viewPosition;
		bool isDue = false; // to be decided in the next Update
		bool hasAttachedBodies = false;
	};

private: // owner
	// notices new parents, sends new entities and removes those which can't be replicated anymore, also 'stopped'
	void UpdateOwned(Entity stopped = {});
	// false if a parent is not replicated by this machine, is 'stopped' or the chain is too long
	bool FindDepth(Entity entity, Entity stopped, std::uint32_t& depth) const;
	void SetOwnedParent(Owned& owned, std::uint32_t parent, std::uint32_t depth);
	void SendParentChanges();
	void RemoveDisconnected();
	void UpdateConnections();
	void SendNewSpawns();
	void SendStates();
	void SendSpawn(ConnectionId connection, Owned& owned);
	void SendDespawn(ConnectionId connection, std::uint32_t index);
	void SendBatches(const StateList& list, NetworkDelivery delivery);
	std::map<std::uint32_t, Owned>::iterator RemoveOwned(std::map<std::uint32_t, Owned>::iterator iterator);
	std::optional<ReplicationProtocol::Transform> GetTransform(Entity entity) const;

private: // relevance
	void UpdateViewers();
	void UpdateRelevance(float deltaTime);
	// removes what is not relevant for the connection anymore and sends what became it
	// with isEnteringOnly nothing is removed
	void Decide(ConnectionId connection, Remote& remote, bool isEnteringOnly = false);
	// has to be called before IsRelevant for a connection
	void PrepareTrees(std::uint32_t viewerSlot);
	// of an entity in a scene with replicated children: its root decides the distance, every parent has to be shown
	bool IsTreeRelevant(ConnectionId connection, const Remote& remote, std::uint32_t slot, float& distanceSquared);
	bool IsRelevant(ConnectionId connection, const Remote& remote, std::uint32_t slot, std::uint32_t viewerSlot, float& distanceSquared);
	void SendEntering(ConnectionId connection, Remote& remote);
	std::uint32_t GetViewerSlot(const Remote& remote) const;
	std::optional<DirectX::XMFLOAT3> GetViewPosition(Entity entity) const;
	Remote& GetViewingRemote(ConnectionId connection);
	const Owned& GetOwned(Entity entity) const;
	void CheckChange() const;
	void CheckSendingSide(ConnectionId connection) const;
	static bool IsShown(const Remote& remote, std::uint32_t slot);
	void SetShown(Remote& remote, std::uint32_t slot, bool isShown) const;

private: // receiver
	void HandleSpawn(ConnectionId connection, const ReplicationProtocol::Spawn& spawn);
	void HandleDespawn(ConnectionId connection, const ReplicationProtocol::Despawn& despawn);
	void HandleStates(ConnectionId connection, const ReplicationProtocol::States& states);
	void HandleParent(ConnectionId connection, const ReplicationProtocol::Parent& packet);
	// false for an unknown parent, a cycle or a chain which is too long
	static bool CanLink(const Remote& remote, std::uint32_t index, std::uint32_t parent);
	static std::uint32_t GetHeight(const Remote& remote, std::uint32_t index);
	static void Link(Remote& remote, std::uint32_t index, std::uint32_t parent);
	// brings the parent of the entity in line with the one of the replica
	void Attach(Remote& remote, Replica& replica);
	// of a body which was taken from its entity, to where the entity is
	void MoveAttachedBody(Replica& replica, bool isTeleport);
	bool CheckSender(ConnectionId connection, MachineId machine);
	void Fail(ConnectionId connection, const std::string& text);
	void SampleTime(Remote& remote, double senderTime, bool isPreferred);
	void AddSnapshot(Replica& replica, Snapshot snapshot);
	void UpdateReplicas();
	void Apply(Replica& replica, const ReplicationProtocol::Transform& transform, bool isTeleport);
	void DestroyReplica(Replica& replica);
	void DestroyReplicas(Remote& remote);

	template<typename T>
	void SetHandler(void (SceneEntityReplicator::*handler)(ConnectionId, const T&));

private:
	Scene& m_scene;
	NetworkEndpoint& m_endpoint;
	EntityReplicatorOptions m_options;

	double m_time = 0.0;
	float m_sinceTick = 0.0f;
	bool m_hasSent = false; // since the last flush

	std::map<std::uint32_t, PrefabFunction> m_prefabs;
	std::map<std::uint32_t, Owned> m_owned; // by index
	std::map<ConnectionId, Remote> m_remotes;
	std::unordered_map<Entity, NetworkEntityId> m_ids; // of owned ones and replicas

	EntityRelevance m_relevance;
	FilterFunction m_filter;
	bool m_isDeciding = false; // the filter may be running
	std::vector<Slot> m_slots;
	std::vector<std::uint32_t> m_freeSlots;

	// kept so that they are not allocated again
	std::vector<Entering> m_entering;
	std::vector<std::uint32_t> m_leaving;
	std::vector<std::uint32_t> m_new;

	// owned entities with a parent, without any the others cost nothing
	std::size_t m_childCount = 0;
	std::vector<std::uint8_t> m_marks; // by slot
	std::vector<std::uint32_t> m_changed; // slots with a new parent
	std::vector<std::uint32_t> m_doomed; // indices which stop being replicated
	std::vector<std::uint32_t> m_children; // slots
};
