#include "NavigationSystem.h"

#include "Navigation/NavigationGeometry.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/NavigationAgentComponent.h"
#include "Scene/Components/NavigationAreaComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Scene.h"
#include "Scene/Systems/EntityOrder.h"

#include <algorithm>
#include <cmath>

namespace
{
	using DirectX::XMFLOAT3;

	// smaller movements of a body don't build tiles again
	constexpr float positionTolerance = 0.02f;
	constexpr float rotationTolerance = 0.01f;

	bool IsNear(const PhysicsPose& a, const PhysicsPose& b)
	{
		return std::fabs(a.position.x - b.position.x) <= positionTolerance && std::fabs(a.position.y - b.position.y) <= positionTolerance
			&& std::fabs(a.position.z - b.position.z) <= positionTolerance
			// q and -q are the same rotation
			&& std::fabs(a.rotation.x * b.rotation.x + a.rotation.y * b.rotation.y + a.rotation.z * b.rotation.z + a.rotation.w * b.rotation.w)
				>= 1.0f - rotationTolerance * rotationTolerance / 8.0f;
	}

	bool IsSame(const NavigationAgentSettings& a, const NavigationAgentSettings& b)
	{
		return a.radius == b.radius && a.height == b.height && a.speed == b.speed && a.acceleration == b.acceleration && a.separation == b.separation;
	}

	bool IsSame(const std::optional<XMFLOAT3>& a, const std::optional<XMFLOAT3>& b)
	{
		if (a.has_value() != b.has_value())
			return false;

		return !a || (a->x == b->x && a->y == b->y && a->z == b->z);
	}
}

NavigationSystem::NavigationSystem(NavigationMesh& mesh, const NavigationSystemSettings& settings)
	:
	m_mesh(mesh),
	m_settings(settings),
	m_crowd(mesh, settings.crowd)
{

}

void NavigationSystem::Register(Scene& scene)
{
	scene.AddSystem(UpdateStage::Normal, "navigation", [this](Scene& updated, float deltaTime) { Update(updated, deltaTime); });
}

void NavigationSystem::Update(Scene& scene, float deltaTime)
{
	if (m_settings.synchronizes)
		Synchronize(scene, true);

	m_mesh.Update();
	UpdateAgents(scene, deltaTime);
}

void NavigationSystem::Synchronize(Scene& scene)
{
	Synchronize(scene, true);
}

void NavigationSystem::Adopt(Scene& scene)
{
	Synchronize(scene, false);
}

NavigationMesh& NavigationSystem::GetMesh()
{
	return m_mesh;
}

NavigationCrowd& NavigationSystem::GetCrowd()
{
	return m_crowd;
}

NavigationCrowd::AgentId NavigationSystem::GetAgentId(Entity entity) const
{
	const auto found = m_agents.find(entity);

	return found != m_agents.end() ? found->second.id : 0;
}

