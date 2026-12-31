#include "WaterPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Bindables/ParticleBuffer.h"
#include "Graphics/Bindables/RenderTarget.h"
#include "Graphics/Resources/GraphicsTexture.h"

#include "Scene/Scene.h"
#include "Scene/Water.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/WaterComponent.h"

#include <algorithm>
#include <cstring>

namespace
{
	// in the order of the cbuffer of Water.hlsli, all of one value so that it has no padding
	constexpr const char* floatConstants[] = { "projectionX", "projectionY", "projectionZ", "projectionW", "time", "offsetX", "offsetY" };
}

WaterPass::WaterPass(Graphics& graphics, std::shared_ptr<RenderTarget> sceneTarget, std::shared_ptr<ShaderResourceViewMultiResource> depth)
	:
	m_sceneTarget(std::move(sceneTarget)),
	m_depth(std::move(depth)),
	m_sceneCopy(std::make_shared<ScaledRenderTarget>(graphics, Graphics::sceneColorFormat, 0)),
	m_instanceBuffer(std::make_shared<ParticleBuffer>(graphics, 0, static_cast<unsigned int>(sizeof(Instance))))
{
	static_assert(sizeof(Instance) == 64);

	m_sceneCopyView = std::make_shared<ShaderResourceView>(graphics, m_sceneCopy->GetTexture(), 0, 4);

	// the resources of Lighting.hlsli, shadow maps are added by the render graph
	m_bindableContainer.AddStaticBindable("sceneLighting");
	m_bindableContainer.AddStaticBindable("lightBuffer");
	m_bindableContainer.AddStaticBindable("spotLightBuffer");
	m_bindableContainer.AddStaticBindable("cameraBuffer");
	m_bindableContainer.AddBindable(m_instanceBuffer);
	m_bindableContainer.AddBindable(m_depth); // t3
	m_bindableContainer.AddBindable(m_sceneCopyView); // t4
	m_bindableContainer.AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP));
	m_bindableContainer.AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_BORDER, {{ ShaderVisibilityGraphic::AllShaders, 1, 1 }}, D3D12_COMPARISON_FUNC_LESS_EQUAL));

	{
		DynamicConstantBuffer::Layout layout;

		for (const char* name : floatConstants)
			layout.Add<DynamicConstantBuffer::ElementType::Float>(name);

		layout.Add<DynamicConstantBuffer::ElementType::Uint>("cameraTransformIndex");

		layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

		DynamicConstantBuffer::Data data(layout);

		for (const char* name : floatConstants)
			*data.Get<DynamicConstantBuffer::ElementType::Float>(name) = 0.0f;

		*data.Get<DynamicConstantBuffer::ElementType::Uint>("cameraTransformIndex") = 0;

		m_constants = std::make_shared<RootSignatureConstants>(data, ResourceTargets{ {ShaderVisibilityGraphic::AllShaders, 0} });
		m_bindableContainer.AddBindable(m_constants);
	}
}

void WaterPass::AddBindable(std::shared_ptr<Bindable> bindable)
{
	m_bindableContainer.AddBindable(std::move(bindable));
}

