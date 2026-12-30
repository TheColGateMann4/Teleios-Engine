#include "ShaderResourceView.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Core/CommandList.h"
#include "Macros/ErrorMacros.h"

#include "Texture.h" // for Texture::GetLinearFormat()
#include "Graphics/Resources/GraphicsTexture.h"
#include "Graphics/Resources/GraphicsBuffer.h"

#include "Graphics/Core/ResourceList.h"

ShaderResourceViewBase::ShaderResourceViewBase(unsigned int slot)
	:
	RootSignatureBindable(ResourceTargets{{ShaderVisibilityGraphic::AllShaders, slot}})
{

}

void ShaderResourceViewBase::AddGraphicsRootSignatureParam(RootSignatureParams* rootSignatureParams)
{
	for(const auto& target : GetTargets())
		rootSignatureParams->AddDescriptorTableParameter(this, target);
}

void ShaderResourceViewBase::BindToCommandListAsRootParam(Graphics& graphics, CommandList* commandList, const RootBinding& binding)
{
	commandList->SetGraphicsDescriptorTable(graphics, this, binding);
}

BindableType ShaderResourceViewBase::GetBindableType() const
{
	return BindableType::bindable_shaderResourceView;
}

DescriptorType ShaderResourceViewBase::GetDescriptorType() const
{
	return DescriptorType::descriptor_SRV;
}

RootSignatureBindableType ShaderResourceViewBase::GetRootSignatureBindableType() const
{
	return RootSignatureBindableType::rootSignature_DescriptorTable;
}

void ShaderResourceViewBase::InitializeTextureSRV(Graphics& graphics, unsigned int targetMip, DescriptorHeap::DescriptorInfo& descriptor, const GraphicsTexture* texture)
{
	THROW_INTERNAL_ERROR_IF("GraphicsTexture was NULL", texture == nullptr);

	GraphicsTextureDimensions dimensions = texture->GetDimensions();

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Format = Texture::GetLinearFormat(Texture::GetCorrectedFormat(texture->GetFormat()));
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	if (dimensions.arraySize % 6 == 0)
	{
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
		srvDesc.TextureCube = {};
		srvDesc.TextureCube.MostDetailedMip = 0;
		srvDesc.TextureCube.MipLevels = targetMip + 1;
		srvDesc.TextureCube.ResourceMinLODClamp = static_cast<FLOAT>(targetMip);
	}
	else
	{
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D = {};
		srvDesc.Texture2D.MostDetailedMip = 0;
		srvDesc.Texture2D.MipLevels = targetMip + 1;
		srvDesc.Texture2D.PlaneSlice = 0;
		srvDesc.Texture2D.ResourceMinLODClamp = targetMip;
	}

	graphics.GetDescriptorHeap().CreateShaderResourceView(graphics, descriptor.offsetInDescriptorFromStart,
		texture->GetResource(),
		&srvDesc
	);
}

void ShaderResourceViewBase::InitializeBufferSRV(Graphics& graphics, DescriptorHeap::DescriptorInfo& descriptor, const GraphicsBuffer* buffer)
{
	THROW_INTERNAL_ERROR_IF("GraphicsBuffer was NULL", buffer == nullptr);

	// creating UAV
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Format = DXGI_FORMAT_UNKNOWN;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Buffer = {};
		srvDesc.Buffer.FirstElement = 0;
		srvDesc.Buffer.NumElements = buffer->GetNumElements();
		srvDesc.Buffer.StructureByteStride = buffer->GetByteStride();
		srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;

		graphics.GetDescriptorHeap().CreateShaderResourceView(graphics, descriptor.offsetInDescriptorFromStart,
			buffer->GetResource(),
			&srvDesc
		);
	}
}

ShaderResourceView::ShaderResourceView(Graphics& graphics, GraphicsTexture* texture, unsigned int targetMip, UINT slot)
	:
	ShaderResourceViewBase(slot),
	m_targetSubresource(targetMip),
	m_resource(texture)
{
	graphics.GetDescriptorHeap().RequestMoreSpace();
}

ShaderResourceView::ShaderResourceView(Graphics& graphics, GraphicsBuffer* buffer, UINT slot)
	:
	ShaderResourceViewBase(slot),
	m_resource(buffer)
{
	graphics.GetDescriptorHeap().RequestMoreSpace();
}

D3D12_GPU_DESCRIPTOR_HANDLE ShaderResourceView::GetDescriptorHeapGPUHandle(Graphics& graphics) const
{
	return graphics.GetDescriptorHeap().GetHandle(m_descriptorIndex).descriptorHeapGpuHandle;
}

D3D12_GPU_VIRTUAL_ADDRESS ShaderResourceView::GetGPUAddress(Graphics& graphics) const
{
	return m_resource->GetGPUAddress();
}

