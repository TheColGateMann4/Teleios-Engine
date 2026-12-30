#pragma once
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

private:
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
	};

	struct Remote
	{
		std::map<std::uint32_t, Replica> replicas; // by index
		std::optional<double> timeOffset; // local time minus the one of the sender
		std::optional<double> renderTime; // of the sender, never goes back
		bool knowsOwned = false;
	};

private: // owner
	void UpdateOwned();
	void UpdateConnections();
	void SendNewSpawns();
	void SendStates();
	void SendSpawn(ConnectionId connection, std::uint32_t index, const Owned& owned);
	void SendDespawn(std::uint32_t index);
	void SendBatches(const std::vector<ReplicationProtocol::State>& states, NetworkDelivery delivery);
	std::map<std::uint32_t, Owned>::iterator RemoveOwned(std::map<std::uint32_t, Owned>::iterator iterator);
	std::optional<ReplicationProtocol::Transform> GetTransform(Entity entity) const;

private: // receiver
	void HandleSpawn(ConnectionId connection, const ReplicationProtocol::Spawn& spawn);
	void HandleDespawn(ConnectionId connection, const ReplicationProtocol::Despawn& despawn);
	void HandleStates(ConnectionId connection, const ReplicationProtocol::States& states);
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
};