void WaterPass::Initialize(Graphics& graphics, Scene& scene)
{
	// states which are only of one of the two draws stay out of the container
	std::shared_ptr<Shader> vertexShader = Shader::GetResource(graphics, L"VS_Water", ShaderType::VertexShader);
	std::shared_ptr<Shader> pixelShader = Shader::GetResource(graphics, L"PS_Water", ShaderType::PixelShader);

	m_bindableContainer.AddBindable(vertexShader);
	m_bindableContainer.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	m_bindableContainer.AddBindable(ViewPort::GetResource(graphics));
	m_bindableContainer.AddBindable(BlendState::GetResource(graphics, BlendStateOptions{}));
	m_bindableContainer.AddBindable(RasterizerState::GetResource(graphics, {}, {}));

	m_bindableContainer.Initialize(graphics, graphics.GetRenderer().GetPipeline());

	for (DescriptorBindable* descriptorBindable : m_bindableContainer.GetDescriptorBindables())
		descriptorBindable->Initialize(graphics);

	// color: no depth target, the pixel shader tests against the depth which it reads.
	// depth: the same surface again, without a pixel shader
	for (const bool isDepth : { false, true })
	{
		DrawState& state = isDepth ? m_depthState : m_colorState;

		{
			RootSignatureParams rootParams = {};

			for (RootSignatureBindable* rootSignatureBindable : m_bindableContainer.GetRootSignatureBindables())
			{
				const bool isTexture = rootSignatureBindable == static_cast<RootSignatureBindable*>(m_depth.get())
					|| rootSignatureBindable == static_cast<RootSignatureBindable*>(m_sceneCopyView.get());

				if (!isDepth || !isTexture)
					rootSignatureBindable->AddGraphicsRootSignatureParam(&rootParams);
			}

			state.layout = rootParams.GetLayout();
			state.rootSignature = RootSignature::GetResource(graphics, std::move(rootParams));
		}

		GraphicsPipelineStateParams params = {};

		for (PipelineStateBindable* pipelineStateBindable : m_bindableContainer.GetPipelineStateBindables())
			pipelineStateBindable->AddPipelineStateParam(graphics, &params);

		DepthStencilStateOptions depthStencilOptions = {};
		depthStencilOptions.SetDepthEnable(isDepth);
		depthStencilOptions.SetDepthWriteMask(isDepth ? DepthWriteMask::All : DepthWriteMask::Zero);
		depthStencilOptions.SetDepthComparisonFunction(ComparisonFunction::LessEqual);

		DepthStencilState::GetResource(graphics, depthStencilOptions)->AddPipelineStateParam(graphics, &params);

		if (!isDepth)
			pixelShader->AddPipelineStateParam(graphics, &params);

		params.SetRootSignature(state.rootSignature.get());
		params.SetSampleMask(0xffffffff);
		params.SetSampleDesc(1, 0);
		params.SetNumRenderTargets(isDepth ? 0 : 1);

		if (!isDepth)
			params.SetRenderTargetFormat(0, m_sceneTarget->GetFormat());

		params.SetDepthStencilFormat(isDepth ? GetDepthStencilView().resource->GetResource(graphics)->GetFormat() : DXGI_FORMAT_UNKNOWN);

		state.pipelineState = GraphicsPipelineState::GetResource(graphics, std::move(params));
	}
}

void WaterPass::Prepare(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	std::vector<Water::Surface> surfaces;
	std::vector<const WaterComponent*> components;

	scene.GetRegistry().ForEach<WaterComponent, TransformComponent>([&](Entity, const WaterComponent& water, const TransformComponent& transform)
		{
			Water::Surface surface;

			if (!Water::MakeSurface(transform.GetWorldTransform(), water.size, components.size(), surface))
				return;

			surfaces.push_back(surface);
			components.push_back(&water);
		});

	// the copy of the picture only takes memory while the scene has water
	if (const bool isNeeded = !components.empty(); isNeeded != m_allocated)
	{
		// frames in flight may still use the texture
		graphics.WaitForSubmittedFrames();

		isNeeded ? m_sceneCopy->Allocate(graphics) : m_sceneCopy->Release(graphics);
		m_sceneCopyView->Initialize(graphics);

		m_allocated = isNeeded;
	}

	m_surfaceCount = 0;

	if (surfaces.empty())
		return;

	const CameraComponent& camera = scene.GetActiveCameraComponent();

	DirectX::XMFLOAT3 cameraPosition;
	DirectX::XMStoreFloat3(&cameraPosition, DirectX::XMMatrixInverse(nullptr, camera.view).r[3]);

	Water::Select(surfaces, camera.frustum, cameraPosition);

	if (surfaces.empty())
		return;

	Instance* instances = static_cast<Instance*>(m_instanceBuffer->Map(graphics, surfaces.size()));

	for (size_t i = 0; i < surfaces.size(); i++)
	{
		const Water::Surface& surface = surfaces[i];
		const WaterComponent& water = *components[surface.index];

		const Instance instance = {
			surface.center, (std::max)(water.clarity, 0.01f),
			surface.axisX, surface.halfSize,
			water.color, std::clamp(water.roughness, 0.045f, 1.0f),
			(std::max)(water.waveSize, 0.01f), water.waveStrength, water.waveSpeed, 0.0f
		};

		std::memcpy(instances + i, &instance, sizeof(Instance));
	}

	m_instanceBuffer->Upload(graphics, commandList);

	m_surfaceCount = static_cast<unsigned int>(surfaces.size());
	m_cameraIndex = camera.cameraIndex;

	DirectX::XMFLOAT4X4 projection;
	DirectX::XMStoreFloat4x4(&projection, camera.jitteredProjection);
	m_projection = { projection._11, projection._22, projection._33, projection._43 };
	m_jitterOffset = { projection._31, projection._32 };
}

