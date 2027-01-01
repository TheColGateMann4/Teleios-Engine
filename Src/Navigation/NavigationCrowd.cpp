#include "NavigationCrowd.h"

#include "Macros/ErrorMacros.h"
#include "Navigation/NavigationInternal.h"

#include <recastnavigation/DetourCommon.h>
#include <recastnavigation/DetourCrowd.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <vector>

namespace
{
	using DirectX::XMFLOAT3;

	constexpr int maxCorridor = 256; // of the library
	constexpr int maxPathPolys = 4096;
	constexpr size_t cachedPaths = 64;
	constexpr int replanLength = 48; // polygons left of a path which was cut off
	constexpr float maxStep = 0.1f; // seconds, longer frames move less
	constexpr unsigned int retryInterval = 15; // updates between tries to put an agent back onto the mesh

	// how far agents look for others and walls, in radii. The library looks at only 32 agents of its grid, which in a
	// press must not be further apart than the nearest ones, or they walk into each other
	constexpr float openRange = 8.0f;
	constexpr float crowdedRange = 3.0f;
	constexpr int crowdedNeighbours = 5;

	struct CrowdDeleter
	{
		void operator()(dtCrowd* crowd) const { dtFreeCrowd(crowd); }
	};

	struct QueryDeleter
	{
		void operator()(dtNavMeshQuery* query) const { dtFreeNavMeshQuery(query); }
	};

	struct Agent
	{
		std::uint32_t generation = 1;
		bool isUsed = false;
		int native = -1; // index in the crowd of the library
		NavigationAgentSettings settings;
		std::optional<XMFLOAT3> goal;
		NavigationAgentState state = NavigationAgentState::Idle;
		XMFLOAT3 position = {};
		bool isQueued = false;
		bool isCut = false; // the path goes only part of the way and has to be searched again
		bool isStopped = false; // at the end of its path
	};

	// a path which was found, for other agents with the same goal
	struct CachedPath
	{
		dtPolyRef goal = 0;
		std::vector<dtPolyRef> polys;
		bool isCut = false;
	};

	float GetGroundDistance(const float* a, const float* b)
	{
		return std::hypot(a[0] - b[0], a[2] - b[2]);
	}

	void CheckSettings(const NavigationAgentSettings& settings, float maxRadius)
	{
		THROW_INTERNAL_ERROR_IF("Radius and height of a navigation agent have to be positive, and the radius within the one of the crowd",
			!(settings.radius > 0.0f && settings.radius <= maxRadius && settings.height > 0.0f));
		THROW_INTERNAL_ERROR_IF("Speed, acceleration and separation of a navigation agent can't be negative",
			!(settings.speed >= 0.0f && settings.acceleration >= 0.0f && settings.separation >= 0.0f));
	}
}

struct NavigationCrowd::Impl
{
	NavigationMesh& mesh;
	NavigationCrowdSettings settings;

	std::unique_ptr<dtCrowd, CrowdDeleter> crowd;
	std::unique_ptr<dtNavMeshQuery, QueryDeleter> query;
	dtQueryFilter filter;

	std::vector<Agent> agents;
	std::vector<std::uint32_t> freeAgents;
	std::uint32_t capacity = 0;
	size_t count = 0;

	std::deque<std::uint32_t> queue; // agents which wait for a path

	// the search which is spread over updates
	struct
	{
		bool isActive = false;
		std::uint32_t agent = 0;
		dtPolyRef goal = 0;
		XMFLOAT3 goalPosition = {};
		XMFLOAT3 start = {};
	} search;

	// one more for the polygon in front of a cached path
	std::vector<dtPolyRef> path = std::vector<dtPolyRef>(maxPathPolys + 1);
	std::vector<dtPolyRef> merged;
	std::vector<CachedPath> cache;
	size_t nextCached = 0;

	std::uint64_t meshRevision = 0;
	unsigned int updateCount = 0;
	NavigationCrowdStatistics statistics;

	Impl(NavigationMesh& mesh_, const NavigationCrowdSettings& settings_)
		:
		mesh(mesh_),
		settings(settings_),
		filter(NavigationInternal::MakeFilter(settings_.filter))
	{}

	Agent* Find(AgentId id)
	{
		const std::uint32_t index = static_cast<std::uint32_t>(id) - 1;

		if (index >= agents.size() || !agents[index].isUsed || agents[index].generation != static_cast<std::uint32_t>(id >> 32))
			return nullptr;

		return &agents[index];
	}

