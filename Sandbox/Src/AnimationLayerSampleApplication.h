#pragma once
#include "Application.h"

// animation layers and aiming on a walking character, and a weapon as a view model with a scope. "Sandbox.exe -anim-layers"
// "-view <character|scope|wall|mirror>" puts the camera there, "-textures off" turns the render textures off,
// "-report <seconds>" prints timings of that time, after a warm-up
class AnimationLayerSampleApplication : public Application
{
public:
	AnimationLayerSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine);

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;
	virtual void OnLateUpdate(float deltaTime) override;

private:
	enum class View
	{
		Character,
		Scope,
		Wall,
		Mirror
	};

private: // scene
	void CreateSurroundings();
	void CreateScreens();
	void CreateCharacter();
	void CreateWeapon();

	// a cube as a child of the weapon
	Entity AddPart(const char* name, const char* material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, float pitch = 0.0f);
	// without the frustum lines of EntityFactory::CreateCamera
	Entity AddTextureCamera(const char* name, float fovAngleY, float farZ);

private: // update
	void UpdateCharacter(float deltaTime);
	void UpdateMirrorCamera();
	void DrawPanel();
	void UpdateReport(float deltaTime);

private:
	View m_view = View::Wall;

	Entity m_camera;
	Entity m_weapon;
	Entity m_character;
	Entity m_target;
	Entity m_scopeCamera;
	Entity m_monitorCamera;
	Entity m_mirrorCamera;

	// the character
	std::size_t m_armLayer = 0;
	std::uint32_t m_chestJoint = 0;
	std::uint32_t m_headJoint = 0;
	DirectX::XMFLOAT3 m_chestAxis = {}; // of the joint, which points to the front of the character
	DirectX::XMFLOAT3 m_headAxis = {};
	float m_frontYaw = 0.0f; // of the model
	float m_walkAngle = -DirectX::XM_PIDIV2;
	float m_time = 0.0f;

	// panel
	bool m_isWalking = true;
	float m_armWeight = 1.0f;
	bool m_isChestAiming = true;
	bool m_isHeadAiming = true;
	bool m_isScopeRaised = false;
	bool m_areTexturesOn = true;
	int m_monitorInterval = 4;

	// "-report"
	float m_reportDuration = 0.0f; // 0 without a report
	float m_reportTime = 0.0f;
	double m_cpuSum = 0.0;
	double m_gpuSum = 0.0;
	double m_textureSum = 0.0;
	double m_viewModelSum = 0.0;
	unsigned int m_sampleCount = 0;
};
