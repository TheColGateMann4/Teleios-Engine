#include "DecalPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Bindables/DescriptorHeapBindable.h"
#include "Graphics/Bindables/ParticleBuffer.h"
#include "Graphics/Bindables/Texture.h"
#include "Graphics/Resources/GraphicsTexture.h"

#include "Scene/Scene.h"
#include "Scene/SceneLimits.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	constexpr std::uint32_t noTexture = 0xFFFFFFFF;
	constexpr unsigned int cubeVertices = 36;

	// in the order of the cbuffer of the shaders, all of one value so that it has no padding
	constexpr const char* floatConstants[] = { "projectionX", "projectionY", "projectionZ", "projectionW", "offsetX", "offsetY", "mipBias" };

	// blends the color and the normal by the alpha of the outputs, the flags in the alpha of rt2 stay
	BlendStateOptions GetBlendOptions(bool writesRoughness)
	{
		BlendRenderTargetOptions color = {};
		color.SetSrcBlend(BlendOperationValue::SrcAlpha);
		color.SetDestBlend(BlendOperationValue::InvertedSrcAlpha);
		// the roughness is the blend factor, so that it is blended by the same alpha as the color
		color.SetSrcAlphaBlend(writesRoughness ? BlendOperationValue::BlendFactor : BlendOperationValue::Zero);
		color.SetDestAlphaBlend(writesRoughness ? BlendOperationValue::InvertedSrcAlpha : BlendOperationValue::One);

		BlendRenderTargetOptions normal = {};
		normal.SetSrcBlend(BlendOperationValue::SrcAlpha);
		normal.SetDestBlend(BlendOperationValue::InvertedSrcAlpha);
		normal.SetSrcAlphaBlend(BlendOperationValue::Zero);
		normal.SetDestAlphaBlend(BlendOperationValue::One);

		BlendStateOptions options = {};
		options.SetIndependentBlend(true);
		options.SetRenderTargetOptions(color, 0);
		options.SetRenderTargetOptions(normal, 1);

		return options;
	}
}

DecalPass::DecalPass(Graphics& graphics, std::shared_ptr<ShaderResourceViewMultiResource> depth)
	:
	m_depth(std::move(depth)),
	m_instanceBuffer(std::make_shared<ParticleBuffer>(graphics, 0, static_cast<unsigned int>(sizeof(Instance))))
{
	static_assert(sizeof(Instance) == 176);

	m_bindableContainer.AddBindable(m_instanceBuffer);
	m_bindableContainer.AddBindable(m_depth); // t3
	m_bindableContainer.AddBindable(DescriptorHeapBindable::GetResource({ {ShaderVisibilityGraphic::PixelShader, 0, 3} }));
	m_bindableContainer.AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP));

	{
		DynamicConstantBuffer::Layout layout;

		for (const char* name : floatConstants)
			layout.Add<DynamicConstantBuffer::ElementType::Float>(name);

		layout.Add<DynamicConstantBuffer::ElementType::Uint>("firstInstance");

		layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

		DynamicConstantBuffer::Data data(layout);

		for (const char* name : floatConstants)
			*data.Get<DynamicConstantBuffer::ElementType::Float>(name) = 0.0f;

		*data.Get<DynamicConstantBuffer::ElementType::Uint>("firstInstance") = 0;

		m_constants = std::make_shared<RootSignatureConstants>(data, ResourceTargets{ {ShaderVisibilityGraphic::AllShaders, 0} });
		m_bindableContainer.AddBindable(m_constants);
	}

	// only the back faces and no depth test, so that the camera may be inside of the box
	ObjectRasterizerStateOptions rasterizerOptions;
	rasterizerOptions.SetCulling(CullingMode::cull_front);

	DepthStencilStateOptions depthStencilOptions = {};
	depthStencilOptions.SetDepthEnable(false);
	depthStencilOptions.SetDepthWriteMask(DepthWriteMask::Zero);

	m_bindableContainer.AddBindable(Shader::GetResource(graphics, L"VS_Decal", ShaderType::VertexShader));
	m_bindableContainer.AddBindable(Shader::GetResource(graphics, L"PS_Decal", ShaderType::PixelShader));
	m_bindableContainer.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	m_bindableContainer.AddBindable(ViewPort::GetResource(graphics));
	m_bindableContainer.AddBindable(DepthStencilState::GetResource(graphics, depthStencilOptions));
	m_bindableContainer.AddBindable(RasterizerState::GetResource(graphics, {}, rasterizerOptions));
}