	Agent& Get(AgentId id)
	{
		Agent* agent = Find(id);

		THROW_INTERNAL_ERROR_IF("There is no such navigation agent", agent == nullptr);

		return *agent;
	}

	void CreateCrowd(std::uint32_t newCapacity)
	{
		capacity = newCapacity;
		crowd.reset(dtAllocCrowd());

		THROW_INTERNAL_ERROR_IF("A crowd can't be made",
			!crowd || !crowd->init(static_cast<int>(capacity), settings.maxAgentRadius, &NavigationMeshAccess::GetNative(mesh)));

		*crowd->getEditableFilter(0) = filter;

		dtObstacleAvoidanceParams avoidance = *crowd->getObstacleAvoidanceParams(0);
		avoidance.velBias = 0.5f;
		avoidance.adaptiveDivs = 5;
		avoidance.adaptiveRings = 2;
		avoidance.adaptiveDepth = 2;
		crowd->setObstacleAvoidanceParams(0, &avoidance);
	}

	dtCrowdAgentParams GetParams(const NavigationAgentSettings& agentSettings) const
	{
		dtCrowdAgentParams params = {};
		params.radius = agentSettings.radius;
		params.height = agentSettings.height;
		params.maxSpeed = agentSettings.speed;
		params.maxAcceleration = agentSettings.acceleration;
		params.separationWeight = agentSettings.separation;
		params.collisionQueryRange = agentSettings.radius * openRange;
		params.pathOptimizationRange = agentSettings.radius * 30.0f;
		params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;

		if (agentSettings.separation > 0.0f)
			params.updateFlags |= DT_CROWD_SEPARATION;

		return params;
	}

	// puts the agent into the crowd of the library at the mesh near its position
	void AddNative(std::uint32_t index)
	{
		Agent& agent = agents[index];
		const XMFLOAT3 extents = { agent.settings.radius * 2.0f + 0.5f, agent.settings.height, agent.settings.radius * 2.0f + 0.5f };

		XMFLOAT3 position = agent.position;
		const bool isOnMesh = NavigationInternal::FindPoly(*query, agent.position, extents, filter, position) != 0;

		dtCrowdAgentParams params = GetParams(agent.settings);
		// how a neighbour is found again
		params.userData = reinterpret_cast<void*>(static_cast<std::uintptr_t>(index) + 1);
		agent.native = crowd->addAgent(&position.x, &params);

		THROW_INTERNAL_ERROR_IF("The crowd is full", agent.native < 0);

		if (isOnMesh && crowd->getAgent(agent.native)->state == DT_CROWDAGENT_STATE_WALKING)
		{
			agent.position = position;
			agent.state = agent.goal ? NavigationAgentState::Planning : NavigationAgentState::Idle;

			if (agent.goal)
				Enqueue(index);
		}
		else
			agent.state = NavigationAgentState::OffMesh;
	}

	void RemoveNative(Agent& agent)
	{
		if (agent.native >= 0)
			crowd->removeAgent(agent.native);

		agent.native = -1;
	}

	bool IsWalking(const Agent& agent) const
	{
		return crowd->getAgent(agent.native)->state == DT_CROWDAGENT_STATE_WALKING;
	}

	void Enqueue(std::uint32_t index)
	{
		if (!agents[index].isQueued)
		{
			agents[index].isQueued = true;
			queue.push_back(index);
		}
	}

	void Stop(Agent& agent)
	{
		if (agent.native >= 0 && IsWalking(agent))
			crowd->resetMoveTarget(agent.native);
	}

	void Grow()
	{
		CreateCrowd(capacity * 2);

		for (std::uint32_t i = 0; i < agents.size(); i++)
			if (agents[i].isUsed)
				AddNative(i);
	}

	// paths which may have changed are searched again, spread over the next updates
	void HandleMeshChange()
	{
		cache.clear();
		nextCached = 0;

		if (search.isActive)
		{
			search.isActive = false;
			agents[search.agent].isQueued = false;
			Enqueue(search.agent);
		}

		for (std::uint32_t i = 0; i < agents.size(); i++)
		{
			Agent& agent = agents[i];

			if (!agent.isUsed || !agent.goal || agent.state == NavigationAgentState::OffMesh)
				continue;

			dtCrowdAgent& native = *crowd->getEditableAgent(agent.native);

			// one which arrived stays, until it is pushed away or gets a goal
			if (agent.state == NavigationAgentState::Arrived)
				continue;

			if (agent.state == NavigationAgentState::Unreachable || agent.state == NavigationAgentState::Planning
				|| !native.corridor.isValid(maxCorridor, query.get(), &filter))
				Enqueue(i);
		}
	}