UINT ShaderResourceView::GetOffsetInDescriptor(Graphics& graphics) const
{
	return graphics.GetDescriptorHeap().GetHandle(m_descriptorIndex).offsetInDescriptorFromStart;
}

void ShaderResourceView::Initialize(Graphics& graphics, DescriptorHeap::DescriptorInfo descriptorInfo, unsigned int descriptorNum)
{
	GraphicsResourceType resourceType = m_resource->GetResourceType();

	m_descriptorIndex = descriptorInfo.offsetInDescriptorFromStart;
	m_hasDescriptor = true;

	if (resourceType == GraphicsResourceType::texture)
	{
		const GraphicsTexture* texture = static_cast<const GraphicsTexture*>(m_resource);
		InitializeTextureSRV(graphics, m_targetSubresource, descriptorInfo, texture);
	}
	else if (resourceType == GraphicsResourceType::buffer)
	{
		const GraphicsBuffer* buffer = static_cast<const GraphicsBuffer*>(m_resource);
		InitializeBufferSRV(graphics, descriptorInfo, buffer);
	}
}

void ShaderResourceView::Initialize(Graphics& graphics)
{
	// called again for every job which uses the view, the slot is taken only once
	auto descriptor = m_hasDescriptor
		? graphics.GetDescriptorHeap().GetHandle(m_descriptorIndex)
		: graphics.GetDescriptorHeap().GetNextHandle();

	Initialize(graphics, descriptor, 0);
}

ShaderResourceViewMultiResource::ShaderResourceViewMultiResource(Graphics& graphics, BackBufferRenderTarget* renderTarget, UINT slot)
	:
	ShaderResourceViewBase(slot)
{
	unsigned int numBuffers = graphics.GetBufferCount();

	graphics.GetDescriptorHeap().RequestMoreSpace(numBuffers);

	m_resources.reserve(numBuffers);

	for (int i = 0; i < numBuffers; i++)
	{
		GraphicsTexture* frameTexture = renderTarget->GetTexture(i);

		THROW_INTERNAL_ERROR_IF("GraphicsTexture from BackBufferRenderTarget was null", frameTexture == nullptr);

		m_resources.push_back(frameTexture);
	}
}

ShaderResourceViewMultiResource::ShaderResourceViewMultiResource(Graphics& graphics, DepthStencilViewMultiResource* depthStencil, UINT slot)
	:
	ShaderResourceViewBase(slot)
{
	unsigned int numBuffers = graphics.GetBufferCount();

	graphics.GetDescriptorHeap().RequestMoreSpace(numBuffers);

	m_resources.reserve(numBuffers);

	for (int i = 0; i < numBuffers; i++)
	{
		GraphicsTexture* frameTexture = depthStencil->GetResource(i);

		THROW_INTERNAL_ERROR_IF("GraphicsTexture from DepthStencilViewMultiResource was null", frameTexture == nullptr);

		m_resources.push_back(frameTexture);
	}
}

ShaderResourceViewMultiResource::ShaderResourceViewMultiResource(Graphics& graphics, DepthStencilViewCubeMultiResource* depthStencil, UINT slot)
	:
	ShaderResourceViewBase(slot)
{
	unsigned int numBuffers = graphics.GetBufferCount();

	graphics.GetDescriptorHeap().RequestMoreSpace(numBuffers);

	m_resources.reserve(numBuffers);

	for (int i = 0; i < numBuffers; i++)
	{
		GraphicsTexture* frameTexture = depthStencil->GetResource(i);

		THROW_INTERNAL_ERROR_IF("GraphicsTexture from DepthStencilViewMultiResource was null", frameTexture == nullptr);

		m_resources.push_back(frameTexture);
	}
}

D3D12_GPU_DESCRIPTOR_HANDLE ShaderResourceViewMultiResource::GetDescriptorHeapGPUHandle(Graphics& graphics) const
{
	unsigned int currentFrameDescriptorIndex = m_descriptors.at(graphics.GetCurrentBufferIndex());

	return graphics.GetDescriptorHeap().GetHandle(currentFrameDescriptorIndex).descriptorHeapGpuHandle;
}

D3D12_GPU_VIRTUAL_ADDRESS ShaderResourceViewMultiResource::GetGPUAddress(Graphics& graphics) const
{
	return m_resources.at(graphics.GetCurrentBufferIndex())->GetGPUAddress();
}

unsigned int ShaderResourceViewMultiResource::GetOffsetInDescriptor(Graphics& graphics) const
{
	unsigned int currentFrameDescriptorIndex = m_descriptors.at(graphics.GetCurrentBufferIndex());

	return graphics.GetDescriptorHeap().GetHandle(currentFrameDescriptorIndex).offsetInDescriptorFromStart;
}

