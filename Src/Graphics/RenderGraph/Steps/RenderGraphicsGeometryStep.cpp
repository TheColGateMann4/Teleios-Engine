#include "RenderGraphicsGeometryStep.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"

#include "Graphics/Bindables/IndexBuffer.h"
#include "Graphics/Bindables/VertexBuffer.h"
#include "Graphics/Bindables/ConstantBuffer.h"
#include "Graphics/Bindables/Texture.h"
#include "Scene/Material.h"

RenderGraphicsGeometryStep::RenderGraphicsGeometryStep(Entity entity, const std::string& name)
	:
	RenderGraphicsStep(name),
	m_entity(entity)
{

}

RenderGraphicsGeometryStep::RenderGraphicsGeometryStep(Entity entity)
	:
	RenderGraphicsStep(),
	m_entity(entity)
{

}

void RenderGraphicsGeometryStep::DrawConstantBuffers(Graphics& graphics)
{
	const std::vector<CachedConstantBuffer*>& cachedBuffers = m_bindableContainer.GetCachedBuffers();

	for (auto& cachedBuffer : cachedBuffers)
		cachedBuffer->DrawImguiProperties(graphics);
}

void RenderGraphicsGeometryStep::SetBoundingBox(BoundingBox boundingBox)
{
	m_boundingBox = boundingBox;
}

const BoundingBox& RenderGraphicsGeometryStep::GetBoundingBox() const
{
	return m_boundingBox;
}

Entity RenderGraphicsGeometryStep::GetEntity() const
{
	return m_entity;
}

void RenderGraphicsGeometryStep::SetSceneIndex(unsigned int sceneIndex)
{
	m_sceneIndex = sceneIndex;
}

unsigned int RenderGraphicsGeometryStep::GetSceneIndex() const
{
	return m_sceneIndex;
}

void RenderGraphicsGeometryStep::SetLevelMask(std::uint8_t levelMask)
{
	m_levelMask = levelMask;
}

std::uint8_t RenderGraphicsGeometryStep::GetLevelMask() const
{
	return m_levelMask;
}

void RenderGraphicsGeometryStep::SetMaterial(std::shared_ptr<Material> material)
{
	m_material = std::move(material);
}

Material* RenderGraphicsGeometryStep::GetMaterial() const
{
	return m_material.get();
}

ObjectRasterizerStateOptions RenderGraphicsGeometryStep::GetRasterizerOptions() const
{
	return m_rasterizerOptions;
}

void RenderGraphicsGeometryStep::SetRasterizerOptions(ObjectRasterizerStateOptions rasterizerOptions)
{
	m_rasterizerOptions = rasterizerOptions;
}

void RenderGraphicsGeometryStep::Initialize(Graphics& graphics, Pipeline& pipeline)
{
	RenderGraphicsStep::Initialize(graphics, pipeline);

	InitializeMaterialBindings();
}

MaterialBindings* RenderGraphicsGeometryStep::GetMaterialBindings()
{
	return m_materialBindings.get();
}

void RenderGraphicsGeometryStep::InitializeMaterialBindings()
{
	// steps of a material share its bindings, otherwise textured objects could never be instanced
	if (m_material)
		m_materialBindings = m_material->GetMaterialBindings();
	else if (!GetBindableContainer().GetIndexedTextures().empty())
		m_materialBindings = std::make_shared<MaterialBindings>(GetBindableContainer().GetIndexedTextures());

	if (!m_materialBindings)
		return;
	
	AddBindable(m_materialBindings->GetDescriptorHeapBindable());
	AddBindable(m_materialBindings->GetTextureIndexesConstants());
}