	// makes the path the one of the agent, which may have walked since the search started
	bool Apply(std::uint32_t index, const dtPolyRef* polys, int polyCount, dtPolyRef goal, const XMFLOAT3& goalPosition, bool isCut)
	{
		Agent& agent = agents[index];
		dtCrowdAgent& native = *crowd->getEditableAgent(agent.native);

		// the first polygon of the corridor which is on the path, and everything before it
		const dtPolyRef* corridor = native.corridor.getPath();
		merged.clear();

		for (int i = 0; i < native.corridor.getPathCount(); i++)
		{
			const dtPolyRef* found = std::find(polys, polys + polyCount, corridor[i]);

			if (found != polys + polyCount)
			{
				merged.assign(corridor, corridor + i);
				merged.insert(merged.end(), found, polys + polyCount);
				break;
			}
		}

		if (merged.empty())
			return false;

		if (merged.size() >= maxCorridor)
		{
			merged.resize(maxCorridor - 1);
			isCut = true;
		}

		const dtPolyRef last = merged.back();
		XMFLOAT3 target = goalPosition;

		if (last != goal)
			query->closestPointOnPoly(last, &agent.goal->x, &target.x, nullptr);

		native.corridor.setCorridor(&target.x, merged.data(), static_cast<int>(merged.size()));
		native.boundary.reset();
		native.partial = false;
		native.targetState = DT_CROWDAGENT_TARGET_VALID;
		native.targetRef = last;
		dtVcopy(native.targetPos, &target.x);
		native.targetPathqRef = DT_PATHQ_INVALID;
		native.targetReplan = false;
		native.targetReplanTime = 0.0f;

		agent.isCut = isCut;
		agent.isStopped = false;
		agent.state = last == goal || isCut ? NavigationAgentState::Moving : NavigationAgentState::Unreachable;

		return true;
	}

	// a path of another agent to the same goal which passes the start or a neighbour of it
	bool ApplyCached(std::uint32_t index, dtPolyRef start, dtPolyRef goal, const XMFLOAT3& goalPosition)
	{
		const dtNavMesh& navMesh = NavigationMeshAccess::GetNative(mesh);

		for (const CachedPath& cached : cache)
		{
			if (cached.goal != goal)
				continue;

			auto found = std::find(cached.polys.begin(), cached.polys.end(), start);
			size_t prefix = 0;

			if (found == cached.polys.end())
			{
				const dtMeshTile* tile = nullptr;
				const dtPoly* poly = nullptr;

				if (dtStatusFailed(navMesh.getTileAndPolyByRef(start, &tile, &poly)))
					return false;

				// the neighbour which is furthest along the path
				for (unsigned int link = poly->firstLink; link != DT_NULL_LINK; link = tile->links[link].next)
				{
					const auto neighbour = std::find(cached.polys.begin(), cached.polys.end(), tile->links[link].ref);

					if (neighbour != cached.polys.end() && (found == cached.polys.end() || neighbour > found))
						found = neighbour;
				}

				prefix = 1;
			}

			if (found == cached.polys.end())
				continue;

			size_t length = static_cast<size_t>(cached.polys.end() - found) + prefix;

			if (prefix != 0)
				path[0] = start;

			std::copy(found, cached.polys.end(), path.begin() + static_cast<ptrdiff_t>(prefix));

			if (Apply(index, path.data(), static_cast<int>(length), goal, goalPosition, cached.isCut))
			{
				statistics.reused++;
				return true;
			}
		}

		return false;
	}

