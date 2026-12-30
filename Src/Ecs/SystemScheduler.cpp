#include "SystemScheduler.h"
#include "Macros/ErrorMacros.h"

void SystemScheduler::AddSystem(UpdateStage stage, std::string name, std::function<void(Scene&, float)> function)
{
	THROW_INTERNAL_ERROR_IF("System had no function", !function);

	m_systems.at(static_cast<size_t>(stage)).push_back({ std::move(name), std::move(function) });
}

void SystemScheduler::Run(UpdateStage stage, Scene& scene, float deltaTime)
{
	std::deque<System>& systems = m_systems.at(static_cast<size_t>(stage));

	for (size_t i = 0; i < systems.size(); i++)
		systems[i].function(scene, deltaTime);
}

const std::deque<SystemScheduler::System>& SystemScheduler::GetSystems(UpdateStage stage) const
{
	return m_systems.at(static_cast<size_t>(stage));
}