void NavigationSystem::Synchronize(Scene& scene, bool marksChanged)
{
	Registry& registry = scene.GetRegistry();
	const std::uint32_t mask = m_mesh.GetSettings().layerMask;

	m_synchronization++;

	registry.ForEach<PhysicsComponent, TransformComponent>([&](Entity entity, PhysicsComponent& physics, TransformComponent& transform)
		{
			const PhysicsBodyDescription& description = physics.description;

			if (description.motionType == PhysicsMotionType::Dynamic || description.isTrigger || !(mask & (1u << description.layer))
				|| registry.Has<NavigationAgentComponent>(entity) || !scene.IsAlive(entity))
				return;

			PhysicsPose pose;
			pose.position = transform.GetPosition();
			DirectX::XMStoreFloat4(&pose.rotation, transform.GetQuaternionRotation());

			const NavigationAreaComponent* area = registry.TryGet<NavigationAreaComponent>(entity);
			const std::uint32_t surface = area != nullptr && !area->isBox && area->area < NavigationAreas::count ? area->area : NavigationAreas::ground;
			const bool isObstacle = description.motionType == PhysicsMotionType::Kinematic || surface == NavigationAreas::forbidden;

			const auto [it, isNew] = m_bodies.try_emplace(entity);
			Known& known = it->second;
			known.seen = m_synchronization;

			if (isNew)
				known.id = registry.Get<IdComponent>(entity).id;
			else if (known.area == surface && known.isObstacle == isObstacle && IsNear(known.pose, pose))
			{
				// as the mesh has it
				const NavigationSource before = { known.shape, known.pose, static_cast<std::uint8_t>(surface), isObstacle };
				m_changed.clear();

				if (known.shape == description.shape)
				{
					NavigationGeometry::GetChanges(before, known.revisions, m_changed);
					MarkChangedTerrain();
					return;
				}

				// the first change of terrain gives its body a copy of the height field: only what differs is built again
				const NavigationSource after = { description.shape, known.pose, static_cast<std::uint8_t>(surface), isObstacle };

				if (NavigationGeometry::Compare(before, after, m_changed))
				{
					NavigationGeometry::GetChanges(before, known.revisions, m_changed);

					known.shape = description.shape;
					known.revisions.clear();
					NavigationGeometry::GetChanges(after, known.revisions, m_changed);

					m_mesh.SetSource(known.id, after, false);
					MarkChangedTerrain();
					return;
				}
			}

			known.pose = pose;
			known.shape = description.shape;
			known.area = surface;
			known.isObstacle = isObstacle;

			const NavigationSource source = { description.shape, pose, static_cast<std::uint8_t>(surface), isObstacle };

			known.revisions.clear();
			NavigationGeometry::GetChanges(source, known.revisions, m_changed);

			m_mesh.SetSource(known.id, source, marksChanged || !isNew);
		});

	std::erase_if(m_bodies, [&](const auto& entry)
		{
			if (entry.second.seen == m_synchronization)
				return false;

			m_mesh.RemoveSource(entry.second.id);
			return true;
		});

	registry.ForEach<NavigationAreaComponent, TransformComponent>([&](Entity entity, NavigationAreaComponent& area, TransformComponent& transform)
		{
			if (!area.isBox || area.area >= NavigationAreas::count || !scene.IsAlive(entity))
				return;

			NavigationVolume volume;
			volume.center = transform.GetPosition();
			DirectX::XMStoreFloat4(&volume.rotation, transform.GetQuaternionRotation());
			volume.halfExtents = area.halfExtents;
			volume.area = static_cast<std::uint8_t>(area.area);

			const auto [it, isNew] = m_volumes.try_emplace(entity);
			if (isNew)
				it->second.id = registry.Get<IdComponent>(entity).id;

			it->second.seen = m_synchronization;

			// does nothing for the same volume
			m_mesh.SetVolume(it->second.id, volume, marksChanged || !isNew);
		});

	std::erase_if(m_volumes, [&](const auto& entry)
		{
			if (entry.second.seen == m_synchronization)
				return false;

			m_mesh.RemoveVolume(entry.second.id);
			return true;
		});
}

void NavigationSystem::MarkChangedTerrain()
{
	for (const NavigationBounds& bounds : m_changed)
		m_mesh.MarkChanged(bounds);
}

