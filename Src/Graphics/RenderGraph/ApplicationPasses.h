#pragma once
#include "Includes/CppIncludes.h"
#include "RenderStage.h"

#include <array>
#include <set>
#include <string>

class RenderPass;
class RenderPassResources;

// the passes which the application added, in the order of each stage. Holds no GPU objects of its own,
// RenderStages initializes and draws them
class ApplicationPasses
{
public:
	// over all stages, so that the GPU profiler has a step for each
	static constexpr size_t maxPasses = 48;

	struct Entry
	{
		std::shared_ptr<RenderPass> pass;
		const char* name; // of the profilers, which keep the pointer
		bool isInitialized = false;
	};

	// while one lives, passes can neither be added nor removed
	class Lock
	{
	public:
		explicit Lock(ApplicationPasses& passes) : m_passes(passes) { m_passes.m_lockCount++; }
		~Lock() { m_passes.m_lockCount--; }

		Lock(const Lock&) = delete;
		Lock& operator=(const Lock&) = delete;

	private:
		ApplicationPasses& m_passes;
	};

public:
	// passes of a stage run in the order they were added
	void Add(RenderStage stage, std::shared_ptr<RenderPass> pass, RenderPassResources* resources = nullptr);
	void Remove(const RenderPass& pass);

	// of the removed passes, whose GPU objects may still be in use
	std::vector<std::shared_ptr<RenderPass>> TakeRemoved();

	std::vector<Entry>& GetPasses(RenderStage stage);

	void SetInitialized(Entry& entry);

private:
	std::array<std::vector<Entry>, static_cast<size_t>(RenderStage::Count)> m_stages;
	std::vector<std::shared_ptr<RenderPass>> m_removed;
	unsigned int m_lockCount = 0;
};
