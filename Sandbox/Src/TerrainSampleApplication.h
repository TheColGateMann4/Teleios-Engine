#pragma once
#include "Application.h"
#include "Terrain/TerrainTileData.h"

#include <deque>
#include <memory>
#include <string>
#include <vector>

// tiles of terrain made in code, with hills, a steep rock, a path, a hole with a room below, meshes, grass and balls which
// fall onto the colliders. "Sandbox.exe -terrain"
// "-view near|far|border|hole|spot|high|grazing" starts at that place, "-tiles <2..8>" sets the tiles per side, "-drop"
// drops balls at the start, "-move" moves the camera forwards and back, "-cycle" removes and adds
// a tile all the time. "-levels" and "-wire" show levels of detail and triangles, "-no-terrain-shadows" keeps the
// terrain out of the shadow maps, "-crack" paints the sky magenta, so that any gap in the ground shows
class TerrainSampleApplication : public Application
{
public:
	TerrainSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

public:
	// numbers of the scene, for "-report"
	std::string GetReportDetails();

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private: // scene
	void CreateTerrain();
	void CreateObjects();
	void CreateRoom();
	void CreateGrass();
	void CreateLights();
	void SetCamera();

	std::shared_ptr<const TerrainTileData> CreateTile(float cornerX, float cornerZ) const;

	void AddTile(size_t index);

private: // update
	void ToggleTile();
	void MoveCamera(float deltaTime);
	void DropBall(DirectX::XMFLOAT3 position);
	void DrawPanel();

private:
	std::vector<std::shared_ptr<const TerrainTileData>> m_tiles; // row after row along X
	std::vector<Entity> m_tileEntities; // same, a removed one is null
	std::deque<Entity> m_balls; // oldest first
	Entity m_camera;
	DirectX::XMFLOAT3 m_cameraPosition = {};
	float m_cameraYaw = 0.0f;
	float m_time = 0.0f;
	bool m_isMoving = false;
	bool m_isCycling = false;
	unsigned int m_frame = 0;

	std::string m_view;
	int m_tilesPerSide = 2;
	bool m_dropsAtStart = false;
	bool m_isCrackCheck = false;
	unsigned int m_dropped = 0;
};
