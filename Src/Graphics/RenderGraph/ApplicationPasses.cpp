#include "ApplicationPasses.h"

#include "RenderPass/RenderPass.h"
#include "RenderPass/Geometry/GeometryPass.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	// the profilers keep the pointer also after the pass is gone
	const char* InternName(std::string name)
	{
		static std::set<std::string> names;

		return names.insert(std::move(name)).first->c_str();
	}
}

void ApplicationPasses::Add(RenderStage stage, std::shared_ptr<RenderPass> pass, RenderPassResources* resources)
{
	THROW_OBJECT_STATE_ERROR_IF("Passes can't be added from inside of a pass", m_lockCount != 0);
	THROW_INTERNAL_ERROR_IF("Tried to add no pass", !pass);
	THROW_INTERNAL_ERROR_IF("Tried to add a pass to a stage which doesn't exist", static_cast<unsigned int>(stage) >= static_cast<unsigned int>(RenderStage::Count));
	// meshes are sorted into the passes by their JobType, and an application has none of its own
	THROW_INTERNAL_ERROR_IF("A GeometryPass can't be added, it would need a JobType of its own", dynamic_cast<GeometryPass*>(pass.get()) != nullptr);
	THROW_OBJECT_STATE_ERROR_IF("A pass can only be added once, create a new one", pass->m_wasAdded);

	size_t count = 0;

	for (const std::vector<Entry>& passes : m_stages)
		count += passes.size();

	THROW_OBJECT_STATE_ERROR_IF("Too many passes of the application", count >= maxPasses);

	pass->ValidateStage(stage);

	pass->m_wasAdded = true;
	pass->m_pStageResources = resources;

	const char* name = InternName(pass->GetName());

	GetPasses(stage).push_back({ std::move(pass), name });
}

void ApplicationPasses::Remove(const RenderPass& pass)
{
	THROW_OBJECT_STATE_ERROR_IF("Passes can't be removed from inside of a pass", m_lockCount != 0);

	for (std::vector<Entry>& passes : m_stages)
	{
		const auto it = std::find_if(passes.begin(), passes.end(), [&](const Entry& entry) { return entry.pass.get() == &pass; });

		if (it == passes.end())
			continue;

		// one which was never initialized holds nothing of the renderer and can be added again
		if (!it->isInitialized)
			it->pass->m_wasAdded = false;

		it->pass->m_pStageResources = nullptr;
		m_removed.push_back(std::move(it->pass));
		passes.erase(it);

		return;
	}

	THROW_INTERNAL_ERROR("Tried to remove a pass which isn't added");
}

std::vector<std::shared_ptr<RenderPass>> ApplicationPasses::TakeRemoved()
{
	return std::exchange(m_removed, {});
}

std::vector<ApplicationPasses::Entry>& ApplicationPasses::GetPasses(RenderStage stage)
{
	return m_stages.at(static_cast<size_t>(stage));
}

void ApplicationPasses::SetInitialized(Entry& entry)
{
	entry.isInitialized = true;
}
