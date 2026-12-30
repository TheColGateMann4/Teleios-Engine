#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/RenderGraph/RenderJob/RenderJob.h"
#include "Graphics/RenderGraph/RenderPass/Geometry/GeometryPass.h"
#include "Graphics/RenderGraph/RenderJob/GraphicsRenderData.h"
#include <unordered_set>

class RenderStep;

class RenderManager
{
	using PassList = std::vector<GeometryPass*>;
	using PassListByJobType = std::array<PassList, static_cast<int>(RenderJob::JobType::Count)>;

public:
	void AddRenderData(GraphicsRenderData renderData);

	void AssignNewJobsToPasses(const std::vector<GeometryPass*>& renderPasses);

	// forgets render data of steps which are about to be destroyed
	void RemoveRenderData(const std::unordered_set<const RenderStep*>& steps);

private:
	RenderManager::PassListByJobType GetWantedDataTypesByPasses(const std::vector<GeometryPass*>& renderPasses) const;

	void AssignRenderDataToPasses(const RenderManager::PassListByJobType& wantedJobsToPasses);

private:
	std::vector<GraphicsRenderData> m_submitedRenderData;
	std::vector<GraphicsRenderData> m_newRenderData;
};