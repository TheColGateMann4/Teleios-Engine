#pragma once
#include "Application.h"
#include "PlaygroundControls.h"
#include "PlaygroundCourse.h"
#include "PlaygroundDemo.h"
#include "PlayerCharacter.h"
#include "Vehicle.h"

// a walking character, a door, a vehicle and jointed bodies, on the engine interfaces only. "Sandbox.exe -playground"
// "-demo" runs through it without a user
class PlaygroundSampleApplication : public Application
{
public:
	PlaygroundSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine);

	// for the report
	std::string GetReportDetails();

protected:
	virtual void InitializeScene() override;
	virtual void OnFixedUpdate(float fixedDeltaTime) override;
	virtual void OnUpdate(float deltaTime) override;
	virtual void OnLateUpdate(float deltaTime) override;

private:
	// an entity which follows a body, at a pose relative to it
	struct Attachment
	{
		Entity entity;
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	};

	struct PieceVisual
	{
		size_t piece = 0;
		Attachment attachment;
	};

private: // scene
	void CreateCourseEntities();
	void CreateCharacterEntities();
	void CreateVehicleEntities();
	Attachment CreateAttachment(const PrimitiveDescription& description, const std::string& material, DirectX::XMFLOAT3 position, std::string name);
	std::string AddColored(const std::string& name, DirectX::XMFLOAT3 color, float roughness = 0.8f, float metalness = 0.0f);
	void Place(const Attachment& attachment, const PhysicsPose& parent);

private: // interaction
	void ReadInput(float deltaTime);
	void EnterOrLeaveVehicle();
	bool IsNearVehicle() const;
	void Reset();
	void OnContact(const PhysicsContactEvent& event);
	void UpdateVisuals();
	void UpdateCamera(float deltaTime);
	void DrawPanel();

private:
	bool m_isDemo;

	std::unique_ptr<PlaygroundCourse> m_course;
	std::unique_ptr<PlayerCharacter> m_character;
	std::unique_ptr<Vehicle> m_vehicle;
	std::unique_ptr<PlaygroundDemo> m_demo;
	PlaygroundControls m_controls;

	std::vector<PieceVisual> m_pieceVisuals;
	std::vector<Attachment> m_characterVisuals;
	std::vector<Attachment> m_vehicleVisuals;
	std::array<Attachment, Vehicle::wheelCount> m_wheels = {};
	std::array<Attachment, Vehicle::wheelCount> m_spokes = {};

	CharacterInput m_characterInput;
	VehicleInput m_vehicleInput;
	bool m_isDriving = false;

	float m_cameraYaw = 0.0f;
	float m_cameraPitch = 0.35f;
	float m_cameraZoom = 1.0f;
	float m_cameraDistance = 6.0f;
	std::optional<float> m_cameraHeight;
	std::optional<float> m_wantedCameraYaw; // of the demo
	float m_timeWithoutLook = 10.0f;

	float m_vibrationTime = 0.0f;
	float m_vibration = 0.0f;
};
