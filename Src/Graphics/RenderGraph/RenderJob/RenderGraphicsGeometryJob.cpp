#include "RenderGraphicsGeometryJob.h"

#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"
#include "Graphics/RenderGraph/RenderPass/Geometry/GeometryPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"

#include "Includes/BindablesInclude.h"
#include "Scene/Material.h"

#include "Graphics/Core/Pix.h"

RenderGraphicsGeometryJob::RenderGraphicsGeometryJob(GraphicsRenderData renderData, GeometryPass* pass, const GeometryJobCache::Key& groupKey)
	:
	GraphicsRenderJob(renderData.type),
	m_groupKey(groupKey),
	m_instancingAllowed(static_cast<RenderGraphicsGeometryStep*>(renderData.step)->IsInstancingAllowed()),
	m_pass(pass)
{
	AddInstance(static_cast<RenderGraphicsGeometryStep*>(renderData.step));
}

void RenderGraphicsGeometryJob::BuildGroupKey(const RenderGraphicsGeometryStep& step, GeometryJobCache::Key& key)
{
	const auto& stepBindableContainer = step.GetBindableContainer();
	const Material* material = step.GetMaterial();

	const auto AddPointer = [&](const void* pointer)
		{
			key.push_back(reinterpret_cast<std::uintptr_t>(pointer));
		};

	const auto AddPointers = [&](const auto& bindables)
		{
			key.push_back(bindables.size());

			for (const auto* bindable : bindables)
				AddPointer(bindable);
		};

	key.clear();

	// steps which have to stay alone
	AddPointer(step.IsInstancingAllowed() ? nullptr : &step);

	AddPointer(material);

	key.push_back(static_cast<std::uint64_t>(GetObjectRasterizerOptions(step, material).GetCullMode()));

	// the same vertex entry as Execute uses
	std::shared_ptr<VertexBufferEntry> vertexBufferEntry = stepBindableContainer.GetAttributeVertexBufferEntry();

	if (!vertexBufferEntry)
		vertexBufferEntry = stepBindableContainer.GetPositionVertexBufferEntry();

	AddPointer(vertexBufferEntry.get());
	AddPointer(stepBindableContainer.GetIndexBufferEntry().get());

	AddPointers(stepBindableContainer.GetPipelineStateBindables());
	AddPointers(stepBindableContainer.GetRootSignatureBindables());
	AddPointers(stepBindableContainer.GetCommandListBindables());
}

void RenderGraphicsGeometryJob::AddInstance(RenderGraphicsGeometryStep* step)
{
	THROW_INTERNAL_ERROR_IF("Step had no scene index", step->GetSceneIndex() == UINT_MAX);

	m_instances.push_back({ step, step->GetSceneIndex(), step->GetLevelMask() });
}

void RenderGraphicsGeometryJob::RemoveInstances(const std::vector<std::uint8_t>& removedIndices)
{
	std::erase_if(m_instances, [&](const Instance& instance)
		{
			return removedIndices[instance.sceneIndex] != 0;
		});
}

const std::vector<RenderGraphicsGeometryJob::Instance>& RenderGraphicsGeometryJob::GetInstances() const
{
	return m_instances;
}

const GeometryJobCache::Key& RenderGraphicsGeometryJob::GetGroupKey() const
{
	return m_groupKey;
}

bool RenderGraphicsGeometryJob::IsInstancingAllowed() const
{
	return m_instancingAllowed;
}

size_t GeometryJobCache::KeyHash::operator()(const Key& key) const
{
	size_t hash = key.size();

	for (const std::uint64_t value : key)
		hash ^= std::hash<std::uint64_t>{}(value) + 0x9e3779b97f4a7c15 + (hash << 6) + (hash >> 2);

	return hash;
}

void RenderGraphicsGeometryJob::Initialize(Graphics& graphics, Pipeline& pipeline)
{
	GeometryJobCache cache;

	Initialize(graphics, pipeline, cache);
}

