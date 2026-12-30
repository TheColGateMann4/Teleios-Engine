#pragma once
#include "Ecs/Entity.h"
#include "Includes/DirectXIncludes.h"
#include "Scene/Replication/NetworkEntityId.h"

class NetworkEndpoint;
class Scene;

// what a prefab gets to build the replica of an entity
struct NetworkSpawn
{
	NetworkEntityId id;
	MachineId owner;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f }; // quaternion
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	std::span<const std::byte> data; // of the application, valid only during the call
};

class EntityReplicatorOptions
{
public:
	float GetSendInterval() const;
	float GetInterpolationDelay() const;
	float GetSnapDistance() const;
	std::uint32_t GetMaxRemoteEntities() const;
	std::size_t GetMaxSpawnDataSize() const;

public:
	void SetSendInterval(float interval); // in seconds, between updates of moving entities. The same on all machines
	void SetInterpolationDelay(float delay); // in seconds, how far in the past replicas are drawn
	void SetSnapDistance(float distance); // longer jumps between two updates are not interpolated
	void SetMaxRemoteEntities(std::uint32_t maxEntities); // per connection
	void SetMaxSpawnDataSize(std::size_t size); // has to fit in the max message size of the endpoint

private:
	float m_sendInterval = 0.05f;
	float m_interpolationDelay = 0.1f;
	float m_snapDistance = 5.0f;
	std::uint32_t m_maxRemoteEntities = 4096;
	std::size_t m_maxSpawnDataSize = 64 * 1024;
};

// shows the entities which one machine owns on all the others. Only the transform is kept up to date
// create it on every machine before connecting. Call Update after the one of the endpoint, for example in OnUpdate
// it has to be destroyed before the endpoint and the scene, but not inside a handler or a prefab
class EntityReplicator
{
public:
	using PrefabFunction = std::function<Entity(Scene&, const NetworkSpawn&)>;

public:
	EntityReplicator() = default;
	EntityReplicator(const EntityReplicator&) = delete;
	EntityReplicator& operator=(const EntityReplicator&) = delete;
	EntityReplicator(EntityReplicator&&) = delete;
	EntityReplicator& operator=(EntityReplicator&&) = delete;
	virtual ~EntityReplicator() = default; // despawns owned entities for the others and destroys replicas

public:
	// throws if the endpoint already has one
	static std::unique_ptr<EntityReplicator> Create(Scene& scene, NetworkEndpoint& endpoint, const EntityReplicatorOptions& options = {});

public:
	// builds replicas, which may not have a parent or a dynamic body. Throws if the name is taken
	// the function returns a null entity to refuse bad data, which closes the connection with ProtocolError
	virtual void RegisterPrefab(std::string_view name, PrefabFunction function) = 0;

	// shows an entity without a parent on all other machines. Only servers and peers in a session, clients throw
	virtual NetworkEntityId Replicate(Entity entity, std::string_view prefab, std::span<const std::byte> data = {}) = 0;

	// removes it from the other machines, the entity stays. Does nothing for one which is not owned
	virtual void StopReplicating(Entity entity) = 0;

	virtual void Update(float deltaTime) = 0;

public:
	virtual Entity FindEntity(NetworkEntityId id) const = 0; // null if there is none
	virtual NetworkEntityId GetId(Entity entity) const = 0; // null if it is not replicated
	virtual bool IsOwned(Entity entity) const = 0;
};
