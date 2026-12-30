#include "SteamAudioSimulation.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <chrono>

using SteamAudioConversions::CheckStatus;
using SteamAudioConversions::ToIpl;

namespace
{
	constexpr int maxOcclusionSamples = 32;

	bool IsMaterialValid(const AudioMaterial& material)
	{
		const float values[] = { material.absorption.x, material.absorption.y, material.absorption.z, material.scattering,
			material.transmission.x, material.transmission.y, material.transmission.z };

		return std::all_of(std::begin(values), std::end(values), [](float value) { return value >= 0.0f && value <= 1.0f; });
	}
}

SteamAudioSimulation::SteamAudioSimulation(IPLContext context, const AudioSystemOptions& options)
	:
	m_context(context),
	m_isOffline(options.IsOffline()),
	m_rayCount(options.GetReflectionRayCount()),
	m_bounceCount(options.GetReflectionBounceCount()),
	m_duration(options.GetReflectionDuration())
{
	try
	{
		IPLSceneSettings sceneSettings = {};
		sceneSettings.type = IPL_SCENETYPE_DEFAULT;

		CheckStatus(iplSceneCreate(context, &sceneSettings, &m_scene), "Failed to create audio scene");
		iplSceneCommit(m_scene);

		IPLSimulationSettings settings = {};
		settings.flags = IPL_SIMULATIONFLAGS_DIRECT;
		settings.sceneType = IPL_SCENETYPE_DEFAULT;
		settings.reflectionType = IPL_REFLECTIONEFFECTTYPE_CONVOLUTION;
		settings.maxNumOcclusionSamples = maxOcclusionSamples;
		settings.samplingRate = static_cast<IPLint32>(options.GetSampleRate());
		settings.frameSize = static_cast<IPLint32>(options.GetFrameSize());

		CheckStatus(iplSimulatorCreate(context, &settings, &m_directSimulator), "Failed to create audio simulator");
		iplSimulatorSetScene(m_directSimulator, m_scene);
		iplSimulatorCommit(m_directSimulator);

		if (options.GetMaxReflectingSources() == 0)
			return;

		settings.flags = IPL_SIMULATIONFLAGS_REFLECTIONS;
		settings.maxNumRays = static_cast<IPLint32>(m_rayCount);
		settings.numDiffuseSamples = 32;
		settings.maxDuration = m_duration;
		settings.maxOrder = reflectionsOrder;
		settings.maxNumSources = static_cast<IPLint32>(options.GetMaxReflectingSources());
		// one thread offline, so results do not depend on scheduling
		settings.numThreads = m_isOffline ? 1 : static_cast<IPLint32>(options.GetSimulationThreadCount());

		CheckStatus(iplSimulatorCreate(context, &settings, &m_reflectionsSimulator), "Failed to create audio reflections simulator");
		iplSimulatorSetScene(m_reflectionsSimulator, m_scene);
		iplSimulatorCommit(m_reflectionsSimulator);

		if (!m_isOffline)
			m_worker = std::thread(&SteamAudioSimulation::Work, this);
	}
	catch (...)
	{
		Release();
		throw;
	}
}

SteamAudioSimulation::~SteamAudioSimulation()
{
	Release();
}

void SteamAudioSimulation::Release() noexcept
{
	if (m_worker.joinable())
	{
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_isQuitting = true;
		}

		m_condition.notify_all();
		m_worker.join();
	}

	for (const std::unique_ptr<Emitter>& emitter : m_emitters)
	{
		iplSourceRelease(&emitter->directSource);
		iplSourceRelease(&emitter->reflectionsSource);
	}

	for (IPLSource& source : m_removedDirectSources)
		iplSourceRelease(&source);

	for (const std::unique_ptr<Mesh>& mesh : m_meshes)
		ReleaseMesh(*mesh);

	m_emitters.clear();
	m_meshes.clear();
	m_removedDirectSources.clear();

	iplSimulatorRelease(&m_reflectionsSimulator);
	iplSimulatorRelease(&m_directSimulator);
	iplSceneRelease(&m_scene);
}

void SteamAudioSimulation::ReleaseMesh(Mesh& mesh) noexcept
{
	iplInstancedMeshRelease(&mesh.instancedMesh);
	iplStaticMeshRelease(&mesh.staticMesh);
	iplSceneRelease(&mesh.subScene);
}

