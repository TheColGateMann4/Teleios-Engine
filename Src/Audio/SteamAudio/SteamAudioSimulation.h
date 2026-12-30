#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioGeometry.h"
#include "Audio/AudioSystem.h"

#include <phonon.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

// internal to the Steam Audio backend
// owns the acoustic scene and both simulators. Direct sound and reflections use separate simulators,
// so sources can be added to the direct one while the worker thread simulates reflections
// everything is called from the game thread
class SteamAudioSimulation
{
public:
	// ambisonics order of the reflections, 1 gives them a direction. Anything above 0 needs the patched port in VcpkgPorts:
	// the unpatched Steam Audio 4.8.1 does an aligned load on misaligned data in ArrayMath::multiplyAccumulate, which crashes Release builds
	static constexpr int reflectionsOrder = 1;
	static constexpr int reflectionsChannelCount = (reflectionsOrder + 1) * (reflectionsOrder + 1);

	// a source as the simulators know it
	struct Emitter
	{
		IPLSource directSource = nullptr;
		IPLSource reflectionsSource = nullptr; // nullptr without reflections

		bool isReflectionsAdded = false; // committed to the reflections simulator
		bool isDestroyed = false;
		bool isInRun = false; // part of the reflections run which was started last
		bool isSelected = false; // wants to be part of the next run
		bool isExpected = false; // near enough to be selected, once the simulator has it

		IPLReflectionEffectIR reflectionsIr = nullptr; // valid for the life of the source once set
		bool hasCurrentIr = false; // the last finished run simulated this source
	};

	struct Mesh
	{
		IPLStaticMesh staticMesh = nullptr;
		IPLScene subScene = nullptr; // movable meshes are instances of their own scene
		IPLInstancedMesh instancedMesh = nullptr;

		bool isMovable = false;
		bool isAdded = false;
		bool isDestroyed = false;
		std::optional<IPLMatrix4x4> newTransform;
	};

public:
	SteamAudioSimulation(IPLContext context, const AudioSystemOptions& options);
	SteamAudioSimulation(const SteamAudioSimulation&) = delete;
	SteamAudioSimulation& operator=(const SteamAudioSimulation&) = delete;
	~SteamAudioSimulation();

public: // objects, changes are queued until they are safe to apply
	Emitter* CreateEmitter(bool hasReflections);
	void DestroyEmitter(Emitter* pEmitter) noexcept;

	Mesh* CreateMesh(const AudioMeshDescription& description);
	void SetMeshPose(Mesh& mesh, const AudioPose& pose);
	void DestroyMesh(Mesh* pMesh) noexcept;

public: // direct sound, on the game thread
	void CommitDirect();
	void SetDirectInputs(Emitter& emitter, IPLSimulationInputs& inputs);
	void RunDirect(const IPLCoordinateSpace3& listener);
	IPLDirectEffectParams GetDirectOutputs(Emitter& emitter) const;

public: // reflections
	// true when the worker is not simulating, only then the calls below are allowed
	bool IsIdle() const;

	// for tests: offline there is no worker, this makes reflections behave as if it were busy
	void HoldWorker(bool isHeld);

	// takes the results of a finished run, then applies queued changes
	void Synchronize();

	bool HasGeometry() const;

	// sources which are selected are simulated, offline on the calling thread
	void RunReflections(const IPLCoordinateSpace3& listener, std::vector<std::pair<Emitter*, IPLSimulationInputs>>& sources);
	float GetLastSimulationMs() const noexcept;

private:
	void Release() noexcept;
	void ReleaseMesh(Mesh& mesh) noexcept;
	void CollectResults();
	void ApplyChanges();
	void RunReflectionsTimed();
	void Work();

	// everything a reflections run depends on
	bool HasSameInputs(const IPLCoordinateSpace3& listener, const std::vector<std::pair<Emitter*, IPLSimulationInputs>>& sources);

private:
	const IPLContext m_context;
	const bool m_isOffline;
	const unsigned int m_rayCount;
	const unsigned int m_bounceCount;
	const float m_duration;

	IPLScene m_scene = nullptr;
	IPLSimulator m_directSimulator = nullptr;
	IPLSimulator m_reflectionsSimulator = nullptr;

	std::vector<std::unique_ptr<Emitter>> m_emitters;
	std::vector<std::unique_ptr<Mesh>> m_meshes;
	std::vector<IPLSource> m_removedDirectSources; // released after a commit

	bool m_isDirectDirty = false;
	bool m_hasResults = false;
	unsigned int m_sceneRevision = 0;
	std::vector<float> m_lastInputs; // offline only

	std::thread m_worker;
	std::mutex m_mutex;
	std::condition_variable m_condition;
	std::atomic<bool> m_isBusy = false;
	bool m_isQuitting = false;
	std::atomic<float> m_lastSimulationMs = 0.0f;
};