void RenderGraphicsGeometryJob::Initialize(Graphics& graphics, Pipeline& pipeline, GeometryJobCache& cache)
{
	if (m_initialized)
		return;
	m_initialized = true;

	RenderGraphicsGeometryStep* step = GetStep();
	Material* material = step->GetMaterial();

	BuildCacheKey(material, cache.scratchKey);

	const auto cached = cache.entries.find(cache.scratchKey);

	if (cached == cache.entries.end())
	{
		BuildRootSignature(graphics, material);

		m_pipelineState = BuildPipelineState(graphics, material, false);

		cache.entries.emplace(cache.scratchKey, GeometryJobCache::Entry{ m_rootSignature, m_pipelineState, m_rasterizerState });
	}
	else
	{
		// the layout points to bindables of this job, so it can't be shared
		m_rootSignatureLayout = BuildRootSignatureParams(graphics, material).GetLayout();
		m_rootSignature = cached->second.rootSignature;

		m_rasterizerState = cached->second.rasterizerState;
		m_pipelineState = cached->second.pipelineState;
	}

	InitializeGraphicResources(graphics, pipeline);

	m_stepLastRevision = step->GetBindableContainer().GetRevision();

	if(material)
		m_materialLastRevision = material->GetBindableContainer().GetRevision();

	if(m_pass)
		m_passLastRevision = m_pass->GetBindableContainer().GetRevision();
}

void HandleRevision(auto* obj, BindableContainerRevision& cached, bool& rsDirty, bool& psoDirty)
{
	if (!obj)
		return;

	const auto& revision = obj->GetBindableContainer().GetRevision();

	if (revision.rootSignatureRevision != cached.rootSignatureRevision)
		rsDirty = true;

	if (revision.pipelineStateRevision != cached.pipelineStateRevision)
		psoDirty = true;

	cached = revision;
}

void RenderGraphicsGeometryJob::Update(Graphics& graphics)
{
	bool psoDirty = false;
	bool rsDirty = false;

	RenderGraphicsGeometryStep* step = GetStep();
	auto* stepMaterial = step->GetMaterial();

	HandleRevision(step, m_stepLastRevision, rsDirty, psoDirty);
	HandleRevision(stepMaterial, m_materialLastRevision, rsDirty, psoDirty);
	HandleRevision(m_pass, m_passLastRevision, rsDirty, psoDirty);

	if (rsDirty)
		BuildRootSignature(graphics, stepMaterial);

	if (psoDirty || rsDirty)
	{
		m_pipelineState = BuildPipelineState(graphics, stepMaterial, false);
		m_mirroredPipelineState = nullptr;
	}
}

void RenderGraphicsGeometryJob::InitializeGraphicResources(Graphics& graphics, Pipeline& pipeline)
{
	const auto& stepBindableContainer = GetStep()->GetBindableContainer();

	auto attributeVertexEntry = stepBindableContainer.GetAttributeVertexBufferEntry();
	auto positionVertexEntry = stepBindableContainer.GetPositionVertexBufferEntry();
	auto indexBuffer = stepBindableContainer.GetIndexBufferEntry();

	THROW_INTERNAL_ERROR_IF("None vertex buffer was bound", !attributeVertexEntry && !positionVertexEntry);
	THROW_INTERNAL_ERROR_IF("Index buffer hasn't been bound", !indexBuffer);
}

void RenderGraphicsGeometryJob::Execute(Graphics& graphics, CommandList* commandList, unsigned int instanceCount) const
{
	Draw(graphics, commandList, m_pipelineState.get(), instanceCount);
}

void RenderGraphicsGeometryJob::ExecuteMirrored(Graphics& graphics, CommandList* commandList, unsigned int instanceCount)
{
	if (!m_mirroredPipelineState)
		m_mirroredPipelineState = BuildPipelineState(graphics, GetStep()->GetMaterial(), true);

	Draw(graphics, commandList, m_mirroredPipelineState.get(), instanceCount);
}

