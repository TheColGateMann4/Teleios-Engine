#include "RenderManager.h"

#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

void RenderManager::AddRenderData(GraphicsRenderData renderData)
{
	m_newRenderData.push_back(renderData);
}

void RenderManager::AssignNewJobsToPasses(const std::vector<GeometryPass*>& renderPasses)
{
	const RenderManager::PassListByJobType wantedDataByPasses = GetWantedDataTypesByPasses(renderPasses);

	AssignRenderDataToPasses(wantedDataByPasses);
}

void RenderManager::RemoveRenderData(const std::vector<std::uint8_t>& removedIndices)
{
	std::erase_if(m_newRenderData, [&](const GraphicsRenderData& renderData)
		{
			return removedIndices[static_cast<RenderGraphicsGeometryStep*>(renderData.step)->GetSceneIndex()] != 0;
		});
}

RenderManager::PassListByJobType RenderManager::GetWantedDataTypesByPasses(const std::vector<GeometryPass*>& renderPasses) const
{
	RenderManager::PassListByJobType m_targetPasses = {};

	for (const auto& pRenderPass : renderPasses)
	{
		RenderJob::JobType wantedJob = pRenderPass->GetWantedJob();

		if (wantedJob == RenderJob::JobType::None)
			continue;

		PassList& targetVec = m_targetPasses.at(static_cast<int>(wantedJob));

		targetVec.push_back(pRenderPass);
	}

	return m_targetPasses;
}

void RenderManager::AssignRenderDataToPasses(const RenderManager::PassListByJobType& wantedJobsToPasses)
{
	for (auto& renderData : m_newRenderData)
	{
		if (renderData.type == RenderJob::JobType::None)
			continue;

		const PassList& targetPassesVector = wantedJobsToPasses.at(static_cast<int>(renderData.type));

		for (auto& targetPass : targetPassesVector)
			targetPass->AssignRenderData(renderData);
	}

	m_newRenderData.clear();
}