SteamAudioSimulation::Emitter* SteamAudioSimulation::CreateEmitter(bool hasReflections)
{
	std::unique_ptr<Emitter> emitter = std::make_unique<Emitter>();
	m_emitters.reserve(m_emitters.size() + 1);
	m_removedDirectSources.reserve(m_emitters.size() + m_removedDirectSources.size() + 1);

	IPLSourceSettings settings = { IPL_SIMULATIONFLAGS_DIRECT };
	CheckStatus(iplSourceCreate(m_directSimulator, &settings, &emitter->directSource), "Failed to create audio simulation source");

	if (hasReflections && m_reflectionsSimulator != nullptr)
	{
		settings.flags = IPL_SIMULATIONFLAGS_REFLECTIONS;

		const IPLerror status = iplSourceCreate(m_reflectionsSimulator, &settings, &emitter->reflectionsSource);

		if (status != IPL_STATUS_SUCCESS)
			iplSourceRelease(&emitter->directSource);

		CheckStatus(status, "Failed to create audio reflections source");
	}

	// only the game thread uses the direct simulator
	iplSourceAdd(emitter->directSource, m_directSimulator);
	m_isDirectDirty = true;

	m_emitters.push_back(std::move(emitter));

	return m_emitters.back().get();
}

void SteamAudioSimulation::DestroyEmitter(Emitter* pEmitter) noexcept
{
	iplSourceRemove(pEmitter->directSource, m_directSimulator);
	m_removedDirectSources.push_back(pEmitter->directSource); // reserved when it was created
	pEmitter->directSource = nullptr;
	m_isDirectDirty = true;

	// the reflections part stays until the worker is idle
	pEmitter->isDestroyed = true;
}

SteamAudioSimulation::Mesh* SteamAudioSimulation::CreateMesh(const AudioMeshDescription& description)
{
	THROW_INTERNAL_ERROR_IF("Audio mesh needs vertices and indices", description.vertices.empty() || description.indices.empty());
	THROW_INTERNAL_ERROR_IF("Audio mesh index count has to be a multiple of 3", description.indices.size() % 3 != 0);
	THROW_INTERNAL_ERROR_IF("Audio material values have to be in range from 0 to 1", !IsMaterialValid(description.material));

	const AudioPose pose = SteamAudioConversions::CheckPose(description.pose);

	std::vector<IPLVector3> vertices;
	vertices.reserve(description.vertices.size());

	for (const DirectX::XMFLOAT3& vertex : description.vertices)
	{
		THROW_INTERNAL_ERROR_IF("Audio mesh vertices have to be finite", !std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z));

		// vertices of a static mesh are placed here, movable ones keep local space
		if (description.isMovable)
			vertices.push_back(ToIpl(vertex));
		else
		{
			DirectX::XMFLOAT3 placed;
			DirectX::XMStoreFloat3(&placed, DirectX::XMVectorAdd(
				DirectX::XMVector3Rotate(DirectX::XMLoadFloat3(&vertex), DirectX::XMLoadFloat4(&pose.rotation)),
				DirectX::XMLoadFloat3(&pose.position)));

			vertices.push_back(ToIpl(placed));
		}
	}

	std::vector<IPLTriangle> triangles(description.indices.size() / 3);

	for (size_t i = 0; i < description.indices.size(); i++)
	{
		THROW_INTERNAL_ERROR_IF("Audio mesh index is out of range", description.indices[i] >= description.vertices.size());

		triangles[i / 3].indices[i % 3] = static_cast<IPLint32>(description.indices[i]);
	}

	std::vector<IPLint32> materialIndices(triangles.size(), 0);

	const AudioMaterial& source = description.material;
	IPLMaterial material = { { source.absorption.x, source.absorption.y, source.absorption.z }, source.scattering,
		{ source.transmission.x, source.transmission.y, source.transmission.z } };

	IPLStaticMeshSettings settings = {};
	settings.numVertices = static_cast<IPLint32>(vertices.size());
	settings.numTriangles = static_cast<IPLint32>(triangles.size());
	settings.numMaterials = 1;
	settings.vertices = vertices.data();
	settings.triangles = triangles.data();
	settings.materialIndices = materialIndices.data();
	settings.materials = &material;

	std::unique_ptr<Mesh> mesh = std::make_unique<Mesh>();
	mesh->isMovable = description.isMovable;
	m_meshes.reserve(m_meshes.size() + 1);

	try
	{
		if (mesh->isMovable)
		{
			IPLSceneSettings sceneSettings = {};
			sceneSettings.type = IPL_SCENETYPE_DEFAULT;

			CheckStatus(iplSceneCreate(m_context, &sceneSettings, &mesh->subScene), "Failed to create audio scene");
			CheckStatus(iplStaticMeshCreate(mesh->subScene, &settings, &mesh->staticMesh), "Failed to create audio mesh");

			// nothing else uses this scene yet
			iplStaticMeshAdd(mesh->staticMesh, mesh->subScene);
			iplSceneCommit(mesh->subScene);

			IPLInstancedMeshSettings instanceSettings = { mesh->subScene, SteamAudioConversions::ToMatrix(pose) };
			CheckStatus(iplInstancedMeshCreate(m_scene, &instanceSettings, &mesh->instancedMesh), "Failed to create audio mesh instance");
		}
		else
			CheckStatus(iplStaticMeshCreate(m_scene, &settings, &mesh->staticMesh), "Failed to create audio mesh");
	}
	catch (...)
	{
		ReleaseMesh(*mesh);
		throw;
	}

	m_meshes.push_back(std::move(mesh));

	return m_meshes.back().get();
}

