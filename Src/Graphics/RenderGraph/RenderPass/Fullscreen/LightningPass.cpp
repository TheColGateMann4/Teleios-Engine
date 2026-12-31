#include "LightningPass.h"

#include "Graphics/Core/Pipeline.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Scene.h"

LightningPass::LightningPass(Graphics& graphics)
	:
	FullscreenPass(graphics)
{
	// inverse projection matrix constant buffer
	{
		DynamicConstantBuffer::Layout layout;
		layout.Add<DynamicConstantBuffer::ElementType::Matrix>("inverseProjection");
		layout.Add<DynamicConstantBuffer::ElementType::Matrix>("inverseView");

		DynamicConstantBuffer::Data bufferData(layout);
		*bufferData.Get<DynamicConstantBuffer::ElementType::Matrix>("inverseProjection") = {};
		*bufferData.Get<DynamicConstantBuffer::ElementType::Matrix>("inverseView") = {};

		std::shared_ptr<CachedConstantBuffer> inverseMatriesBuffer = std::make_shared<CachedConstantBuffer>(graphics, bufferData, ResourceTargets{{ShaderVisibilityGraphic::PixelShader, 2}}, true);

		m_pInverseMatriesBuffer = inverseMatriesBuffer.get();
		m_bindables.push_back(std::move(inverseMatriesBuffer));
	}
}

void LightningPass::Initialize(Graphics& graphics, Scene& scene)
{
	for (const auto& bind : m_bindables)
		m_step->AddBindable(bind);

	m_step->SetAttributeBufferEntry(m_vertexBufferEntry);
	m_step->SetIndexBufferEntry(m_indexBufferEntry);
	m_step->AddStaticBindable("sceneLighting");
	m_step->AddStaticBindable("lightBuffer");
	m_step->AddStaticBindable("spotLightBuffer");
	m_step->AddBindable(StaticSampler::GetResource(graphics));
	m_step->AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_BORDER, {{ ShaderVisibilityGraphic::PixelShader, 1, 1 }}, D3D12_COMPARISON_FUNC_LESS_EQUAL));
	m_step->AddBindable(BlendState::GetResource(graphics, {}));
	{
		std::vector<ShaderMacro> macros;

		if (m_ambientOcclusion)
		{
			m_step->AddBindable(m_ambientOcclusion); // t5
			macros.push_back({ L"AMBIENT_OCCLUSION" });
		}

		m_step->AddBindable(Shader::GetResource(graphics, L"PS_Lightning", ShaderType::PixelShader, macros)); // ps
	}
	m_step->AddBindable(Shader::GetResource(graphics, L"VS_Fullscreen", ShaderType::VertexShader)); // vs
	m_step->AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE)); // topology
	m_step->AddBindable(GetViewPort(graphics)); // vp
	m_step->AddBindable(RasterizerState::GetResource(graphics, {}, {}));
}

void LightningPass::InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	// before we have any meaningful output-input system on our render passes, we can only get passed bindables by using out bindable buffer
	{
		size_t bindablesLastIndex = m_bindables.size() - 1;

		THROW_INTERNAL_ERROR_IF("Needed RT SRV bindables were not pushed", bindablesLastIndex < 6);

		// initial state checking, to see if resources are correct types
		for (int i = 0; i < 7; i++)
		{
			bool isSRVType = m_bindables.at(bindablesLastIndex - i)->GetBindableType() == BindableType::bindable_shaderResourceView;

			THROW_INTERNAL_ERROR_IF("Passed object was not SRV type", !isSRVType);
		}

		rt0 = static_cast<ShaderResourceViewMultiResource*>(m_bindables.at(bindablesLastIndex - 4).get());
		rt1 = static_cast<ShaderResourceViewMultiResource*>(m_bindables.at(bindablesLastIndex - 3).get());
		rt2 = static_cast<ShaderResourceViewMultiResource*>(m_bindables.at(bindablesLastIndex - 2).get());
		ds = static_cast<ShaderResourceViewMultiResource*>(m_bindables.at(bindablesLastIndex - 1).get());
		pointShadows = static_cast<ShaderResourceView*>(m_bindables.at(bindablesLastIndex).get());
		cascadeShadows = static_cast<ShaderResourceView*>(m_bindables.at(bindablesLastIndex - 6).get());
		spotShadows = static_cast<ShaderResourceView*>(m_bindables.at(bindablesLastIndex - 5).get());
	}

	// Updating inverse projection matrix
	SetView(graphics, scene.GetActiveCameraComponent());
}

void LightningPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	const CameraComponent& camera = scene.GetActiveCameraComponent();

	if (camera.viewChanged || camera.projectionChanged)
		SetView(graphics, camera);
}

void LightningPass::PreDraw(Graphics& graphics, CommandList* commandList)
{
	THROW_INTERNAL_ERROR_IF("One of inputs was null", rt0 == nullptr || rt1 == nullptr || rt2 == nullptr || ds == nullptr || pointShadows == nullptr || cascadeShadows == nullptr || spotShadows == nullptr);

	commandList->SetResourceState(graphics, rt0->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	commandList->SetResourceState(graphics, rt1->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	commandList->SetResourceState(graphics, rt2->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	commandList->SetAllResourcesStates(graphics, ds->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	commandList->SetAllResourcesStates(graphics, pointShadows->GetTargetResource(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	commandList->SetAllResourcesStates(graphics, cascadeShadows->GetTargetResource(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	commandList->SetAllResourcesStates(graphics, spotShadows->GetTargetResource(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
}

void LightningPass::PostDraw(Graphics& graphics, CommandList* commandList)
{

}

void LightningPass::SetAmbientOcclusion(std::shared_ptr<ShaderResourceView> ambientOcclusion)
{
	m_ambientOcclusion = std::move(ambientOcclusion);
}

void LightningPass::SetView(Graphics& graphics, const CameraComponent& camera)
{
	DirectX::XMMATRIX inverseProjection = DirectX::XMMatrixInverse(nullptr, camera.jitteredProjection);
	DirectX::XMMATRIX inverseView = DirectX::XMMatrixInverse(nullptr, camera.view);

	DynamicConstantBuffer::Data& cameraData = m_pInverseMatriesBuffer->GetData();
	*cameraData.Get<DynamicConstantBuffer::ElementType::Matrix>("inverseProjection") = inverseProjection;
	*cameraData.Get<DynamicConstantBuffer::ElementType::Matrix>("inverseView") = inverseView;

	m_pInverseMatriesBuffer->Update(graphics);
}