#include "HeadlessApplication.h"
#include "Terrain/TerrainEditing.h"
#include "System/Time.h"
#include "Macros/ErrorMacros.h"

#include <thread>

HeadlessApplication::HeadlessApplication(const std::optional<AudioSystemOptions>& audioOptions)
	:
	physics(PhysicsWorld::Create()),
	audio(audioOptions ? AudioSystem::Create(*audioOptions) : nullptr),
	scene()
{
	scene.SetJobSystem(&jobs);
}

AudioSystemOptions HeadlessApplication::GetOfflineAudioOptions()
{
	AudioSystemOptions options;
	options.SetOffline(true);

	return options;
}

void HeadlessApplication::Initialize()
{
	if (m_isInitialized)
		return;

	m_isInitialized = true;

	InitializeScene();

	scene.UpdateHeadless();
}

void HeadlessApplication::Step(float deltaTime)
{
	Initialize();

	// same order as in Application::Update
	const bool isSimulating = m_isSimulating;
	const float simulationTime = isSimulating ? deltaTime : 0.0f;

	if (isSimulating)
	{
		physics->Update(deltaTime, [this](float fixedDeltaTime)
			{
				scene.StorePhysicsPoses();

				scene.RunSystems(UpdateStage::Fixed, fixedDeltaTime);

				scene.UpdateFixedCoroutines(fixedDeltaTime);

				OnFixedUpdate(fixedDeltaTime);

				// changed terrain is under the bodies before they move
				TerrainEditing::ApplyChanges(scene);

				endpoints.ConnectPhysics(*physics);
			});

		scene.ApplyPhysicsPoses(physics->GetInterpolationAlpha());
	}
	else
		TerrainEditing::ApplyChanges(scene);

	jobs.UpdateMainThread(0.002f);

	if (isSimulating)
	{
		scene.RunSystems(UpdateStage::Normal, deltaTime);

		scene.UpdateTimersAndCoroutines(deltaTime);
	}

	OnUpdate(deltaTime);

	scene.UpdateAnimations(simulationTime);

	if (isSimulating)
		scene.RunSystems(UpdateStage::Late, deltaTime);

	OnLateUpdate(deltaTime);

	if (isSimulating)
		scene.UpdateEndOfFrameCoroutines();
	else
		scene.MoveBodiesToEntities();

	scene.UpdateHeadless();

	if (audio != nullptr)
		scene.UpdateAudio(*audio, deltaTime);
}

void HeadlessApplication::SetSimulating(bool isSimulating)
{
	if (isSimulating == m_isSimulating)
		return;

	m_isSimulating = isSimulating;

	if (isSimulating)
		scene.MoveBodiesToEntities();

	if (audio == nullptr)
		return;

	if (isSimulating)
		audio->GetMasterBus().SetMuted(m_wasAudioMuted);
	else
	{
		m_wasAudioMuted = audio->GetMasterBus().IsMuted();
		audio->GetMasterBus().SetMuted(true);
	}
}

bool HeadlessApplication::IsSimulating() const
{
	return m_isSimulating;
}

void HeadlessApplication::Run(float frameTime)
{
	THROW_INTERNAL_ERROR_IF("Frame time has to be positive", !(frameTime > 0.0f) || !std::isfinite(frameTime));

	Initialize();

	const auto frameDuration = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<float>(frameTime));

	Time time;
	std::chrono::steady_clock::time_point nextFrame = std::chrono::steady_clock::now();

	while (!m_isExitRequested)
	{
		// after a slow frame the following ones are not rushed to catch up
		nextFrame = std::max(nextFrame + frameDuration, std::chrono::steady_clock::now());

		std::this_thread::sleep_until(nextFrame);

		Step(time.Mark());
	}
}

void HeadlessApplication::RequestExit()
{
	m_isExitRequested = true;
}

void HeadlessApplication::InitializeScene()
{

}

void HeadlessApplication::OnFixedUpdate(float fixedDeltaTime)
{

}

void HeadlessApplication::OnUpdate(float deltaTime)
{

}

void HeadlessApplication::OnLateUpdate(float deltaTime)
{

}