void SteamAudioSimulation::SetMeshPose(Mesh& mesh, const AudioPose& pose)
{
	THROW_OBJECT_STATE_ERROR_IF("Only movable audio geometry can change its pose", !mesh.isMovable);

	mesh.newTransform = SteamAudioConversions::ToMatrix(SteamAudioConversions::CheckPose(pose));
}

void SteamAudioSimulation::DestroyMesh(Mesh* pMesh) noexcept
{
	pMesh->isDestroyed = true;
}

void SteamAudioSimulation::CommitDirect()
{
	if (!m_isDirectDirty)
		return;

	iplSimulatorCommit(m_directSimulator);

	for (IPLSource& source : m_removedDirectSources)
		iplSourceRelease(&source);

	m_removedDirectSources.clear();
	m_isDirectDirty = false;
}

void SteamAudioSimulation::SetDirectInputs(Emitter& emitter, IPLSimulationInputs& inputs)
{
	iplSourceSetInputs(emitter.directSource, IPL_SIMULATIONFLAGS_DIRECT, &inputs);
}

void SteamAudioSimulation::RunDirect(const IPLCoordinateSpace3& listener)
{
	IPLSimulationSharedInputs sharedInputs = {};
	sharedInputs.listener = listener;

	iplSimulatorSetSharedInputs(m_directSimulator, IPL_SIMULATIONFLAGS_DIRECT, &sharedInputs);
	iplSimulatorRunDirect(m_directSimulator);
}

IPLDirectEffectParams SteamAudioSimulation::GetDirectOutputs(Emitter& emitter) const
{
	IPLSimulationOutputs outputs = {};
	iplSourceGetOutputs(emitter.directSource, IPL_SIMULATIONFLAGS_DIRECT, &outputs);

	return outputs.direct;
}

bool SteamAudioSimulation::IsIdle() const
{
	return !m_isBusy;
}

void SteamAudioSimulation::HoldWorker(bool isHeld)
{
	THROW_OBJECT_STATE_ERROR_IF("The audio worker can be held only in offline mode", !m_isOffline);

	m_isBusy = isHeld;
}

void SteamAudioSimulation::Synchronize()
{
	if (!IsIdle())
		return;

	CollectResults();
	ApplyChanges();
}

bool SteamAudioSimulation::HasGeometry() const
{
	return std::any_of(m_meshes.begin(), m_meshes.end(), [](const std::unique_ptr<Mesh>& mesh) { return mesh->isAdded && !mesh->isDestroyed; });
}

void SteamAudioSimulation::CollectResults()
{
	if (!m_hasResults)
		return;

	for (const std::unique_ptr<Emitter>& emitter : m_emitters)
	{
		emitter->hasCurrentIr = emitter->isInRun;

		if (!emitter->isInRun)
			continue;

		IPLSimulationOutputs outputs = {};
		iplSourceGetOutputs(emitter->reflectionsSource, IPL_SIMULATIONFLAGS_REFLECTIONS, &outputs);

		// a handle to a buffer which Steam Audio hands over to the audio thread by itself
		emitter->reflectionsIr = outputs.reflections.ir;
	}

	m_hasResults = false;
}

void SteamAudioSimulation::ApplyChanges()
{
	bool isSceneDirty = false;
	bool isSimulatorDirty = false;

	for (const std::unique_ptr<Mesh>& mesh : m_meshes)
	{
		if (mesh->isDestroyed)
		{
			if (!mesh->isAdded)
				continue;

			if (mesh->isMovable)
				iplInstancedMeshRemove(mesh->instancedMesh, m_scene);
			else
				iplStaticMeshRemove(mesh->staticMesh, m_scene);

			isSceneDirty = true;
			continue;
		}

		if (!mesh->isAdded)
		{
			if (mesh->isMovable)
				iplInstancedMeshAdd(mesh->instancedMesh, m_scene);
			else
				iplStaticMeshAdd(mesh->staticMesh, m_scene);

			mesh->isAdded = true;
			isSceneDirty = true;
		}

		if (mesh->newTransform)
		{
			iplInstancedMeshUpdateTransform(mesh->instancedMesh, m_scene, *mesh->newTransform);
			mesh->newTransform.reset();
			isSceneDirty = true;
		}
	}

	for (const std::unique_ptr<Emitter>& emitter : m_emitters)
	{
		if (emitter->reflectionsSource == nullptr)
			continue;

		if (emitter->isDestroyed && emitter->isReflectionsAdded)
		{
			iplSourceRemove(emitter->reflectionsSource, m_reflectionsSimulator);
			isSimulatorDirty = true;
		}
		else if (!emitter->isDestroyed && !emitter->isReflectionsAdded)
		{
			iplSourceAdd(emitter->reflectionsSource, m_reflectionsSimulator);
			emitter->isReflectionsAdded = true;
			isSimulatorDirty = true;
		}
	}

	if (isSceneDirty)
	{
		iplSceneCommit(m_scene);
		m_sceneRevision++;
	}

	if (m_reflectionsSimulator != nullptr && (isSceneDirty || isSimulatorDirty))
		iplSimulatorCommit(m_reflectionsSimulator);

	// released only after commits without them
	std::erase_if(m_meshes, [this](const std::unique_ptr<Mesh>& mesh)
	{
		if (mesh->isDestroyed)
			ReleaseMesh(*mesh);

		return mesh->isDestroyed;
	});

	std::erase_if(m_emitters, [](const std::unique_ptr<Emitter>& emitter)
	{
		if (emitter->isDestroyed)
			iplSourceRelease(&emitter->reflectionsSource);

		return emitter->isDestroyed;
	});
}

