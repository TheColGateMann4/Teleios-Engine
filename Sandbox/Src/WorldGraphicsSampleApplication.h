#pragma once
#include "Application.h"
#include "Scene/DayNightCycle.h"
#include "Scene/Decals.h"

// grass, trees with levels of detail, decals and a lake on uneven ground. "Sandbox.exe -world-gfx"
// "-view grass|lod|decals|water" starts at that place, "-hour <0..24>" at that hour, "-move" moves the camera back and forth
class WorldGraphicsSampleApplication : public Application
{
public:
	WorldGraphicsSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine);

public:
	// numbers of the scene, for "-report"
	std::string GetReportDetails();

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private: // scene
	void CreateMaterials();
	void CreateGround();
	void CreateWalls();
	void CreateTrees();
	void CreateGrass();
	void CreateDecals();
	void CreateLake();

	void AddDecal(const char* name, std::shared_ptr<const DecalMaterial> material, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 rotation, DirectX::XMFLOAT3 size, int sortOrder = 0);

private: // update
	void DrawPanel();
	void MoveCamera();
	void ApplyDecalSettings();

private:
	DayNightCycle m_cycle;
	Entity m_sun;
	Entity m_moon;
	Entity m_camera;
	Entity m_grass;
	Entity m_water;

	std::vector<Entity> m_decals;
	std::vector<Entity> m_leveled; // trunks and crowns

	std::string m_view;
	DirectX::XMFLOAT3 m_cameraPosition = {};
	DirectX::XMFLOAT3 m_cameraRotation = {};
	bool m_isMoving = false;
	float m_time = 0.0f;

	bool m_showDecals = true;
	float m_decalOpacity = 1.0f;
};
