#pragma once
#include "Application.h"
#include "Scene/ScenePicking.h"

#include <string>
#include <vector>

// what an editor needs from the engine: nothing is simulated, what is under the mouse is picked and marked, and the tools
// dock around the scene. "Sandbox.exe -picking". A click picks, G moves the picked entity to the ground under the mouse,
// P switches the simulation, the right mouse button looks around. "-demo" picks a list of entities by itself,
// "-pictures <start of a path>" does that, saves a picture with the interface and exits
class PickingSampleApplication : public Application
{
public:
	PickingSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

public:
	// what the demo found, for "-report"
	std::string GetReportDetails();

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private:
	void LookAround(float deltaTime);
	void MoveSelectedToGround(const ScreenView& view, DirectX::XMFLOAT2 point);
	void RunDemo(const ScreenView& view, float deltaTime);
	void DrawPanel(const ScreenView& view);
	void DrawMarks(const ScreenView& view);

private:
	struct Target
	{
		Entity entity;
		DirectX::XMFLOAT3 point = {}; // which the demo picks
		PickAccuracy accuracy = PickAccuracy::Triangle;
	};

private:
	ScenePicker m_picker;
	std::vector<Target> m_targets;
	std::vector<PickHit> m_underMouse;
	std::vector<PickHit> m_demoHits;
	Entity m_selected;
	Entity m_fallingBox;
	Entity m_movedBlock;

	bool m_isLooking = false;
	bool m_isDockLayoutMade = false;

	bool m_isDemo = false;
	std::string m_pictures;
	float m_time = 0.0f;
	int m_phase = 0;
	unsigned int m_found = 0;
	bool m_didBodyFollow = false;
};
