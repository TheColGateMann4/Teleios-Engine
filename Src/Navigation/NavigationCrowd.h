#pragma once
#include "Navigation/NavigationMesh.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>

struct NavigationAgentSettings
{
	float radius = 0.4f; // metres, not more than the one of the mesh, or the agent reaches into walls
	float height = 1.8f;
	float speed = 3.5f; // metres a second
	float acceleration = 8.0f;
	float separation = 2.0f; // how much agents keep away from each other, 0 is only not to overlap
};

enum class NavigationAgentState : std::uint8_t
{
	Idle, // no goal
	Planning, // waits for its first path
	Moving,
	Arrived,
	Unreachable, // the goal can't be reached, the agent goes as near to it as it can
	OffMesh // there is no mesh where the agent is
};

struct NavigationAgent
{
	NavigationAgentState state = NavigationAgentState::Idle;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f }; // of the feet, on the mesh
	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f }; // wanted by path and avoidance
};

struct NavigationCrowdSettings
{
	std::uint32_t initialCapacity = 256; // grows when there are more agents
	float maxAgentRadius = 0.6f; // larger ones cost more and crowd worse
	// steps of path searches in each Update, which spreads many or long searches over frames
	std::uint32_t searchIterations = 8192;
	// how near to its goal an agent has to come
	float arrivalDistance = 0.25f;
	NavigationFilter filter;
};

struct NavigationCrowdStatistics
{
	size_t agents = 0;
	size_t waiting = 0; // for a path
	std::uint64_t searches = 0;
	std::uint64_t reused = 0; // paths taken from another agent with the same goal
};

// agents which walk on a mesh and avoid each other. Their positions are their feet. Main thread only, as the changes
// of the mesh, which has to outlive the crowd
class NavigationCrowd
{
public:
	using AgentId = std::uint64_t; // 0 is no agent

public:
	explicit NavigationCrowd(NavigationMesh& mesh, const NavigationCrowdSettings& settings = {});
	~NavigationCrowd();

	NavigationCrowd(const NavigationCrowd&) = delete;
	NavigationCrowd& operator=(const NavigationCrowd&) = delete;

public:
	AgentId AddAgent(const DirectX::XMFLOAT3& position, const NavigationAgentSettings& settings = {});
	void RemoveAgent(AgentId agent);

	void SetSettings(AgentId agent, const NavigationAgentSettings& settings);

	void SetGoal(AgentId agent, const DirectX::XMFLOAT3& goal);
	void ClearGoal(AgentId agent);

	// where the agent really is, for a game which moves it itself. Far from the last position it is a Teleport
	void SetPosition(AgentId agent, const DirectX::XMFLOAT3& position);
	void Teleport(AgentId agent, const DirectX::XMFLOAT3& position);

	// plans paths and moves the agents
	void Update(float deltaTime);

	NavigationAgent GetAgent(AgentId agent) const;

	// corners of the path which is left, the first one is the agent. Returns how many were written
	size_t GetCorners(AgentId agent, std::span<DirectX::XMFLOAT3> corners) const;

	NavigationCrowdStatistics GetStatistics() const;
	const NavigationMesh& GetMesh() const;

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