void NavigationSystem::UpdateAgents(Scene& scene, float deltaTime)
{
	Registry& registry = scene.GetRegistry();

	m_update++;

	// oldest first, so that the crowd is the same each time
	std::vector<Entity> added;
	size_t count = 0;

	registry.ForEach<NavigationAgentComponent, TransformComponent>([&](Entity entity, NavigationAgentComponent& component, TransformComponent& transform)
		{
			if (component.agentType != m_settings.agentType || !scene.IsAlive(entity))
				return;

			count++;

			const auto found = m_agents.find(entity);

			if (found == m_agents.end())
			{
				added.push_back(entity);
				return;
			}

			Agent& agent = found->second;
			agent.seen = m_update;

			const NavigationAgentSettings settings = { component.radius, component.height, component.speed, component.acceleration, component.separation };

			if (!IsSame(settings, agent.settings))
			{
				agent.settings = settings;
				m_crowd.SetSettings(agent.id, settings);
			}

			const XMFLOAT3 local = transform.GetPosition();
			const XMFLOAT3 feet = { local.x, local.y - component.baseOffset, local.z };

			if (!component.movesTransform)
				m_crowd.SetPosition(agent.id, feet);
			// the game has put it somewhere else
			else if (local.x != agent.position.x || local.y != agent.position.y || local.z != agent.position.z)
			{
				// the physics writes the interpolated pose of a kinematic body back, which is a little behind
				const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity);

				if (physics == nullptr || std::hypot(local.x - agent.position.x, local.z - agent.position.z) > 1.0f)
					m_crowd.SetPosition(agent.id, feet);
			}

			agent.position = local;

			if (!IsSame(component.goal, agent.goal))
			{
				agent.goal = component.goal;

				if (component.goal)
					m_crowd.SetGoal(agent.id, *component.goal);
				else
					m_crowd.ClearGoal(agent.id);
			}
		});

	if (count - added.size() != m_agents.size())
		std::erase_if(m_agents, [&](const auto& entry)
			{
				if (entry.second.seen == m_update)
					return false;

				m_crowd.RemoveAgent(entry.second.id);
				return true;
			});

	std::sort(added.begin(), added.end(), [&](Entity first, Entity second)
		{ return registry.Get<IdComponent>(first).id < registry.Get<IdComponent>(second).id; });

	for (const Entity entity : added)
	{
		const NavigationAgentComponent& component = registry.Get<NavigationAgentComponent>(entity);
		const XMFLOAT3 local = registry.Get<TransformComponent>(entity).GetPosition();

		Agent agent;
		agent.settings = { component.radius, component.height, component.speed, component.acceleration, component.separation };
		agent.id = m_crowd.AddAgent({ local.x, local.y - component.baseOffset, local.z }, agent.settings);
		agent.goal = component.goal;
		agent.position = local;
		agent.seen = m_update;

		if (agent.goal)
			m_crowd.SetGoal(agent.id, *agent.goal);

		m_agents.emplace(entity, agent);
	}

	m_crowd.Update(deltaTime);

	for (auto& [entity, agent] : m_agents)
	{
		NavigationAgentComponent& component = registry.Get<NavigationAgentComponent>(entity);
		const NavigationAgent moved = m_crowd.GetAgent(agent.id);

		component.state = moved.state;
		component.desiredVelocity = moved.velocity;

		if (!component.movesTransform || moved.state == NavigationAgentState::OffMesh)
			continue;

		TransformComponent& transform = registry.Get<TransformComponent>(entity);
		const XMFLOAT3 position = { moved.position.x, moved.position.y + component.baseOffset, moved.position.z };
		bool isMoved = false;

		// setting the same position would mark the entity as moved
		if (std::fabs(position.x - agent.position.x) > 0.0005f || std::fabs(position.y - agent.position.y) > 0.0005f
			|| std::fabs(position.z - agent.position.z) > 0.0005f)
		{
			transform.SetPosition(position);
			agent.position = position;
			isMoved = true;
		}

		const float speedSquared = moved.velocity.x * moved.velocity.x + moved.velocity.z * moved.velocity.z;

		if (isMoved && component.turnSpeed > 0.0f && speedSquared > 0.04f)
		{
			const DirectX::XMVECTOR current = transform.GetQuaternionRotation();
			const DirectX::XMVECTOR wanted = DirectX::XMQuaternionRotationRollPitchYaw(0.0f, std::atan2(moved.velocity.x, moved.velocity.z), 0.0f);
			const float dot = std::fabs(DirectX::XMVectorGetX(DirectX::XMQuaternionDot(current, wanted)));
			const float angle = 2.0f * std::acos((std::min)(1.0f, dot));

			if (angle > 0.001f)
				transform.SetQuaternionRotation(DirectX::XMQuaternionSlerp(current, wanted, (std::min)(1.0f, component.turnSpeed * deltaTime / angle)));
		}

		// a kinematic body of the agent follows, otherwise it would set the transform back
		if (PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity))
			if (physics->description.motionType == PhysicsMotionType::Kinematic && isMoved)
			{
				DirectX::XMFLOAT4 rotation;
				DirectX::XMStoreFloat4(&rotation, transform.GetQuaternionRotation());
				physics->body->SetKinematicTarget(position, rotation);
			}
	}
}