void SteamAudioSimulation::RunReflections(const IPLCoordinateSpace3& listener, std::vector<std::pair<Emitter*, IPLSimulationInputs>>& sources)
{
	if (m_reflectionsSimulator == nullptr || !IsIdle())
		return;

	// the random generator of a simulator advances, so running the same simulation again gives other results.
	// offline the previous ones are kept until something changes
	if (m_isOffline && HasSameInputs(listener, sources))
		return;

	for (const std::unique_ptr<Emitter>& emitter : m_emitters)
		emitter->isInRun = false;

	bool hasSource = false;

	for (auto& [pEmitter, inputs] : sources)
	{
		if (!pEmitter->isReflectionsAdded)
			continue;

		// sources which are not selected have no flags set, which turns them off
		iplSourceSetInputs(pEmitter->reflectionsSource, IPL_SIMULATIONFLAGS_REFLECTIONS, &inputs);

		pEmitter->isInRun = (inputs.flags & IPL_SIMULATIONFLAGS_REFLECTIONS) != 0;
		hasSource = hasSource || pEmitter->isInRun;
	}

	m_hasResults = true;

	if (!hasSource)
		return;

	IPLSimulationSharedInputs sharedInputs = {};
	sharedInputs.listener = listener;
	sharedInputs.numRays = static_cast<IPLint32>(m_rayCount);
	sharedInputs.numBounces = static_cast<IPLint32>(m_bounceCount);
	sharedInputs.duration = m_duration;
	sharedInputs.order = reflectionsOrder;
	sharedInputs.irradianceMinDistance = 1.0f;

	iplSimulatorSetSharedInputs(m_reflectionsSimulator, IPL_SIMULATIONFLAGS_REFLECTIONS, &sharedInputs);

	if (m_isOffline)
	{
		RunReflectionsTimed();
		CollectResults();
		return;
	}

	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_isBusy = true;
	}

	m_condition.notify_one();
}

float SteamAudioSimulation::GetLastSimulationMs() const noexcept
{
	return m_lastSimulationMs.load(std::memory_order_relaxed);
}

void SteamAudioSimulation::RunReflectionsTimed()
{
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	iplSimulatorRunReflections(m_reflectionsSimulator);
	const float elapsedMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
	m_lastSimulationMs.store(elapsedMs, std::memory_order_relaxed);
}

bool SteamAudioSimulation::HasSameInputs(const IPLCoordinateSpace3& listener, const std::vector<std::pair<Emitter*, IPLSimulationInputs>>& sources)
{
	std::vector<float> current = { static_cast<float>(m_sceneRevision) };
	bool hasAllResults = true;

	const auto add = [&current](const IPLCoordinateSpace3& space)
	{
		for (const IPLVector3& vector : { space.right, space.up, space.ahead, space.origin })
			current.insert(current.end(), { vector.x, vector.y, vector.z });
	};

	add(listener);

	for (const auto& [pEmitter, inputs] : sources)
		if ((inputs.flags & IPL_SIMULATIONFLAGS_REFLECTIONS) != 0)
		{
			add(inputs.source);
			hasAllResults = hasAllResults && pEmitter->hasCurrentIr;
		}

	const bool isSame = hasAllResults && current == m_lastInputs;
	m_lastInputs = std::move(current);

	return isSame;
}

void SteamAudioSimulation::Work()
{
	std::unique_lock<std::mutex> lock(m_mutex);

	while (true)
	{
		m_condition.wait(lock, [this]() { return m_isBusy || m_isQuitting; });

		if (m_isQuitting)
			return;

		lock.unlock();
		RunReflectionsTimed();
		lock.lock();

		m_isBusy = false;
	}
}
