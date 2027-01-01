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
	NetworkEntityId parent; // null without one, otherwise the transform is local to it and FindEntity finds it
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f }; // quaternion
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	std::span<const std::byte> data; // of the application, valid only during the call
};

// who gets an owned entity, see EntityReplicator::SetRelevance
enum class NetworkRelevance
{
	ByDistance,
	Always // at every distance, still not if the filter refuses it
};

class EntityReplicatorOptions
{
public:
	float GetSendInterval() const;
	float GetInterpolationDelay() const;
	float GetSnapDistance() const;
	std::uint32_t GetMaxRemoteEntities() const;
	std::size_t GetMaxSpawnDataSize() const;
	float GetVisibleDistance() const;
	float GetLeaveMargin() const;
	float GetRelevanceInterval() const;

public:
	void SetSendInterval(float interval); // in seconds, between updates of moving entities. The same on all machines
	void SetInterpolationDelay(float delay); // in seconds, how far in the past replicas are drawn
	void SetSnapDistance(float distance); // longer jumps between two updates are not interpolated
	void SetMaxRemoteEntities(std::uint32_t maxEntities); // per connection
	void SetMaxSpawnDataSize(std::size_t size); // has to fit in the max message size of the endpoint

	// these three are of the sending side and matter for connections with a viewer
	void SetVisibleDistance(float distance); // infinite by default, which sends everything
	void SetLeaveMargin(float margin); // how much farther a shown entity has to go to be removed, a tenth of the distance by default
	void SetRelevanceInterval(float interval); // in seconds, between two decisions for one connection

private:
	float m_sendInterval = 0.05f;
	float m_interpolationDelay = 0.1f;
	float m_snapDistance = 5.0f;
	std::uint32_t m_maxRemoteEntities = 4096;
	std::size_t m_maxSpawnDataSize = 64 * 1024;
	float m_visibleDistance = std::numeric_limits<float>::infinity();
	std::optional<float> m_leaveMargin;
	float m_relevanceInterval = 0.25f;
};

// shows the entities which one machine owns on the others. Only the transform is kept up to date
// by default all of them on all others. A connection with a viewer or a view position only gets those near it,
// and a filter can hide more. The others are told when an entity comes in or leaves, as if it was new or gone
// create it on every machine before connecting. Call Update after the one of the endpoint, for example in OnUpdate
// it has to be destroyed before the endpoint and the scene, but not inside a handler or a prefab
class EntityReplicator
{
public:
	using PrefabFunction = std::function<Entity(Scene&, const NetworkSpawn&)>;
	using FilterFunction = std::function<bool(ConnectionId, Entity)>;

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
	// builds replicas, which may not have a parent or a dynamic body. The replicator attaches them itself
	// throws if the name is taken
	// the function returns a null entity to refuse bad data, which closes the connection with ProtocolError
	virtual void RegisterPrefab(std::string_view name, PrefabFunction function) = 0;

	// shows an entity on all other machines. Only servers and peers in a session, clients throw
	// a parent has to be replicated by this machine already. Later changes of it are noticed in Update
	virtual NetworkEntityId Replicate(Entity entity, std::string_view prefab, std::span<const std::byte> data = {}) = 0;

	// removes it and its replicated children from the other machines, the entities stay
	// does nothing for one which is not owned
	virtual void StopReplicating(Entity entity) = 0;

	virtual void Update(float deltaTime) = 0;

public: // what a connection gets, only servers and peers, clients throw
	// distances are measured from this entity, which the connection always gets if it is owned
	// any living entity, also a replica. Once it is destroyed its last position stays
	// for a new connection call it in the connected handler, otherwise it is first sent everything
	virtual void SetViewer(ConnectionId connection, Entity entity) = 0;

	// like SetViewer, for spectators which have no entity
	virtual void SetViewPosition(ConnectionId connection, const DirectX::XMFLOAT3& position) = 0;

	// of an owned entity, until it is not replicated anymore
	virtual void SetRelevance(Entity entity, NetworkRelevance relevance) = 0;

	// rules of the game, false hides an entity from a connection, also one without a viewer. Empty removes it
	// it is asked for the entities which pass the distance, but not for the viewer of the connection
	// it runs inside of Update and must not change the replicator or the scene
	virtual void SetFilter(FilterFunction function) = 0;

	// true while the connection knows the owned entity, so packets about it can be sent to those only
	virtual bool IsShownTo(ConnectionId connection, Entity entity) const = 0;

public:
	virtual Entity FindEntity(NetworkEntityId id) const = 0; // null if there is none
	virtual NetworkEntityId GetId(Entity entity) const = 0; // null if it is not replicated
	virtual bool IsOwned(Entity entity) const = 0;
};