	void Plan()
	{
		int budget = static_cast<int>(settings.searchIterations);

		// agents whose search has to wait, not to try them again in this update
		std::vector<std::uint32_t> again;

		while (budget > 0)
		{
			if (!search.isActive)
			{
				if (queue.empty())
					break;

				const std::uint32_t index = queue.front();
				queue.pop_front();

				Agent& agent = agents[index];

				if (!agent.isUsed || !agent.isQueued)
					continue;

				if (!agent.goal || agent.state == NavigationAgentState::OffMesh || !IsWalking(agent))
				{
					agent.isQueued = false;
					continue;
				}

				const dtCrowdAgent& native = *crowd->getAgent(agent.native);

				XMFLOAT3 goalPosition;
				const dtPolyRef goal = NavigationInternal::FindPoly(*query, *agent.goal, NavigationMesh::defaultSearch, filter, goalPosition);

				if (goal == 0)
				{
					agent.isQueued = false;
					agent.state = NavigationAgentState::Unreachable;
					agent.isStopped = true;
					Stop(agent);
					continue;
				}

				const dtPolyRef start = native.corridor.getFirstPoly();
				budget -= 16;

				if (ApplyCached(index, start, goal, goalPosition))
				{
					agent.isQueued = false;
					continue;
				}

				search = { true, index, goal, goalPosition, {} };
				dtVcopy(&search.start.x, native.npos);
				statistics.searches++;

				query->initSlicedFindPath(start, goal, &search.start.x, &search.goalPosition.x, &filter);
			}

			int done = 0;
			const dtStatus progress = query->updateSlicedFindPath(budget, &done);
			budget -= (std::max)(done, 1);

			if (dtStatusInProgress(progress))
				break;

			search.isActive = false;

			int polyCount = 0;
			const dtStatus status = query->finalizeSlicedFindPath(path.data(), &polyCount, maxPathPolys);

			Agent& agent = agents[search.agent];

			if (!agent.isUsed || !agent.isQueued || !agent.goal || agent.state == NavigationAgentState::OffMesh || !IsWalking(agent))
				continue;

			const bool isCut = dtStatusDetail(status, DT_OUT_OF_NODES) || dtStatusDetail(status, DT_BUFFER_TOO_SMALL);

			if (dtStatusFailed(status) || polyCount == 0 || !Apply(search.agent, path.data(), polyCount, search.goal, search.goalPosition, isCut))
			{
				again.push_back(search.agent);
				continue;
			}

			agent.isQueued = false;

			if (cache.size() < cachedPaths)
				cache.emplace_back();

			CachedPath& cached = cache[nextCached % cache.size()];
			nextCached = (nextCached + 1) % cachedPaths;

			cached.goal = search.goal;
			cached.polys.assign(path.begin(), path.begin() + polyCount);
			cached.isCut = isCut;
		}

		queue.insert(queue.end(), again.begin(), again.end());
	}

	// states of the agents from where the crowd has moved them
	void Read()
	{
		for (std::uint32_t i = 0; i < agents.size(); i++)
		{
			Agent& agent = agents[i];

			if (!agent.isUsed)
				continue;

			const dtCrowdAgent& native = *crowd->getAgent(agent.native);

			if (native.state != DT_CROWDAGENT_STATE_WALKING)
			{
				agent.state = NavigationAgentState::OffMesh;
				continue;
			}

			dtVcopy(&agent.position.x, native.npos);

			dtCrowdAgent& editable = *crowd->getEditableAgent(agent.native);

			if (native.nneis >= crowdedNeighbours)
				editable.params.collisionQueryRange = agent.settings.radius * crowdedRange;
			else if (native.nneis < crowdedNeighbours - 1)
				editable.params.collisionQueryRange = agent.settings.radius * openRange;

			if (!agent.goal || agent.isQueued || agent.isStopped
				|| (agent.state != NavigationAgentState::Moving && agent.state != NavigationAgentState::Unreachable))
				continue;

			// a path which was cut off is searched again before its end
			if (agent.isCut && native.corridor.getPathCount() < replanLength)
			{
				Enqueue(i);
				continue;
			}

			const float distance = GetGroundDistance(native.npos, native.targetPos);
			bool isThere = distance <= settings.arrivalDistance && std::fabs(native.npos[1] - native.targetPos[1]) < agent.settings.height;

			// in a crowd not everyone gets to the point: touching one which arrived there is as good
			for (int n = 0; !isThere && n < native.nneis && distance < agent.settings.radius * 30.0f; n++)
			{
				const dtCrowdAgent& other = *crowd->getAgent(native.neis[n].idx);
				const std::uint32_t otherIndex = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(other.params.userData)) - 1;

				if (otherIndex >= agents.size() || agents[otherIndex].state != NavigationAgentState::Arrived || !agents[otherIndex].goal)
					continue;

				isThere = GetGroundDistance(&agents[otherIndex].goal->x, &agent.goal->x) < agent.settings.radius
					&& GetGroundDistance(native.npos, other.npos) < agent.settings.radius + other.params.radius + 0.15f
					&& GetGroundDistance(other.npos, native.targetPos) < distance;
			}

			if (!isThere)
				continue;

			if (agent.isCut)
			{
				Enqueue(i);
				continue;
			}

			if (agent.state == NavigationAgentState::Moving)
				agent.state = NavigationAgentState::Arrived;

			agent.isStopped = true;
			Stop(agent);
		}
	}
};

