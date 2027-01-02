#pragma once
#include "Includes/CppIncludes.h"
#include "System/Time.h"
#include "System/Window.h"
#include "Graphics/Core/Graphics.h"
#include "Scene/Scene.h"
#include "Scene/SceneEndpoints.h"
#include "Scene/SceneUi.h"
#include "Graphics/Core/Pipeline.h"
#include "Physics/PhysicsWorld.h"
#include "Audio/AudioSystem.h"
#include "System/JobSystem.h"
#include "Ui/UiSystem.h"

// what Application::Update draws and does by itself. An application which has its own, such as an editor, switches it off
struct ApplicationTools
{
	// windows of ImGui, which are still only drawn while ImGui is visible
	bool sceneInspector = true;
	bool input = true;
	bool renderer = true;
	bool profiler = true; // also the overlay with the times of the frame
	bool audio = true;

	// keys
	bool escapeKey = true; // switches between mouse look and a free cursor
	bool insertKey = true; // shows and hides ImGui
	bool demoKey = true; // `~, the demo window of ImGui

	// moves the active camera, if it has a FreeCameraComponent
	bool freeCamera = true;

	// loads the UI documents of the scene (UiDocumentComponent). An editor, whose screen they would cover, doesn't
	bool sceneUi = true;
};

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

protected:
	// without it physics, Fixed, Normal and Late systems, timers, coroutines and animations don't run, time stands still
	// for particles and surface shaders, and the master bus is muted. Bodies follow entities which are moved meanwhile.
	// Input, the interface, OnUpdate, OnLateUpdate, jobs, the camera, the scene and rendering go on. Resuming doesn't
	// catch up on the time which passed
	void SetSimulating(bool isSimulating);
	bool IsSimulating() const;

	// switches between mouse look and a free cursor, such as while a button is held
	void SetCursorLocked(bool locked);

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
	// jobs may not use the scene, the registry, Graphics, ResourceList or the profiler, none of them has locks
	// what a job captures has to live until it is done: members of a derived application are destroyed before the job system
	JobSystem jobs; // has to outlive the scene, audio and physics
	std::unique_ptr<PhysicsWorld> physics; // has to outlive the scene, whose entities own bodies
	std::unique_ptr<AudioSystem> audio; // has to outlive the scene, whose entities own sources and geometry
	Scene scene;
	EventHub events; // endpoints of scene files and UI files, which the game listens to
	SceneEndpoints endpoints{ events, scene };
	UiSystem ui; // of the game, the tools use ImGui
	SceneUi sceneUi{ scene, ui }; // the documents of the scene
	ApplicationTools builtInTools;

private:
	bool m_isCursorFreedByUi = false;
	bool m_isSimulating = true;
	bool m_wasAudioPaused = false; // before the simulation was stopped
};