void ShaderResourceViewMultiResource::Initialize(Graphics& graphics, DescriptorHeap::DescriptorInfo descriptorInfo, unsigned int descriptorNum)
{
	THROW_INTERNAL_ERROR("Explicit Initialization of multi-descriptor bindables hasn't been implemented yet");
}

void ShaderResourceViewMultiResource::Initialize(Graphics& graphics)
{
	unsigned int numResources = static_cast<unsigned int>(m_resources.size());

	// called again for every job which uses the view, the slots are taken only once
	const bool hasDescriptors = !m_descriptors.empty();

	m_descriptors.resize(numResources);

	for (int i = 0; i < numResources; i++)
	{
		GraphicsResource* targetResource = m_resources.at(i);

		GraphicsResourceType resourceType = targetResource->GetResourceType();

		THROW_INTERNAL_ERROR_IF("GraphicsResource type was not texture", resourceType != GraphicsResourceType::texture);

		const GraphicsTexture* texture = static_cast<const GraphicsTexture*>(targetResource);

		DescriptorHeap::DescriptorInfo descriptor = hasDescriptors
			? graphics.GetDescriptorHeap().GetHandle(m_descriptors.at(i))
			: graphics.GetDescriptorHeap().GetNextHandle();

		m_descriptors.at(i) = descriptor.offsetInDescriptorFromStart;

		InitializeTextureSRV(graphics, 0, descriptor, texture);
	}
}

void ShaderResourceViewMultiResource::Refresh(Graphics& graphics, BackBufferRenderTarget* renderTarget)
{
	THROW_INTERNAL_ERROR_IF("BackBufferRenderTarget was null", renderTarget == nullptr);

	const unsigned int numBuffers = graphics.GetBufferCount();
	m_resources.resize(numBuffers);

	for (unsigned int i = 0; i < numBuffers; i++)
	{
		GraphicsTexture* frameTexture = renderTarget->GetTexture(i);

		THROW_INTERNAL_ERROR_IF("GraphicsTexture from BackBufferRenderTarget was null", frameTexture == nullptr);

		m_resources.at(i) = frameTexture;
	}

	RefreshDescriptors(graphics);
}

void ShaderResourceViewMultiResource::Refresh(Graphics& graphics, DepthStencilViewMultiResource* depthStencil)
{
	THROW_INTERNAL_ERROR_IF("DepthStencilViewMultiResource was null", depthStencil == nullptr);

	const unsigned int numBuffers = graphics.GetBufferCount();
	m_resources.resize(numBuffers);

	for (unsigned int i = 0; i < numBuffers; i++)
	{
		GraphicsTexture* frameTexture = depthStencil->GetResource(i);

		THROW_INTERNAL_ERROR_IF("GraphicsTexture from DepthStencilViewMultiResource was null", frameTexture == nullptr);

		m_resources.at(i) = frameTexture;
	}

	RefreshDescriptors(graphics);
}

void ShaderResourceViewMultiResource::RefreshDescriptors(Graphics& graphics)
{
	if (m_descriptors.empty())
		return;

	THROW_INTERNAL_ERROR_IF("Descriptor count mismatch on Refresh", m_descriptors.size() != m_resources.size());

	for (unsigned int i = 0; i < static_cast<unsigned int>(m_resources.size()); i++)
	{
		const GraphicsTexture* texture = static_cast<const GraphicsTexture*>(m_resources.at(i));
		DescriptorHeap::DescriptorInfo descriptor = graphics.GetDescriptorHeap().GetHandle(m_descriptors.at(i));
		InitializeTextureSRV(graphics, 0, descriptor, texture);
	}
}

std::shared_ptr<ShaderResourceViewMultiResource> ShaderResourceViewMultiResource::GetResource(Graphics& graphics, std::string identifier, BackBufferRenderTarget* renderTarget, UINT slot)
{
	return ResourceList::GetResourceByID<ShaderResourceViewMultiResource>(identifier, graphics, renderTarget, slot);
}

std::shared_ptr<ShaderResourceViewMultiResource> ShaderResourceViewMultiResource::GetResource(Graphics& graphics, std::string identifier, DepthStencilViewMultiResource* depthStencil, UINT slot)
{
	return ResourceList::GetResourceByID<ShaderResourceViewMultiResource>(identifier, graphics, depthStencil, slot);
}

std::string ShaderResourceViewMultiResource::GetIdentifier(std::string identifier)
{
	std::string resultString = "ShaderResourceViewMultiResource#";

	resultString += identifier;

	return resultString;
}

GraphicsResource* ShaderResourceViewMultiResource::GetResource(Graphics& graphics) const
{
	return m_resources.at(graphics.GetCurrentBufferIndex());
}