NavigationCrowd::NavigationCrowd(NavigationMesh& mesh, const NavigationCrowdSettings& settings)
	:
	m_impl(std::make_unique<Impl>(mesh, settings))
{
	THROW_INTERNAL_ERROR_IF("Settings of a navigation crowd can't be used", settings.initialCapacity < 1 || !(settings.maxAgentRadius > 0.0f)
		|| settings.searchIterations < 1 || !(settings.arrivalDistance >= 0.0f));

	m_impl->query.reset(dtAllocNavMeshQuery());

	THROW_INTERNAL_ERROR_IF("A query of a navigation mesh can't be made",
		!m_impl->query || dtStatusFailed(m_impl->query->init(&NavigationMeshAccess::GetNative(mesh), 32768)));

	m_impl->CreateCrowd(settings.initialCapacity);
}

NavigationCrowd::~NavigationCrowd() = default;

NavigationCrowd::AgentId NavigationCrowd::AddAgent(const XMFLOAT3& position, const NavigationAgentSettings& settings)
{
	CheckSettings(settings, m_impl->settings.maxAgentRadius);

	if (m_impl->count >= m_impl->capacity)
		m_impl->Grow();

	std::uint32_t index = 0;

	if (m_impl->freeAgents.empty())
	{
		index = static_cast<std::uint32_t>(m_impl->agents.size());
		m_impl->agents.emplace_back();
	}
	else
	{
		index = m_impl->freeAgents.back();
		m_impl->freeAgents.pop_back();
	}

	Agent& agent = m_impl->agents[index];
	agent.isUsed = true;
	agent.settings = settings;
	agent.position = position;
	m_impl->count++;

	m_impl->AddNative(index);

	return (static_cast<AgentId>(agent.generation) << 32) | (index + 1);
}

void NavigationCrowd::RemoveAgent(AgentId id)
{
	Agent* agent = m_impl->Find(id);

	if (agent == nullptr)
		return;

	const std::uint32_t index = static_cast<std::uint32_t>(id) - 1;
	const std::uint32_t generation = agent->generation + 1;

	if (m_impl->search.isActive && m_impl->search.agent == index)
		m_impl->search.isActive = false;

	m_impl->RemoveNative(*agent);
	*agent = {};
	agent->generation = generation;

	std::erase(m_impl->queue, index);
	m_impl->freeAgents.push_back(index);
	m_impl->count--;
}

void NavigationCrowd::SetSettings(AgentId id, const NavigationAgentSettings& settings)
{
	CheckSettings(settings, m_impl->settings.maxAgentRadius);

	Agent& agent = m_impl->Get(id);
	agent.settings = settings;

	dtCrowdAgentParams params = m_impl->GetParams(settings);
	params.userData = m_impl->crowd->getAgent(agent.native)->params.userData;
	m_impl->crowd->updateAgentParameters(agent.native, &params);
}

void NavigationCrowd::SetGoal(AgentId id, const XMFLOAT3& goal)
{
	Agent& agent = m_impl->Get(id);
	const std::uint32_t index = static_cast<std::uint32_t>(id) - 1;

	agent.goal = goal;
	agent.isStopped = false;

	if (agent.state == NavigationAgentState::OffMesh)
		return;

	// it keeps walking its old path until the new one is there
	if (agent.state != NavigationAgentState::Moving)
		agent.state = NavigationAgentState::Planning;

	if (m_impl->search.isActive && m_impl->search.agent == index)
	{
		m_impl->search.isActive = false;
		agent.isQueued = false;
	}

	m_impl->Enqueue(index);
}

