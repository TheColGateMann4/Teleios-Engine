#pragma once
#include "Application.h"
#include "Scene/DayNightCycle.h"

// sun, moon, fog, street lamps and glass in a street of basic shapes. "Sandbox.exe -outdoor"
// "-hour <0..24>" starts paused at that hour, "-move-sun" lets the day go on from it, "-orbit" moves the camera slowly on its own
class OutdoorSampleApplication : public Application
{
public:
	OutdoorSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine);

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private:
	enum class LampMode : int
	{
		Automatic,
		On,
		Off
	};

	struct Lamp
	{
		DirectX::XMFLOAT3 position = {}; // of the light
		bool isSpot = false;

		// only while the lamp is lit
		Entity light;
		Entity bulb;
	};

private: // scene
	void CreateMaterials();
	void CreateStreet();
	void CreateBuilding(DirectX::XMFLOAT3 size, DirectX::XMFLOAT2 position, const char* material);
	void CreateLampPost(float side, float z, bool isSpot);
	void CreateGlass();
	void CreateMovingObjects();

	Entity AddBox(const char* material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position);

private: // update
	void SetLamps(bool lit);
	void UpdateLamps();
	void UpdateMovingObjects();
	void UpdateCameraOrbit();
	void DrawPanel();

private:
	DayNightCycle m_cycle;
	Entity m_sun;
	Entity m_moon;
	Entity m_camera;

	std::vector<Lamp> m_lamps;
	LampMode m_lampMode = LampMode::Automatic;
	bool m_areLampsLit = false;

	Entity m_car;
	Entity m_rotor;
	std::vector<Entity> m_orbiters;

	bool m_isOrbiting = false;
	float m_time = 0.0f;
};