void DecalPass::Initialize(Graphics& graphics, Scene& scene)
{
	m_bindableContainer.Initialize(graphics, graphics.GetRenderer().GetPipeline());

	for (DescriptorBindable* descriptorBindable : m_bindableContainer.GetDescriptorBindables())
		descriptorBindable->Initialize(graphics);

	{
		RootSignatureParams rootParams = {};

		for (RootSignatureBindable* rootSignatureBindable : m_bindableContainer.GetRootSignatureBindables())
			rootSignatureBindable->AddGraphicsRootSignatureParam(&rootParams);

		m_rootSignatureLayout = rootParams.GetLayout();
		m_rootSignature = RootSignature::GetResource(graphics, std::move(rootParams));
	}

	for (size_t i = 0; i < m_pipelineStates.size(); i++)
	{
		GraphicsPipelineStateParams params = {};

		for (PipelineStateBindable* pipelineStateBindable : m_bindableContainer.GetPipelineStateBindables())
			pipelineStateBindable->AddPipelineStateParam(graphics, &params);

		BlendState::GetResource(graphics, GetBlendOptions(i == 1))->AddPipelineStateParam(graphics, &params);

		params.SetRootSignature(m_rootSignature.get());
		params.SetSampleMask(0xffffffff);
		params.SetSampleDesc(1, 0);
		params.SetNumRenderTargets(static_cast<UINT>(GetRenderTargets().size()));

		for (UINT target = 0; target < GetRenderTargets().size(); target++)
			params.SetRenderTargetFormat(target, GetRenderTargets().at(target).resource->GetFormat());

		params.SetDepthStencilFormat(DXGI_FORMAT_UNKNOWN);

		m_pipelineStates[i] = GraphicsPipelineState::GetResource(graphics, std::move(params));
	}
}

void DecalPass::Prepare(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	using DirectX::XMMATRIX;

	m_runs.clear();

	// images of decals which are gone, such as those of an unloaded region
	std::erase_if(m_generatedTextures, [&graphics](auto& entry)
		{
			GeneratedTexture& generated = entry.second;

			if (generated.image.use_count() > 1)
				return false;

			// the GPU may still read the texture and its slot
			FrameResourceDeleter& deleter = *graphics.GetFrameResourceDeleter();
			deleter.DeleteResource(graphics, std::move(generated.texture));
			deleter.DeleteResource(graphics, graphics.GetDescriptorHeap().MakeOwner(generated.descriptor));

			return true;
		});

	Registry& registry = scene.GetRegistry();

	std::vector<Decals::Candidate> candidates;
	std::vector<const DecalComponent*> components;

	registry.ForEach<DecalComponent, TransformComponent, IdComponent>([&](Entity, const DecalComponent& decal, const TransformComponent& transform, const IdComponent& id)
		{
			if (!decal.material || !(decal.opacity > 0.0f))
				return;

			Decals::Candidate candidate;

			if (!Decals::MakeCandidate(transform.GetWorldTransform(), decal.sortOrder, id.id, components.size(), candidate))
				return;

			candidates.push_back(candidate);
			components.push_back(&decal);
		});

	if (candidates.empty())
		return;

	const CameraComponent& camera = scene.GetActiveCameraComponent();

	Decals::Select(candidates, camera.frustum, SceneLimits::maxDecals);

	if (candidates.empty())
		return;

	// the images first, their uploads are copies too
	std::vector<std::pair<std::uint32_t, std::uint32_t>> textures;
	textures.reserve(candidates.size());

	for (const Decals::Candidate& candidate : candidates)
	{
		const DecalMaterial& material = *components[candidate.index]->material;

		std::uint32_t albedo;

		if (!material.albedo && !material.albedoPath.empty())
			albedo = GetTexture(graphics, material.albedoPath, true);
		else
		{
			if (!material.albedo && !m_white)
				m_white = std::make_shared<const DecalImage>(DecalImage{ 1, 1, { 0xFFFFFFFF } });

			albedo = GetTexture(graphics, material.albedo ? material.albedo : m_white, true);
		}

		std::uint32_t normal = noTexture;

		if (material.normal)
			normal = GetTexture(graphics, material.normal, false);
		else if (!material.normalPath.empty())
			normal = GetTexture(graphics, material.normalPath, false);

		textures.emplace_back(albedo, normal);
	}

	Instance* instances = static_cast<Instance*>(m_instanceBuffer->Map(graphics, candidates.size()));

	for (size_t i = 0; i < candidates.size(); i++)
	{
		const DecalComponent& decal = *components[candidates[i].index];
		const DecalMaterial& material = *decal.material;

		const XMMATRIX boxToView = DirectX::XMMatrixMultiply(DirectX::XMLoadFloat4x4(&candidates[i].world), camera.view);

		// built here, the upload memory is only to be written
		Instance instance = {};
		DirectX::XMStoreFloat4x4(&instance.boxToView, boxToView);
		DirectX::XMStoreFloat4x4(&instance.viewToBox, DirectX::XMMatrixInverse(nullptr, boxToView));
		instance.color = { material.color.x, material.color.y, material.color.z, std::clamp(decal.opacity, 0.0f, 1.0f) };
		instance.albedoIndex = textures[i].first;
		instance.normalIndex = textures[i].second;
		instance.cosFadeStart = std::cos(decal.fadeStartAngle);
		instance.cosFadeEnd = std::cos(decal.fadeEndAngle);
		instance.normalStrength = decal.normalStrength;
		instance.winding = DirectX::XMVectorGetX(DirectX::XMMatrixDeterminant(DirectX::XMLoadFloat4x4(&candidates[i].world))) < 0.0f ? -1.0f : 1.0f;

		std::memcpy(instances + i, &instance, sizeof(Instance));

		std::optional<float> roughness = material.roughness;

		if (roughness)
			roughness = std::clamp(*roughness, 0.0f, 1.0f);

		if (!m_runs.empty() && m_runs.back().roughness == roughness)
			m_runs.back().instanceCount++;
		else
			m_runs.push_back({ roughness, static_cast<std::uint32_t>(i), 1 });
	}

	m_instanceBuffer->Upload(graphics, commandList);

	DirectX::XMFLOAT4X4 projection;
	DirectX::XMStoreFloat4x4(&projection, camera.jitteredProjection);
	m_projection = { projection._11, projection._22, projection._33, projection._43 };
	m_jitterOffset = { projection._31, projection._32 };
	m_mipBias = graphics.GetTemporalState().mipBias;
}

