#pragma once
#include "Application.h"
#include "Navigation/NavigationMesh.h"
#include "Scene/NavigationDebugDraw.h"
#include "Scene/Systems/NavigationSystem.h"
#include "Terrain/TerrainTileData.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

// a crowd which finds its way over terrain, steps, a ramp and around walls. "Sandbox.exe -navigation"
// Left click sends it to a place, B drops a wall in front of it or takes it away, G sends it to the other side,
// M shows the mesh, T the tiles, P the paths. R raises and F lowers the ground under the cursor.
// "-agents <1..2000>" sets the size of the crowd, "-demo" does all of it by itself, "-debug" shows the lines
class NavigationSampleApplication : public Application
{
public:
	NavigationSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

public:
	// numbers of the run, for "-report"
	std::string GetReportDetails();

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private: // scene
	void CreateTerrain();
	void CreateObstacles();
	void CreateCrowd();

private: // update
	void AddBox(const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, PhysicsMotionType type, Entity* created = nullptr);
	void ToggleWall();
	void SendTo(DirectX::XMFLOAT3 goal);
	void SendToOtherSide();
	std::optional<DirectX::XMFLOAT3> FindTarget();
	void EditGround(DirectX::XMFLOAT3 position, float metres);
	void RunDemo(float deltaTime);
	void UpdateChecks();
	void DrawPanel();

private:
	unsigned int m_agentCount = 300;
	bool m_isDemo = false;

	// destroyed before the scene, whose system calls the navigation
	std::unique_ptr<NavigationMesh> m_mesh;
	std::unique_ptr<NavigationSystem> m_navigation;
	NavigationDebugDraw m_debugDraw;
	NavigationDebugOptions m_debugOptions;

	std::shared_ptr<const TerrainTileData> m_tile;
	std::vector<Entity> m_agents;
	Entity m_wall;
	bool m_isEastGoal = true;

	// demo
	float m_time = 0.0f;
	unsigned int m_demoStep = 0;

	// measured
	float m_milliseconds = 0.0f;
	float m_millisecondsSum = 0.0f;
	float m_longestMilliseconds = 0.0f;
	float m_synchronizeSum = 0.0f;
	float m_longestSynchronize = 0.0f;
	unsigned int m_measurements = 0;
	float m_buildMilliseconds = 0.0f; // of the whole mesh at the start
	unsigned int m_insideWall = 0; // agents seen inside of the wall
	unsigned int m_mostArrived = 0;
};
