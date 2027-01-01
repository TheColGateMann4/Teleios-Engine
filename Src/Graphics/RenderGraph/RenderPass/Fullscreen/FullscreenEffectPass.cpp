#include "FullscreenEffectPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/RenderGraph/RenderPassResources.h"
#include "Graphics/Bindables/RenderTarget.h"
#include "Graphics/Resources/GraphicsTexture.h"
#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"

#include <cstring>

namespace
{
	BlendStateOptions GetBlendOptions(EffectBlending blending)
	{
		BlendRenderTargetOptions target;

		// the alpha of the target stays, that of the albedo is the roughness
		target.SetSrcAlphaBlend(BlendOperationValue::Zero);
		target.SetDestAlphaBlend(BlendOperationValue::One);

		switch (blending)
		{
			case EffectBlending::Opaque:
				break;

			case EffectBlending::Alpha:
				target.SetSrcBlend(BlendOperationValue::SrcAlpha);
				target.SetDestBlend(BlendOperationValue::InvertedSrcAlpha);
				break;

			case EffectBlending::Additive:
				target.SetDestBlend(BlendOperationValue::One);
				break;

			case EffectBlending::Multiply:
				target.SetSrcBlend(BlendOperationValue::DestColor);
				break;
		}

		BlendStateOptions options;
		options.SetRenderTargetOptions(target);

		return options;
	}
}

FullscreenEffectPass::FullscreenEffectPass(Graphics& graphics, FullscreenEffectDescription description)
	:
	FullscreenPass(graphics),
	m_name(description.name.empty() ? std::string(description.shader.begin(), description.shader.end()) : std::move(description.name)),
	m_pixelShader(Shader::GetResource(graphics, description.shader.c_str(), ShaderType::PixelShader)),
	m_readsSceneColor(description.readsSceneColor),
	m_readsDepth(description.readsDepth),
	m_readsNormals(description.readsNormals),
	m_readsAlbedo(description.readsAlbedo),
	m_readsMaterial(description.readsMaterial),
	m_blending(description.blending)
{
	if (description.constants)
	{
		DynamicConstantBuffer::Data data(*description.constants);
		std::memset(data.GetPtr(), 0, data.GetLayout().GetSize());

		m_constants = std::make_shared<CachedConstantBuffer>(graphics, data, ResourceTargets{ {ShaderVisibilityGraphic::PixelShader, 0} });
	}

	// has to match effectCamera of Effect.hlsli
	{
		DynamicConstantBuffer::Layout layout;
		layout.Add<DynamicConstantBuffer::ElementType::Matrix>("inverseProjection");
		layout.Add<DynamicConstantBuffer::ElementType::Matrix>("inverseView");
		layout.Add<DynamicConstantBuffer::ElementType::Float3>("cameraPosition");
		layout.Add<DynamicConstantBuffer::ElementType::Float>("padding");
		layout.Add<DynamicConstantBuffer::ElementType::Float2>("targetSize");
		layout.Add<DynamicConstantBuffer::ElementType::Float2>("texelSize");

		DynamicConstantBuffer::Data data(layout);
		std::memset(data.GetPtr(), 0, data.GetLayout().GetSize());

		m_camera = std::make_shared<CachedConstantBuffer>(graphics, data, ResourceTargets{ {ShaderVisibilityGraphic::PixelShader, 1} });
	}
}

void FullscreenEffectPass::Initialize(Graphics& graphics, Scene& scene)
{
	const RenderPassResources& resources = GetStageResources();

	AddRenderTarget(resources.GetColorTarget());

	m_step->SetAttributeBufferEntry(m_vertexBufferEntry);
	m_step->SetIndexBufferEntry(m_indexBufferEntry);

	for (const auto& bindable : m_bindables)
		m_step->AddBindable(bindable);

	if (m_constants)
		m_step->AddBindable(m_constants);

	m_step->AddBindable(m_camera);

	if (m_readsSceneColor)
	{
		m_sceneCopy = std::make_shared<ScaledRenderTarget>(graphics, GetRenderTargets().front().resource->GetFormat(), 0, resources.GetTargetSize());
		m_sceneCopy->Allocate(graphics);
		m_sceneCopyView = std::make_shared<ShaderResourceView>(graphics, m_sceneCopy->GetTexture(), 0, 0);
		m_step->AddBindable(m_sceneCopyView);
	}

	if (m_readsDepth)
		m_step->AddBindable(resources.GetView(PassInput::Depth, 1));

	if (m_readsNormals)
		m_step->AddBindable(resources.GetView(PassInput::Normals, 2));

	if (m_readsAlbedo)
		m_step->AddBindable(resources.GetView(PassInput::Albedo, 3));

	if (m_readsMaterial)
		m_step->AddBindable(resources.GetView(PassInput::Material, 4));

	m_step->AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP));
	m_step->AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, {{ ShaderVisibilityGraphic::PixelShader, 1 }}));
	m_step->AddBindable(BlendState::GetResource(graphics, GetBlendOptions(m_blending)));
	m_step->AddBindable(m_pixelShader);
	m_step->AddBindable(Shader::GetResource(graphics, L"VS_Fullscreen", ShaderType::VertexShader));
	m_step->AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	m_step->AddBindable(ViewPort::GetResource(graphics, {}, resources.GetTargetSize()));
	m_step->AddBindable(RasterizerState::GetResource(graphics, {}, {}));
}