void NavigationCrowd::ClearGoal(AgentId id)
{
	Agent& agent = m_impl->Get(id);

	if (m_impl->search.isActive && m_impl->search.agent == static_cast<std::uint32_t>(id) - 1)
		m_impl->search.isActive = false;

	agent.goal.reset();
	agent.isQueued = false;
	std::erase(m_impl->queue, static_cast<std::uint32_t>(id) - 1);

	if (agent.state != NavigationAgentState::OffMesh)
		agent.state = NavigationAgentState::Idle;

	m_impl->Stop(agent);
}

void NavigationCrowd::SetPosition(AgentId id, const XMFLOAT3& position)
{
	Agent& agent = m_impl->Get(id);

	if (agent.state == NavigationAgentState::OffMesh || !m_impl->IsWalking(agent))
	{
		agent.position = position;
		return;
	}

	dtCrowdAgent& native = *m_impl->crowd->getEditableAgent(agent.native);

	if (GetGroundDistance(&position.x, native.npos) > 2.0f || std::fabs(position.y - native.npos[1]) > agent.settings.height)
	{
		Teleport(id, position);
		return;
	}

	native.corridor.movePosition(&position.x, m_impl->query.get(), &m_impl->filter);
	dtVcopy(native.npos, native.corridor.getPos());
	dtVcopy(&agent.position.x, native.npos);
}

void NavigationCrowd::Teleport(AgentId id, const XMFLOAT3& position)
{
	Agent& agent = m_impl->Get(id);
	const std::uint32_t index = static_cast<std::uint32_t>(id) - 1;

	if (m_impl->search.isActive && m_impl->search.agent == index)
		m_impl->search.isActive = false;

	agent.position = position;
	agent.isQueued = false;
	agent.isStopped = false;
	std::erase(m_impl->queue, index);

	m_impl->RemoveNative(agent);
	m_impl->AddNative(index);
}

void NavigationCrowd::Update(float deltaTime)
{
	Impl& impl = *m_impl;

	if (!(deltaTime > 0.0f))
		return;

	impl.updateCount++;

	const bool isChanged = impl.meshRevision != impl.mesh.GetRevision();

	if (isChanged)
	{
		impl.meshRevision = impl.mesh.GetRevision();
		impl.HandleMeshChange();
	}

	for (std::uint32_t i = 0; i < impl.agents.size(); i++)
	{
		Agent& agent = impl.agents[i];

		if (agent.isUsed && agent.state == NavigationAgentState::OffMesh && (isChanged || (impl.updateCount + i) % retryInterval == 0))
		{
			agent.isQueued = false;
			agent.isStopped = false;
			std::erase(impl.queue, i);

			impl.RemoveNative(agent);
			impl.AddNative(i);
		}
	}

	impl.Plan();
	impl.crowd->update((std::min)(deltaTime, maxStep), nullptr);
	impl.Read();
}

NavigationAgent NavigationCrowd::GetAgent(AgentId id) const
{
	const Agent& agent = m_impl->Get(id);

	NavigationAgent result;
	result.state = agent.state;
	result.position = agent.position;

	if (agent.state != NavigationAgentState::OffMesh)
		dtVcopy(&result.velocity.x, m_impl->crowd->getAgent(agent.native)->vel);

	return result;
}

size_t NavigationCrowd::GetCorners(AgentId id, std::span<XMFLOAT3> corners) const
{
	const Agent& agent = m_impl->Get(id);

	if (corners.empty() || agent.state == NavigationAgentState::OffMesh)
		return 0;

	const dtCrowdAgent& native = *m_impl->crowd->getAgent(agent.native);

	if (native.targetState != DT_CROWDAGENT_TARGET_VALID)
		return 0;

	int count = 0;
	m_impl->query->findStraightPath(native.npos, native.corridor.getTarget(), native.corridor.getPath(), native.corridor.getPathCount(),
		&corners[0].x, nullptr, nullptr, &count, static_cast<int>(corners.size()));

	return static_cast<size_t>(count);
}

NavigationCrowdStatistics NavigationCrowd::GetStatistics() const
{
	NavigationCrowdStatistics statistics = m_impl->statistics;
	statistics.agents = m_impl->count;
	statistics.waiting = m_impl->queue.size() + (m_impl->search.isActive ? 1 : 0);

	return statistics;
}

const NavigationMesh& NavigationCrowd::GetMesh() const
{
	return m_impl->mesh;
}
