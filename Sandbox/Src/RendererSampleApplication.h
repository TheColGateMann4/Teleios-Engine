#pragma once
#include "Application.h"
#include "RendererSampleEffects.h"
#include "System/InputActions.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

class MeshGeometry;

// extends the renderer without a change of the engine: surface shaders and passes of an application, on stations
// beside each other, and behind them a mesh which is made in code and instances with their own values. "Sandbox.exe -renderer"
// 1 to 7 turn the passes on and off, - and = change the last one, 0 turns all off, 8 debug lines, V the view model, C the next view.
// "-effects <all or names>" starts with them on, "-view <0..7>" at a view, "-demo" shows everything in turn
class RendererSampleApplication : public Application
{
public:
	RendererSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

public:
	// numbers of the run, for "-report"
	std::string GetReportDetails();

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private: // scene
	void RegisterSurfaceShaders();
	void CreateMaterials();
	void CreateEnvironment();

	// one for each station, from left to right
	void CreateFlagStation(float x);
	void CreateDissolveStation(float x);
	void CreateCoreStation(float x);
	void CreateShieldStation(float x);
	void CreateCharacterStation(float x);

	// behind the others
	void CreateMeshStation();
	void CreateInstanceStation();

	Entity CreatePedestal(float x, const std::string& material);
	// a material of the application's surface shader 'shader', added under 'name'
	std::shared_ptr<Material> AddSurfaceMaterial(const std::string& name, const std::string& shader, DirectX::XMFLOAT3 color = { 0.8f, 0.8f, 0.8f },
		float opacity = 1.0f);

private: // update
	void AnimateStations(float deltaTime);
	void AnimateMeshStation(float deltaTime);
	void AnimateInstances();
	void DrawDebugLines();
	void HandleKeys();
	void RunDemo(float deltaTime);
	void SetView(unsigned int view);
	void SetViewModel(bool isShown);
	void CreateViewModel();
	void SetAllEffects(bool isOn);
	void DrawPanel();
	void DrawLabels();

private:
	InputActionMap m_input;
	RendererSampleEffects m_effects;
	RendererEffect m_selected = RendererEffect::Count; // which - and = change

	Entity m_camera;
	Entity m_viewModel;
	bool m_isViewModelShown = false;
	Entity m_shieldCube;

	std::vector<std::shared_ptr<const MeshGeometry>> m_shapes; // which the mesh station shows in turn
	Entity m_shape;
	size_t m_shapeIndex = 0;
	float m_shapeTime = 0.0f;
	std::vector<Entity> m_instances;
	bool m_areLinesShown = false;

	std::shared_ptr<Material> m_dissolve;
	std::shared_ptr<Material> m_flag;
	std::shared_ptr<Material> m_core;

	unsigned int m_view = 0;
	float m_time = 0.0f;
	bool m_isDissolving = true;

	// arguments
	std::string m_startEffects;
	unsigned int m_startView = 0;
	bool m_isDemo = false;
	int m_demoStep = -1;
	float m_demoTime = 0.0f;
};