unsigned int DecalPass::GetTexture(Graphics& graphics, const std::shared_ptr<const DecalImage>& image, bool isColor)
{
	const auto found = m_generatedTextures.find(image.get());

	if (found != m_generatedTextures.end())
		return found->second.descriptor;

	const std::vector<DecalImage> levels = Decals::CreateMipChain(*image);
	const DXGI_FORMAT format = isColor ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;

	GeneratedTexture generated;
	generated.image = image;
	generated.texture = std::make_shared<GraphicsTexture>(graphics, GraphicsTextureDimensions(image->width, image->height, static_cast<unsigned int>(levels.size())), format,
		GraphicsTexture::CPUAccess::notavailable, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_NONE);

	Pipeline& pipeline = graphics.GetRenderer().GetPipeline();

	for (unsigned int mip = 0; mip < levels.size(); mip++)
		generated.texture->Update(graphics, pipeline, levels[mip].pixels.data(), levels[mip].width * 4, levels[mip].height, levels[mip].width * 4, mip, format);

	D3D12_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
	viewDesc.Format = format;
	viewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	viewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	viewDesc.Texture2D.MipLevels = static_cast<UINT>(levels.size());

	graphics.GetDescriptorHeap().RequestMoreSpace();
	graphics.GetDescriptorHeap().Update(graphics);

	generated.descriptor = graphics.GetDescriptorHeap().GetNextHandle().offsetInDescriptorFromStart;
	graphics.GetDescriptorHeap().CreateShaderResourceView(graphics, generated.descriptor, generated.texture->GetResource(), &viewDesc);

	return m_generatedTextures.emplace(image.get(), std::move(generated)).first->second.descriptor;
}

unsigned int DecalPass::GetTexture(Graphics& graphics, const std::string& path, bool isColor)
{
	const std::string key = (isColor ? 'c' : 'n') + path;
	const auto found = m_loadedTextures.find(key);

	if (found != m_loadedTextures.end())
		return found->second.descriptor;

	LoadedTexture loaded;
	loaded.texture = Texture::GetResource(graphics, path.c_str(), isColor ? TextureType::texture_albedo : TextureType::texture_normal);
	loaded.texture->InitializeGraphicResources(graphics, graphics.GetRenderer().GetPipeline());

	graphics.GetDescriptorHeap().Update(graphics);
	static_cast<DescriptorBindable&>(*loaded.texture).Initialize(graphics);

	loaded.descriptor = loaded.texture->GetOffsetInDescriptor();

	return m_loadedTextures.emplace(key, std::move(loaded)).first->second.descriptor;
}

void DecalPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{
	if (m_runs.empty())
		return;

	RenderPass::SetCorrectStates(graphics, commandList);

	// the passes which test depth make it a depth target again
	commandList->SetAllResourcesStates(graphics, m_depth->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
}

void DecalPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (m_runs.empty())
		return;

	DynamicConstantBuffer::Data& data = m_constants->GetData();

	*data.Get<DynamicConstantBuffer::ElementType::Float>("projectionX") = m_projection.x;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("projectionY") = m_projection.y;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("projectionZ") = m_projection.z;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("projectionW") = m_projection.w;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("offsetX") = m_jitterOffset.x;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("offsetY") = m_jitterOffset.y;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("mipBias") = m_mipBias;

	commandList->BeginRenderPass(graphics, this);

	for (const Run& run : m_runs)
	{
		*data.Get<DynamicConstantBuffer::ElementType::Uint>("firstInstance") = run.firstInstance;
		m_constants->SetUpdated(true);

		commandList->SetPipelineState(graphics, m_pipelineStates[run.roughness.has_value()].get());
		commandList->SetGraphicsRootSignature(graphics, m_rootSignature.get());

		m_rootSignatureLayout.BindToCommandList(graphics, commandList);

		for (CommandListBindable* commandListBindable : m_bindableContainer.GetCommandListBindables())
			commandListBindable->BindToCommandList(graphics, commandList);

		if (run.roughness)
		{
			const float factor[4] = { *run.roughness, *run.roughness, *run.roughness, *run.roughness };

			THROW_INFO_ERROR(commandList->Get()->OMSetBlendFactor(factor));
		}

		commandList->Draw(graphics, cubeVertices, run.instanceCount);
	}

	commandList->EndRenderPass(graphics);
}
