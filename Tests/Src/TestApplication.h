#pragma once
#include "AudioTestTools.h"

#include "HeadlessApplication.h"
#include "Scene/Components/TransformComponent.h"

// headless application whose parts and hooks are open to tests
class TestApplication : public HeadlessApplication
{
public:
	TestApplication()
		:
		HeadlessApplication(AudioTestTools::GetOptions())
	{

	}

public:
	using HeadlessApplication::physics;
	using HeadlessApplication::audio;
	using HeadlessApplication::scene;

	std::function<void()> initializeScene;
	std::function<void(float)> fixedUpdate;
	std::function<void(float)> update;
	std::function<void(float)> lateUpdate;

public:
	TransformComponent& GetTransform(Entity entity)
	{
		return scene.GetRegistry().Get<TransformComponent>(entity);
	}

	Entity CreateEntityAt(const std::string& name, DirectX::XMFLOAT3 position)
	{
		const Entity entity = scene.CreateEntity(name);
		GetTransform(entity).SetPosition(position);

		return entity;
	}

	// steps and renders in blocks, the application updates the audio system itself
	AudioTestTools::Samples StepAndRender(float seconds)
	{
		using namespace AudioTestTools;

		const size_t blockCount = static_cast<size_t>(std::ceil(seconds / blockTime));

		Samples samples(blockCount * frameSize * 2, 0.0f);

		for (size_t block = 0; block < blockCount; block++)
		{
			Step(blockTime);
			audio->Render(std::span<float>(samples).subspan(block * frameSize * 2, frameSize * 2));
		}

		return samples;
	}

protected:
	virtual void InitializeScene() override
	{
		if (initializeScene)
			initializeScene();
	}

	virtual void OnFixedUpdate(float fixedDeltaTime) override
	{
		if (fixedUpdate)
			fixedUpdate(fixedDeltaTime);
	}

	virtual void OnUpdate(float deltaTime) override
	{
		if (update)
			update(deltaTime);
	}

	virtual void OnLateUpdate(float deltaTime) override
	{
		if (lateUpdate)
			lateUpdate(deltaTime);
	}
};
