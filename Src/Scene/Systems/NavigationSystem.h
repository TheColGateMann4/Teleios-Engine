#pragma once
#include "Ecs/Entity.h"
#include "Navigation/NavigationCrowd.h"

#include <memory>
#include <unordered_map>
#include <vector>

class Scene;

struct NavigationSystemSettings
{
	NavigationCrowdSettings crowd;
	std::uint32_t agentType = 0; // of the NavigationAgentComponents which this one moves
	// looks for added, moved and removed static bodies in every update, which takes about 0.1 ms for 1000 bodies.
	// Without it the game calls Synchronize after changes
	bool synchronizes = true;
};

// links a scene to a navigation mesh and its crowd. Static bodies of the scene are what the mesh is built from,
// kinematic ones such as doors block, dynamic ones and triggers don't count. Height fields whose samples change
// (TerrainEditing) build the tiles there again. Bodies of entities with an agent don't
// count either. NavigationAgentComponents are agents of the crowd.
//
// The mesh has to outlive the system, and the system the updates of the scene. Only for the main thread
class NavigationSystem
{
public:
	explicit NavigationSystem(NavigationMesh& mesh, const NavigationSystemSettings& settings = {});

	NavigationSystem(const NavigationSystem&) = delete;
	NavigationSystem& operator=(const NavigationSystem&) = delete;

public:
	// adds Update to the Normal systems of the scene, so that it runs before OnUpdate and the animations
	void Register(Scene& scene);

	// takes changes of the scene into the mesh, builds tiles and moves the agents
	void Update(Scene& scene, float deltaTime);

	// only takes the bodies and areas of the scene into the mesh, such as before BuildAll
	void Synchronize(Scene& scene);

	// the same for bodies which are not known yet, without building their tiles again: for tiles which were loaded
	// with NavigationMesh::LoadTiles and already have them
	void Adopt(Scene& scene);

	NavigationMesh& GetMesh();
	NavigationCrowd& GetCrowd();

	// of the entity in the crowd, 0 without one
	NavigationCrowd::AgentId GetAgentId(Entity entity) const;

private:
	// what the mesh knows of an entity
	struct Known
	{
		std::uint64_t id = 0;
		PhysicsPose pose;
		std::shared_ptr<const PhysicsShape> shape;
		std::vector<std::uint64_t> revisions; // of its height fields, which change without another shape
		std::uint32_t area = 0;
		bool isObstacle = false;
		std::uint32_t seen = 0;
	};

	struct KnownVolume
	{
		std::uint64_t id = 0;
		std::uint32_t seen = 0;
	};

	struct Agent
	{
		NavigationCrowd::AgentId id = 0;
		NavigationAgentSettings settings;
		std::optional<DirectX::XMFLOAT3> goal;
		DirectX::XMFLOAT3 position = {}; // of the entity, as it was written or read last
		std::uint32_t seen = 0;
	};

private:
	void Synchronize(Scene& scene, bool marksChanged);
	void MarkChangedTerrain();
	void UpdateAgents(Scene& scene, float deltaTime);

private:
	NavigationMesh& m_mesh;
	NavigationSystemSettings m_settings;
	NavigationCrowd m_crowd;

	std::unordered_map<Entity, Known> m_bodies;
	std::unordered_map<Entity, KnownVolume> m_volumes;
	std::unordered_map<Entity, Agent> m_agents;
	std::vector<NavigationBounds> m_changed; // of terrain, reused
	std::uint32_t m_synchronization = 0;
	std::uint32_t m_update = 0;
};