void WaterPass::OnResize(Graphics& graphics)
{
	m_sceneCopy->Resize(graphics);
	m_sceneCopyView->Initialize(graphics);
}

void WaterPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{

}

void WaterPass::Bind(Graphics& graphics, CommandList* commandList, const DrawState& state)
{
	m_constants->SetUpdated(true);

	commandList->SetPipelineState(graphics, state.pipelineState.get());
	commandList->SetGraphicsRootSignature(graphics, state.rootSignature.get());

	state.layout.BindToCommandList(graphics, commandList);

	for (CommandListBindable* commandListBindable : m_bindableContainer.GetCommandListBindables())
		commandListBindable->BindToCommandList(graphics, commandList);
}

void WaterPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (m_surfaceCount == 0)
		return;

	constexpr unsigned int quadVertices = 6;

	// what is behind the water is read while the water is drawn over it
	{
		commandList->SetResourceState(graphics, m_sceneTarget.get(), D3D12_RESOURCE_STATE_COPY_SOURCE);
		commandList->SetResourceState(graphics, m_sceneCopy->GetTexture(), D3D12_RESOURCE_STATE_COPY_DEST);
		commandList->CopyResource(graphics, m_sceneCopy->GetResource(graphics), m_sceneTarget->GetResource(graphics));

		commandList->SetResourceState(graphics, m_sceneCopy->GetTexture(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
		commandList->SetResourceState(graphics, m_sceneTarget.get(), D3D12_RESOURCE_STATE_RENDER_TARGET);
		commandList->SetAllResourcesStates(graphics, m_depth->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	}

	DynamicConstantBuffer::Data& data = m_constants->GetData();

	*data.Get<DynamicConstantBuffer::ElementType::Float>("projectionX") = m_projection.x;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("projectionY") = m_projection.y;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("projectionZ") = m_projection.z;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("projectionW") = m_projection.w;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("offsetX") = m_jitterOffset.x;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("offsetY") = m_jitterOffset.y;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("time") = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_start).count();
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("cameraTransformIndex") = m_cameraIndex;

	commandList->SetRenderTarget(graphics, m_sceneTarget.get());
	Bind(graphics, commandList, m_colorState);
	commandList->Draw(graphics, quadVertices, m_surfaceCount);

	// particles and transparent surfaces behind the water are hidden by its depth
	commandList->SetAllResourcesStates(graphics, m_depth->GetResource(graphics), D3D12_RESOURCE_STATE_DEPTH_WRITE);

	commandList->BeginRenderPass(graphics, this);
	Bind(graphics, commandList, m_depthState);
	commandList->Draw(graphics, quadVertices, m_surfaceCount);
	commandList->EndRenderPass(graphics);
}
