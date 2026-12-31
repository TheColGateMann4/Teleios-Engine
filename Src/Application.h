#pragma once
#include "Includes/CppIncludes.h"
#include "System/Time.h"
#include "System/Window.h"
#include "Graphics/Core/Graphics.h"
#include "Scene/Scene.h"
#include "Graphics/Core/Pipeline.h"
#include "Physics/PhysicsWorld.h"
#include "Audio/AudioSystem.h"

class Application
{
public:
	Application(const Application&) = delete;

	Application(unsigned int width, unsigned int height, const char* name);

	virtual ~Application();

public:
	int Run();

	void Update();

protected:
	// ends Run after the current frame, which returns this code
	void RequestExit(int exitCode);

protected: // hooks for derived applications
	// called once, between beginning and finishing scene initialization
	virtual void InitializeScene();

	// called before every physics step, which can happen zero or many times in a frame
	virtual void OnFixedUpdate(float fixedDeltaTime);

	// called every frame, after the Normal systems and before the Late ones
	virtual void OnUpdate(float deltaTime);

	// called every frame after the Late systems, right before the scene is updated
	virtual void OnLateUpdate(float deltaTime);

private:
	const char* m_name;
	std::optional<int> m_exitCode;

protected:
	Time time;
	Window window;
	Graphics graphics;
	std::unique_ptr<PhysicsWorld> physics; // has to outlive the scene, whose entities own bodies
	std::unique_ptr<AudioSystem> audio; // has to outlive the scene, whose entities own sources and geometry
	Scene scene;
};