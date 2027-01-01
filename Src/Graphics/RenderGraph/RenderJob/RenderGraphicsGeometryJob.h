#pragma once
#include "GraphicsRenderJob.h"
#include "Graphics/RenderGraph/RenderJob/GraphicsRenderData.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/Bindables/RasterizerState.h"

class RenderGraphicsGeometryStep;
class GeometryPass;
class Material;

// lives for one batch of job initialization of one pass, so pass state isn't part of the key
// keys hold raw pointers, which are only valid while everything in the batch is alive
struct GeometryJobCache
{
	using Key = std::vector<std::uint64_t>;

	struct KeyHash
	{
		size_t operator()(const Key& key) const;
	};

	struct Entry
	{
		std::shared_ptr<RootSignature> rootSignature;
		std::shared_ptr<GraphicsPipelineState> pipelineState;
		std::shared_ptr<RasterizerState> rasterizerState;
	};

	std::unordered_map<Key, Entry, KeyHash> entries;
	Key scratchKey; // reused, so a hit doesn't allocate
};

// one group of alike steps in one pass, drawn with a single instanced draw
class RenderGraphicsGeometryJob : public GraphicsRenderJob
{
public:
	struct Instance
	{
		RenderGraphicsGeometryStep* step;
		unsigned int sceneIndex;
		std::uint8_t levelMask; // of levels of detail, 0 without

		// 'levelBits' is only read for objects with levels
		bool IsOfLevel(const std::uint8_t* levelBits) const
		{
			return levelMask == 0 || (levelBits[sceneIndex] & levelMask) != 0;
		}
	};

public:
	// the step of renderData becomes the first instance
	RenderGraphicsGeometryJob(GraphicsRenderData renderData, GeometryPass* pass, const GeometryJobCache::Key& groupKey);

	// steps with equal keys are alike: they can share a job of a pass
	static void BuildGroupKey(const RenderGraphicsGeometryStep& step, GeometryJobCache::Key& key);

public: // instances
	// the step has to have the group key of this job
	void AddInstance(RenderGraphicsGeometryStep* step);

	// removedIndices is indexed by scene index. Steps are not touched
	void RemoveInstances(const std::vector<std::uint8_t>& removedIndices);

	const std::vector<Instance>& GetInstances() const;

	const GeometryJobCache::Key& GetGroupKey() const;

	// otherwise the job has one instance, which can be disabled or change its geometry
	bool IsInstancingAllowed() const;

public:
	virtual void Initialize(Graphics& graphics, Pipeline& pipeline) override;

	// reuses root signature and pipeline state of earlier jobs of the batch
	void Initialize(Graphics& graphics, Pipeline& pipeline, GeometryJobCache& cache);

	bool IsInitialized() const;

	virtual void Update(Graphics& graphics) override;

	void InitializeGraphicResources(Graphics& graphics, Pipeline& pipeline);

	virtual void Execute(Graphics& graphics, CommandList* commandList, unsigned int instanceCount = 1) const override;

	// Execute for instances whose transform mirrors. The pipeline state with the opposite winding is made at the first call
	void ExecuteMirrored(Graphics& graphics, CommandList* commandList, unsigned int instanceCount);

	// the representative step which state is taken from. All instances share every bindable by pointer,
	// so when it is removed the next one takes over and the root signature layout stays valid
	RenderGraphicsGeometryStep* GetStep() const;

private:
	static ObjectRasterizerStateOptions GetObjectRasterizerOptions(const RenderGraphicsGeometryStep& step, const Material* material);

	// everything besides pass state that the root signature and pipeline state are made of
	void BuildCacheKey(const Material* material, GeometryJobCache::Key& key) const;

	RootSignatureParams BuildRootSignatureParams(Graphics& graphics, Material* material);

	void BuildRootSignature(Graphics& graphics, Material* material);

	std::shared_ptr<GraphicsPipelineState> BuildPipelineState(Graphics& graphics, Material* material, bool isMirrored);

	void Draw(Graphics& graphics, CommandList* commandList, GraphicsPipelineState* pipelineState, unsigned int instanceCount) const;

protected:
	std::vector<Instance> m_instances;
	GeometryJobCache::Key m_groupKey;
	bool m_instancingAllowed;
	GeometryPass* m_pass;

	// not added to the step, since depth steps are used by more than one pass
	std::shared_ptr<RasterizerState> m_rasterizerState;

	std::shared_ptr<GraphicsPipelineState> m_mirroredPipelineState; // null until mirrored instances are drawn

	BindableContainerRevision m_stepLastRevision;
	BindableContainerRevision m_materialLastRevision;
	BindableContainerRevision m_passLastRevision;
};