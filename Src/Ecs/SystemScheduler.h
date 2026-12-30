#pragma once
#include "Includes/CppIncludes.h"

#include <deque>

class Scene;

enum class UpdateStage
{
	Fixed, // before every physics step
	Normal, // every frame, before Application::OnUpdate
	Late, // every frame, after Application::OnUpdate
	Count
};

class SystemScheduler
{
public:
	struct System
	{
		std::string name;
		std::function<void(Scene&, float)> function;
	};

public:
	void AddSystem(UpdateStage stage, std::string name, std::function<void(Scene&, float)> function);

	// runs systems of the stage in the order they were added
	void Run(UpdateStage stage, Scene& scene, float deltaTime);

	const std::deque<System>& GetSystems(UpdateStage stage) const;

private:
	// deque, so a system can add systems while it runs
	std::array<std::deque<System>, static_cast<size_t>(UpdateStage::Count)> m_systems;
};
