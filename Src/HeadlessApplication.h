#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/Scene.h"
#include "Scene/SceneEndpoints.h"
#include "Physics/PhysicsWorld.h"
#include "Audio/AudioSystem.h"
#include "System/JobSystem.h"

#include <atomic>

// application without a window and a GPU, for dedicated servers and tests
// runs physics, systems, transforms and audio. The scene can't have meshes, since those need Graphics
class HeadlessApplication
{
public:
	HeadlessApplication(const HeadlessApplication&) = delete;

	// by default audio is offline, so no sound device is opened. std::nullopt makes no audio system at all, as a
	// server needs none: loaded scenes then have no audio components
	HeadlessApplication(const std::optional<AudioSystemOptions>& audioOptions = GetOfflineAudioOptions());

	virtual ~HeadlessApplication() = default;

	static AudioSystemOptions GetOfflineAudioOptions();

public:
	// calls InitializeScene and updates transforms, only the first call does anything
	void Initialize();

	// one frame, initializes first if needed
	void Step(float deltaTime);

	// steps in real time, one frame every frameTime seconds, until RequestExit is called
	void Run(float frameTime);

	// can be called from any thread, also before Run
	void RequestExit();

protected:
	// as in Application: without it nothing is simulated, bodies follow entities which are moved and the audio is muted
	void SetSimulating(bool isSimulating);
	bool IsSimulating() const;

protected: // hooks for derived applications
	// called once, by Initialize
	virtual void InitializeScene();

	// called before every physics step, which can happen zero or many times in a frame
	virtual void OnFixedUpdate(float fixedDeltaTime);

	// called every frame, after the Normal systems and before the Late ones
	virtual void OnUpdate(float deltaTime);

	// called every frame after the Late systems, right before the scene is updated
	virtual void OnLateUpdate(float deltaTime);

private:
	bool m_isInitialized = false;
	bool m_isSimulating = true;
	bool m_wasAudioPaused = false; // before the simulation was stopped
	std::atomic<bool> m_isExitRequested = false;

protected:
	// jobs may not use the scene, the registry, Graphics, ResourceList or the profiler, none of them has locks
	// what a job captures has to live until it is done: members of a derived application are destroyed before the job system
	JobSystem jobs; // has to outlive the scene, audio and physics
	std::unique_ptr<PhysicsWorld> physics; // has to outlive the scene, whose entities own bodies
	std::unique_ptr<AudioSystem> audio; // null without audio options. Has to outlive the scene, whose entities own sources and geometry
	Scene scene;
	EventHub events; // endpoints of scene files, which the game listens to
	SceneEndpoints endpoints{ events, scene };
};
