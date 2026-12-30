#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/RenderGraph/RenderJob/RenderJob.h"
#include "Graphics/RenderGraph/RenderPass/Geometry/GeometryPass.h"
#include "Graphics/RenderGraph/RenderJob/GraphicsRenderData.h"

class RenderManager
{
	using PassList = std::vector<GeometryPass*>;
	using PassListByJobType = std::array<PassList, static_cast<int>(RenderJob::JobType::Count)>;

public:
	void AddRenderData(GraphicsRenderData renderData);

	void AssignNewJobsToPasses(const std::vector<GeometryPass*>& renderPasses);

	// forgets render data which wasn't assigned yet, of steps whose scene index is flagged
	void RemoveRenderData(const std::vector<std::uint8_t>& removedIndices);

private:
	RenderManager::PassListByJobType GetWantedDataTypesByPasses(const std::vector<GeometryPass*>& renderPasses) const;

	void AssignRenderDataToPasses(const RenderManager::PassListByJobType& wantedJobsToPasses);

private:
	std::vector<GraphicsRenderData> m_newRenderData;
};