#pragma once
#include "WorldCar.h"

#include "Scene/WorldStreaming.h"

#include <memory>
#include <optional>

class JobSystem;
class Scene;

// the world of the world sample in a scene, with or without Graphics: its regions and the car which one of them brings.
// The car belongs to its region while it stays there and is released once it has left it
class WorldSession
{
public:
	static constexpr float loadRadius = 480.0f;
	static constexpr float unloadRadius = 600.0f;

public:
	WorldSession(Scene& scene, JobSystem& jobs, const SceneLoadContext& context, const WorldStreamingOptions& options = { loadRadius, unloadRadius });

	WorldSession(const WorldSession&) = delete;
	WorldSession& operator=(const WorldSession&) = delete;

public:
	// before every physics step. A car without loaded ground below it waits where it is
	void FixedUpdate(float deltaTime, const VehicleInput& input);

	// once a frame, after SetPoints of the streaming
	void Update();

public:
	WorldStreaming& GetStreaming();
	const WorldStreaming& GetStreaming() const;

	// null while its region is not loaded and it never left it
	WorldCar* GetCar();

	bool IsCarReleased() const;
	DirectX::XMFLOAT3 GetCarPosition() const; // the zero vector without a car

	// regions which were created and unloaded so far
	unsigned int GetLoadCount() const;
	unsigned int GetUnloadCount() const;

	// of every region which was loaded, with what could not be loaded
	const std::vector<std::string>& GetIssues() const;

private:
	void OnLoaded(WorldRegionCoordinates region, std::span<const Entity> entities, std::span<const std::string> issues);
	void OnUnload(std::span<const Entity> entities);

private:
	Scene& m_scene;
	PhysicsWorld& m_world;
	std::unique_ptr<WorldStreaming> m_streaming;
	std::optional<WorldCar> m_car;
	WorldRegionCoordinates m_carHome;
	bool m_isCarReleased = false;
	unsigned int m_loadCount = 0;
	unsigned int m_unloadCount = 0;
	std::vector<std::string> m_issues;
};
