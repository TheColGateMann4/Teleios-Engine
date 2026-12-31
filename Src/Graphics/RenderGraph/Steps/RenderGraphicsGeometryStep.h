#pragma once
#include "Includes/CppIncludes.h"

#include "RenderGraphicsStep.h"
#include "Ecs/Entity.h"

#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Graphics/Bindables/RasterizerState.h"
#include "Graphics/Bindables/MaterialBindings.h"

class Material;

class RenderGraphicsGeometryStep : public RenderGraphicsStep
{
public:
	RenderGraphicsGeometryStep(Entity entity, const std::string& name);
	RenderGraphicsGeometryStep(Entity entity);
	RenderGraphicsGeometryStep(RenderGraphicsGeometryStep&&) noexcept = default;
	RenderGraphicsGeometryStep(const RenderGraphicsGeometryStep&) = delete;

public:
	void DrawConstantBuffers(Graphics& graphics);

public: // bindable container functions
	void SetBoundingBox(BoundingBox boundingBox);

	const BoundingBox& GetBoundingBox() const;

	Entity GetEntity() const;

	// scene index of the mesh, set before the step is submitted
	void SetSceneIndex(unsigned int sceneIndex);

	unsigned int GetSceneIndex() const;

	// bits of the levels of detail which show the step, 0 without levels. Set before the step is submitted
	void SetLevelMask(std::uint8_t levelMask);

	std::uint8_t GetLevelMask() const;

	void SetMaterial(std::shared_ptr<Material> material);

	Material* GetMaterial() const;

	ObjectRasterizerStateOptions GetRasterizerOptions() const;

	void SetRasterizerOptions(ObjectRasterizerStateOptions rasterizerOptions);

	virtual void Initialize(Graphics& graphics, Pipeline& pipeline) override;

	MaterialBindings* GetMaterialBindings();

private:
	void InitializeMaterialBindings();

private:
	std::shared_ptr<Material> m_material;
	ObjectRasterizerStateOptions m_rasterizerOptions = {};
	std::shared_ptr<MaterialBindings> m_materialBindings;

	BoundingBox m_boundingBox = {};
	Entity m_entity;
	unsigned int m_sceneIndex = UINT_MAX;
	std::uint8_t m_levelMask = 0;
};