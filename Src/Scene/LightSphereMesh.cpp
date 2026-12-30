#include "LightSphereMesh.h"

#include "Includes/BindablesInclude.h"

#include "Graphics/Data/DynamicVertex.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"
#include "Scene/RenderTechnique.h"
#include "Scene/SceneLimits.h"

#include "Macros/ErrorMacros.h"

#include <directxtk12/GeometricPrimitive.h>

std::shared_ptr<RootSignatureConstants> LightSphereMesh::CreateLightIndexConstant()
{
	DynamicConstantBuffer::Layout layout;
	layout.Add<DynamicConstantBuffer::ElementType::Int>("pointLightIndex");

	layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

	DynamicConstantBuffer::Data bufferData(layout);
	*bufferData.Get<DynamicConstantBuffer::ElementType::Int>("pointLightIndex") = 0;

	return std::make_shared<RootSignatureConstants>(bufferData, ResourceTargets{{ShaderVisibilityGraphic::PixelShader, 1}});
}

Mesh LightSphereMesh::Build(Graphics& graphics, Entity entity, const LightSphereComponent& lightSphere)
{
	THROW_INTERNAL_ERROR_IF("Light sphere had no light index constant", lightSphere.lightIndexConstant == nullptr);

	Mesh mesh;

	RenderTechnique technique(RenderJob::JobType::Emissive);
	RenderGraphicsGeometryStep step(entity);
	{
		// geometry changes at runtime
		step.SetInstancingAllowed(false);

		DynamicVertex::DynamicVertexLayout vertexLayout;
		vertexLayout.AddElement<DynamicVertex::ElementType::Position>();
		vertexLayout.AddElement<DynamicVertex::ElementType::Normal>();
		vertexLayout.AddElement<DynamicVertex::ElementType::TextureCoords>();

		step.AddBindable(InputLayout::GetResource(graphics, vertexLayout));

		const std::wstring numberOfLights = std::to_wstring(SceneLimits::maxPointLights);

		step.AddBindable(Shader::GetResource(graphics, L"PS_LightSource", ShaderType::PixelShader, { { L"NUM_POINTLIGHTS", numberOfLights.c_str() } }));
		step.AddBindable(Shader::GetResource(graphics, L"VS", ShaderType::VertexShader));
		step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
		step.AddStaticBindable("lightBuffer");
		step.AddBindable(lightSphere.lightIndexConstant);
	}
	technique.AddStep(std::move(step));
	mesh.AddTechnique(std::move(technique));

	UpdateGeometry(graphics, mesh, lightSphere);

	return mesh;
}

void LightSphereMesh::UpdateGeometry(Graphics& graphics, Mesh& mesh, const LightSphereComponent& lightSphere)
{
	DirectX::DX12::GeometricPrimitive::VertexCollection vertices = {};
	DirectX::DX12::GeometricPrimitive::IndexCollection indices = {};

	DynamicVertex::DynamicVertexLayout vertexLayout;
	vertexLayout.AddElement<DynamicVertex::ElementType::Position>();
	vertexLayout.AddElement<DynamicVertex::ElementType::Normal>();
	vertexLayout.AddElement<DynamicVertex::ElementType::TextureCoords>();
	vertexLayout.Finish();

	DirectX::DX12::GeometricPrimitive::CreateSphere(vertices, indices, lightSphere.diameter, lightSphere.tesselation, false);

	RenderGraphicsGeometryStep& albedoStep = mesh.GetTechnique(RenderJob::JobType::Emissive).GetStep(0);

	const std::string meshVertexBufferID = std::string("Sphere") + '@' + std::to_string(lightSphere.diameter) + '@' + std::to_string(lightSphere.tesselation);
	const std::string meshIndexBufferID = std::string("Sphere") + '@' + std::to_string(lightSphere.tesselation);

	albedoStep.SetAttributeBufferEntry(VertexBufferEntry::GetResource(graphics, meshVertexBufferID, vertices.data(), vertexLayout, vertices.size()));

	albedoStep.SetIndexBufferEntry(IndexBufferEntry::GetResource(graphics, meshIndexBufferID, std::move(indices)));

	albedoStep.SetBoundingBox(BoundingBox(lightSphere.diameter / 2.0f));
}