void RenderGraphicsGeometryJob::Draw(Graphics& graphics, CommandList* commandList, GraphicsPipelineState* pipelineState, unsigned int instanceCount) const
{
	START_CPU_EVENT(PIX_COLOR(0, 127, 127), "DrawIndexed");

	commandList->SetPipelineState(graphics, pipelineState);

	commandList->SetGraphicsRootSignature(graphics, m_rootSignature.get());

	RenderGraphicsGeometryStep* step = GetStep();
	const auto& stepBindableContainer = step->GetBindableContainer();

	std::shared_ptr<IndexBufferEntry> indexBufferEntry = stepBindableContainer.GetIndexBufferEntry();
	std::shared_ptr<VertexBufferEntry> vertexBufferEntry;
	{
		auto attribBufferEntry = stepBindableContainer.GetAttributeVertexBufferEntry();
		auto positionBufferEntry = stepBindableContainer.GetPositionVertexBufferEntry();

		if (attribBufferEntry)
			vertexBufferEntry = attribBufferEntry;
		else if (positionBufferEntry)
			vertexBufferEntry = positionBufferEntry;
		else
		{
			THROW_INTERNAL_ERROR("Position buffer and Attribute buffer were both NULL");
		}
	}

	{
		if (auto* material = step->GetMaterial())
			material->Bind(graphics, commandList);
	}

	{
		m_rootSignatureLayout.BindToCommandList(graphics, commandList);

		for (auto& pCommandListBindable : stepBindableContainer.GetCommandListBindables())
			pCommandListBindable->BindToCommandList(graphics, commandList);

		if(m_pass)
			for (auto& pCommandListBindable : m_pass->GetBindableContainer().GetCommandListBindables())
				pCommandListBindable->BindToCommandList(graphics, commandList);

		if(const Material* material = step->GetMaterial())
			for (auto& pCommandListBindable : material->GetBindableContainer().GetCommandListBindables())
				pCommandListBindable->BindToCommandList(graphics, commandList);

		vertexBufferEntry->BindToCommandList(graphics, commandList);
		indexBufferEntry->BindToCommandList(graphics, commandList);
	}

	unsigned int indices = stepBindableContainer.GetIndexBufferEntry()->GetIndexCount();
	unsigned int baseVertexOffset = vertexBufferEntry->GetEntryInfo()->elementOffset;
	unsigned int startIndexOffset = indexBufferEntry->GetEntryInfo()->elementOffset;

	commandList->DrawIndexed(graphics, indices, baseVertexOffset, startIndexOffset, instanceCount);

	END_CPU_EVENT();
}

RenderGraphicsGeometryStep* RenderGraphicsGeometryJob::GetStep() const
{
	return m_instances.front().step;
}

bool RenderGraphicsGeometryJob::IsInitialized() const
{
	return m_initialized;
}

ObjectRasterizerStateOptions RenderGraphicsGeometryJob::GetObjectRasterizerOptions(const RenderGraphicsGeometryStep& step, const Material* material)
{
	return material ? material->GetRasterizerOptions() : step.GetRasterizerOptions();
}

void RenderGraphicsGeometryJob::BuildCacheKey(const Material* material, GeometryJobCache::Key& key) const
{
	const auto& stepBindableContainer = GetStep()->GetBindableContainer();

	const auto AddPointer = [&](const void* pointer)
		{
			key.push_back(reinterpret_cast<std::uintptr_t>(pointer));
		};

	key.clear();

	// covers all bindables of the material
	AddPointer(material);

	key.push_back(static_cast<std::uint64_t>(GetObjectRasterizerOptions(*GetStep(), material).GetCullMode()));

	// these are shared through ResourceList, so equal ones have equal pointers
	const auto& pipelineStateBindables = stepBindableContainer.GetPipelineStateBindables();

	key.push_back(pipelineStateBindables.size());

	for (const PipelineStateBindable* pipelineStateBindable : pipelineStateBindables)
		AddPointer(pipelineStateBindable);

	const auto& rootSignatureBindables = stepBindableContainer.GetRootSignatureBindables();

	key.push_back(rootSignatureBindables.size());

	for (const RootSignatureBindable* rootSignatureBindable : rootSignatureBindables)
	{
		const RootSignatureBindableType type = rootSignatureBindable->GetRootSignatureBindableType();

		key.push_back(static_cast<std::uint64_t>(type));

		// constants and constant buffers are often per object, only their shape is part of the root signature
		if (type == RootSignatureBindableType::rootSignature_Constants)
			key.push_back(static_cast<const RootSignatureConstants*>(rootSignatureBindable)->GetNumValues());
		else if (type != RootSignatureBindableType::rootSignature_CBV)
			AddPointer(rootSignatureBindable);

		const ResourceTargets& targets = rootSignatureBindable->GetTargets();

		key.push_back(targets.size());

		for (const TargetSlotAndShader& target : targets)
		{
			key.push_back(target.slot);
			key.push_back(target.space);
			key.push_back(static_cast<std::uint64_t>(target.target));
		}
	}
}