void FullscreenEffectPass::InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	// the job gave the view its slot
	if (m_sceneCopyView)
		m_sceneCopyDescriptor = graphics.GetDescriptorHeap().MakeOwner(m_sceneCopyView->GetOffsetInDescriptor(graphics));
}

void FullscreenEffectPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	const CameraComponent& camera = scene.GetActiveCameraComponent();
	const DirectX::XMUINT2 size = graphics.GetSize(GetStageResources().GetTargetSize());

	DynamicConstantBuffer::Data& data = m_camera->GetData();

	// jittered also after upscaling, since the depth was drawn with it
	const DirectX::XMMATRIX inverseView = DirectX::XMMatrixInverse(nullptr, camera.view);

	*data.Get<DynamicConstantBuffer::ElementType::Matrix>("inverseProjection") = DirectX::XMMatrixInverse(nullptr, camera.jitteredProjection);
	*data.Get<DynamicConstantBuffer::ElementType::Matrix>("inverseView") = inverseView;
	DirectX::XMStoreFloat3(data.Get<DynamicConstantBuffer::ElementType::Float3>("cameraPosition"), inverseView.r[3]);
	*data.Get<DynamicConstantBuffer::ElementType::Float2>("targetSize") = { static_cast<float>(size.x), static_cast<float>(size.y) };
	*data.Get<DynamicConstantBuffer::ElementType::Float2>("texelSize") = { 1.0f / static_cast<float>(size.x), 1.0f / static_cast<float>(size.y) };

	// here and not while drawing: the buffers of constants can't be written once draws of the frame have read them
	Upload(graphics, *m_camera, m_uploadedCamera);

	if (m_constants)
		Upload(graphics, *m_constants, m_uploadedConstants);
}

void FullscreenEffectPass::OnResize(Graphics& graphics)
{
	if (!m_sceneCopy)
		return;

	m_sceneCopy->Resize(graphics);
	m_sceneCopyView->Initialize(graphics);
}

void FullscreenEffectPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	// copies aren't allowed inside of render passes
	if (m_sceneCopy)
	{
		RenderTarget* target = GetRenderTargets().front().resource.get();

		commandList->SetResourceState(graphics, target, D3D12_RESOURCE_STATE_COPY_SOURCE);
		commandList->SetResourceState(graphics, m_sceneCopy->GetTexture(), D3D12_RESOURCE_STATE_COPY_DEST);
		commandList->CopyResource(graphics, m_sceneCopy->GetResource(graphics), target->GetResource(graphics));

		commandList->SetResourceState(graphics, m_sceneCopy->GetTexture(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
		commandList->SetResourceState(graphics, target, D3D12_RESOURCE_STATE_RENDER_TARGET);
	}

	const RenderPassResources& resources = GetStageResources();

	if (m_readsDepth)
		resources.SetReadable(commandList, PassInput::Depth);

	if (m_readsNormals)
		resources.SetReadable(commandList, PassInput::Normals);

	if (m_readsAlbedo)
		resources.SetReadable(commandList, PassInput::Albedo);

	if (m_readsMaterial)
		resources.SetReadable(commandList, PassInput::Material);

	FullscreenPass::ExecutePass(graphics, commandList, scene);
}

void FullscreenEffectPass::Upload(Graphics& graphics, CachedConstantBuffer& buffer, std::vector<char>& uploaded)
{
	DynamicConstantBuffer::Data& data = buffer.GetData();
	const char* values = static_cast<const char*>(data.GetPtr());
	const size_t size = data.GetLayout().GetSize();

	if (uploaded.size() == size && std::memcmp(uploaded.data(), values, size) == 0)
		return;

	uploaded.assign(values, values + size);
	buffer.Update(graphics);
}

bool FullscreenEffectPass::IsActive(const Graphics& graphics) const
{
	return m_enabled;
}

std::string FullscreenEffectPass::GetName() const
{
	return m_name;
}

void FullscreenEffectPass::ValidateStage(RenderStage stage) const
{
	THROW_INTERNAL_ERROR_IF("An effect of AfterGBuffer writes the albedo, which it therefore reads as scene color, not as albedo",
		stage == RenderStage::AfterGBuffer && m_readsAlbedo);
}

DynamicConstantBuffer::Data& FullscreenEffectPass::GetConstants()
{
	THROW_OBJECT_STATE_ERROR_IF("The effect has no constants, its description had no layout", !m_constants);

	return m_constants->GetData();
}

void FullscreenEffectPass::SetEnabled(bool enabled)
{
	m_enabled = enabled;
}

bool FullscreenEffectPass::IsEnabled() const
{
	return m_enabled;
}
