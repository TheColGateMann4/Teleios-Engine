#include "ParticleMeshPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Bindables/DescriptorHeapBindable.h"
#include "Graphics/Bindables/ParticleBuffer.h"
#include "Graphics/RenderGraph/ParticleRenderData.h"

ParticleMeshPass::ParticleMeshPass(Graphics& graphics, std::shared_ptr<ParticleRenderData> renderData)
	:
	ParticleDrawPass(std::move(renderData))
{
	AddBindable(m_renderData->GetMeshInstanceBuffer());
	AddBindable(m_renderData->GetEmitterBuffer());
	AddBindable(m_renderData->GetFrameBuffer());
	AddBindable(m_renderData->GetMeshVertexBuffer());
	AddBindable(DescriptorHeapBindable::GetResource({ {ShaderVisibilityGraphic::PixelShader, 0, 3} }));

	{
		DynamicConstantBuffer::Layout layout;
		layout.Add<DynamicConstantBuffer::ElementType::Uint>("firstInstance");
		layout.Add<DynamicConstantBuffer::ElementType::Uint>("firstVertex");

		layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

		DynamicConstantBuffer::Data data(layout);
		*data.Get<DynamicConstantBuffer::ElementType::Uint>("firstInstance") = 0;
		*data.Get<DynamicConstantBuffer::ElementType::Uint>("firstVertex") = 0;

		m_drawConstants = std::make_shared<RootSignatureConstants>(data, ResourceTargets{ {ShaderVisibilityGraphic::VertexShader, 0} });

		AddBindable(m_drawConstants);
	}

	AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_WRAP, {{ ShaderVisibilityGraphic::PixelShader, 0 }}));
	AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_BORDER, {{ ShaderVisibilityGraphic::AllShaders, 1, 1 }}, D3D12_COMPARISON_FUNC_LESS_EQUAL));

	AddBindable(Shader::GetResource(graphics, L"VS_ParticleMesh", ShaderType::VertexShader));
	AddBindable(Shader::GetResource(graphics, L"PS_ParticleMesh", ShaderType::PixelShader));
	AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	AddBindable(ViewPort::GetResource(graphics));
	AddBindable(BlendState::GetResource(graphics, {}));
	AddBindable(DepthStencilState::GetResource(graphics, {}));
	AddBindable(RasterizerState::GetResource(graphics, {}, {}));
}

void ParticleMeshPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (m_renderData->GetMeshDraws().empty())
		return;

	commandList->BeginRenderPass(graphics, this);

	for (const ParticleRenderData::MeshDraw& draw : m_renderData->GetMeshDraws())
	{
		*m_drawConstants->GetData().Get<DynamicConstantBuffer::ElementType::Uint>("firstInstance") = draw.firstInstance;
		*m_drawConstants->GetData().Get<DynamicConstantBuffer::ElementType::Uint>("firstVertex") = draw.mesh.firstVertex;
		m_drawConstants->SetUpdated(true);

		Bind(graphics, commandList);
		commandList->Draw(graphics, draw.mesh.vertexCount, draw.instanceCount);
	}

	commandList->EndRenderPass(graphics);
}