RootSignatureParams RenderGraphicsGeometryJob::BuildRootSignatureParams(Graphics& graphics, Material* material)
{
	RootSignatureParams rootParams = {};
	{
		{
			const auto& stepBindableContainer = GetStep()->GetBindableContainer();

			for (auto& descriptorBindable : stepBindableContainer.GetDescriptorBindables())
				descriptorBindable->Initialize(graphics);

			for (auto& rootSignatureBindable : stepBindableContainer.GetRootSignatureBindables())
				rootSignatureBindable->AddGraphicsRootSignatureParam(&rootParams);
		}

		for (auto& rootSignatureBindable : m_pass->GetBindableContainer().GetRootSignatureBindables())
			rootSignatureBindable->AddGraphicsRootSignatureParam(&rootParams);

		if (material)
			for (auto& rootSignatureBindable : material->GetBindableContainer().GetRootSignatureBindables())
				rootSignatureBindable->AddGraphicsRootSignatureParam(&rootParams);
	}

	return rootParams;
}

void RenderGraphicsGeometryJob::BuildRootSignature(Graphics& graphics, Material* material)
{
	RootSignatureParams rootParams = BuildRootSignatureParams(graphics, material);

	m_rootSignatureLayout = rootParams.GetLayout();
	m_rootSignature = RootSignature::GetResource(graphics, std::move(rootParams));
}

std::shared_ptr<GraphicsPipelineState> RenderGraphicsGeometryJob::BuildPipelineState(Graphics& graphics, Material* material, bool isMirrored)
{
	const std::vector<RenderPass::RenderTargetData>& renderTargets = m_pass->GetRenderTargets();
	RenderPass::DepthStencilData depthStencilView = m_pass->GetDepthStencilView();

	GraphicsPipelineStateParams pipelineStateParams = {};

	{
		for (auto& pPipelineStateBindable : GetStep()->GetBindableContainer().GetPipelineStateBindables())
			pPipelineStateBindable->AddPipelineStateParam(graphics, &pipelineStateParams);

		for (auto& pPipelineStateBindable : m_pass->GetBindableContainer().GetPipelineStateBindables())
			pPipelineStateBindable->AddPipelineStateParam(graphics, &pipelineStateParams);

		if (material)
			for (auto& pPipelineStateBindable : material->GetBindableContainer().GetPipelineStateBindables())
				pPipelineStateBindable->AddPipelineStateParam(graphics, &pipelineStateParams);

		ObjectRasterizerStateOptions objectOptions = GetObjectRasterizerOptions(*GetStep(), material);
		objectOptions.SetIsMirrored(isMirrored);

		std::shared_ptr<RasterizerState> rasterizerState = RasterizerState::GetResource(graphics, m_pass->GetRasterizerOptions(), objectOptions);
		pipelineStateParams.SetRasterizerState(rasterizerState.get());

		if (!isMirrored)
			m_rasterizerState = std::move(rasterizerState);

		pipelineStateParams.SetRootSignature(m_rootSignature.get());

		pipelineStateParams.SetSampleMask(0xffffffff);

		pipelineStateParams.SetSampleDesc(1, 0);

		pipelineStateParams.SetNumRenderTargets(renderTargets.size());

		for (int i = 0; i < renderTargets.size(); i++)
			pipelineStateParams.SetRenderTargetFormat(i, renderTargets.at(i).resource->GetFormat());

		pipelineStateParams.SetDepthStencilFormat(depthStencilView.resource ? depthStencilView.resource->GetResource(graphics)->GetFormat() : DXGI_FORMAT_UNKNOWN);
	}

	return GraphicsPipelineState::GetResource(graphics, std::move(pipelineStateParams));
}