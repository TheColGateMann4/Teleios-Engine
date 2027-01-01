#include "WorldSession.h"
#include "WorldBuilder.h"

#include "Assets/DataFile.h"
#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"
#include "Scene/WorldDescription.h"

#include <cmath>

WorldSession::WorldSession(Scene& scene, JobSystem& jobs, const SceneLoadContext& context, const WorldStreamingOptions& options)
	:
	m_scene(scene),
	m_world(*context.physics)
{
	SceneLoadContext worldContext = context;
	worldContext.assets = &WorldFiles::GetLibrary();

	const std::shared_ptr<const WorldDescription> world = DataFile::Load<WorldDescription>(*worldContext.assets, WorldFiles::definitionPath);

	m_streaming = std::make_unique<WorldStreaming>(*world, jobs, scene, worldContext, options);
	m_streaming->SetLoadedCallback([this](WorldRegionCoordinates region, std::span<const Entity> entities, std::span<const std::string> issues)
		{
			OnLoaded(region, entities, issues);
		});
	m_streaming->SetUnloadCallback([this](WorldRegionCoordinates, std::span<const Entity> entities) { OnUnload(entities); });
}

void WorldSession::FixedUpdate(float deltaTime, const VehicleInput& input)
{
	if (!m_car)
		return;

	Vehicle& vehicle = m_car->GetVehicle();
	const PhysicsPose pose = vehicle.GetBody().GetPose();

	if (m_streaming->GetState(m_streaming->GetCoordinates(pose.position)) != WorldRegionState::Loaded)
	{
		DirectX::XMFLOAT3 forward;
		DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), DirectX::XMLoadFloat4(&pose.rotation)));

		vehicle.Teleport(pose.position, std::atan2(forward.x, forward.z));

		return;
	}

	vehicle.StorePose();
	vehicle.FixedUpdate(deltaTime, input);
}

void WorldSession::Update()
{
	if (m_car && !m_isCarReleased && m_streaming->GetCoordinates(GetCarPosition()) != m_carHome)
	{
		m_streaming->Release(m_car->GetEntity());
		m_isCarReleased = true;
	}

	m_streaming->Update();
}

void WorldSession::OnLoaded(WorldRegionCoordinates region, std::span<const Entity> entities, std::span<const std::string> issues)
{
	m_loadCount++;
	m_issues.insert(m_issues.end(), issues.begin(), issues.end());

	for (const Entity entity : entities)
	{
		if (!m_scene.IsAlive(entity) || !m_scene.GetDisplayName(entity).starts_with(WorldCar::name))
			continue;

		// the file doesn't know that the car has left, so it brings it again
		if (m_car)
			m_scene.DestroyEntity(entity);
		else
		{
			m_car.emplace(m_scene, m_world, entity);
			m_carHome = region;
		}

		break;
	}
}

void WorldSession::OnUnload(std::span<const Entity> entities)
{
	m_unloadCount++;

	if (m_car && !m_isCarReleased && std::ranges::contains(entities, m_car->GetEntity()))
		m_car.reset();
}

WorldStreaming& WorldSession::GetStreaming()
{
	return *m_streaming;
}

const WorldStreaming& WorldSession::GetStreaming() const
{
	return *m_streaming;
}

WorldCar* WorldSession::GetCar()
{
	return m_car ? &*m_car : nullptr;
}

bool WorldSession::IsCarReleased() const
{
	return m_isCarReleased;
}

DirectX::XMFLOAT3 WorldSession::GetCarPosition() const
{
	return m_car ? m_car->GetVehicle().GetBody().GetPose().position : DirectX::XMFLOAT3{ 0.0f, 0.0f, 0.0f };
}

unsigned int WorldSession::GetLoadCount() const
{
	return m_loadCount;
}

unsigned int WorldSession::GetUnloadCount() const
{
	return m_unloadCount;
}

const std::vector<std::string>& WorldSession::GetIssues() const
{
	return m_issues;
}
