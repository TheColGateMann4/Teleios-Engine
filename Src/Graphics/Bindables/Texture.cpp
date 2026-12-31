#include "Texture.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/TempCommandList.h"
#include "Graphics/Core/DescriptorHeap.h"
#include "Macros/ErrorMacros.h"
#include "Assets/TextureFile.h"

#include <DirectXTex.h>

#include "Graphics/Core/ResourceList.h"

#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/CommandList.h"
#include "Shader.h"
#include "UnorderedAccessView.h"
#include "ShaderResourceView.h"
#include "ConstantBuffer.h"
#include "Sampler.h"

#include "Graphics/Core/Pipeline.h"

#include "Graphics/Resources/GraphicsTexture.h"

Texture::Texture(Graphics& graphics, const char* path, TextureType type, int flags)
	:
	m_path(path),
	m_type(type),
	m_settings(TextureFormat::MakeSettings(type, flags))
{
	graphics.GetDescriptorHeap().RequestMoreSpace();

	// reading the imported texture and creating the GPU resource
	TextureContent content = TextureFile::Load(m_path, TextureFile::MakeAssetSettings(m_settings));

	DirectX::TexMetadata metadata = {};

	HRESULT hr;
	THROW_ERROR_NO_MSGS(DirectX::GetMetadataFromDDSMemory(content.dds.data(), content.dds.size(), DirectX::DDS_FLAGS_NONE, metadata));

	m_mipLevels = static_cast<unsigned int>(metadata.mipLevels);
	m_originalFormat = content.originalFormat;
	m_isAlphaOpaque = content.isAlphaOpaque;
	m_dds = std::move(content.dds);

	m_gpuTexture = std::make_shared<GraphicsTexture>(graphics, GraphicsTextureDimensions(metadata.width, metadata.height, m_mipLevels), content.format, GraphicsTexture::CPUAccess::notavailable, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_NONE);
}

void Texture::Initialize(Graphics& graphics, DescriptorHeap::DescriptorInfo descriptorInfo, unsigned int descriptorNum)
{
	D3D12_SHADER_RESOURCE_VIEW_DESC shaderResourceViewDesc = {};
	shaderResourceViewDesc.Format = m_gpuTexture->GetFormat();
	shaderResourceViewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	shaderResourceViewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	shaderResourceViewDesc.Texture2D.MostDetailedMip = 0;
	shaderResourceViewDesc.Texture2D.MipLevels = m_mipLevels;
	shaderResourceViewDesc.Texture2D.PlaneSlice = 0;
	shaderResourceViewDesc.Texture2D.ResourceMinLODClamp = 0;

	// creating SRV for texture resource on GPU memory
	{
		m_textureDescriptor = descriptorInfo.offsetInDescriptorFromStart;

		graphics.GetDescriptorHeap().CreateShaderResourceView(graphics, descriptorInfo.offsetInDescriptorFromStart,
			m_gpuTexture->GetResource(),
			&shaderResourceViewDesc
		);
	}
}

void Texture::Initialize(Graphics& graphics)
{
	// called again for every job which uses the texture, the slot is taken only once
	DescriptorHeap::DescriptorInfo descriptorInfo = m_textureDescriptor == static_cast<unsigned int>(-1)
		? graphics.GetDescriptorHeap().GetNextHandle()
		: graphics.GetDescriptorHeap().GetHandle(m_textureDescriptor);

	Initialize(graphics, descriptorInfo, 0);
}

std::shared_ptr<Texture> Texture::GetResource(Graphics& graphics, const char* path, TextureType type, int flags)
{
	return ResourceList::GetResource<Texture>(graphics, path, type, flags);
}

std::string Texture::GetIdentifier(const char* path, TextureType type, int flags)
{
	std::string resultString = "Texture#";

	resultString += path;
	resultString += '#';

	resultString += std::to_string(static_cast<int>(type));
	resultString += '#';
	resultString += std::to_string(static_cast<int>(flags));

	return resultString;
}

void Texture::InitializeGraphicResources(Graphics& graphics, Pipeline& pipeline)
{
	if (m_resourcesInitialized)
		return;

	BEGIN_COMMAND_LIST_EVENT(pipeline.GetGraphicCommandList(), "Initializing Texture " + m_path);

	{
		DirectX::ScratchImage image;

		HRESULT hr;
		THROW_ERROR_NO_MSGS(DirectX::LoadFromDDSMemory(m_dds.data(), m_dds.size(), DirectX::DDS_FLAGS_NONE, nullptr, image));

		UploadImage(graphics, pipeline, image);
	}

	m_dds = {};

	END_COMMAND_LIST_EVENT(pipeline.GetGraphicCommandList());

	m_resourcesInitialized = true;
}

BindableType Texture::GetBindableType() const
{
	return BindableType::bindable_texture;
}

DescriptorType Texture::GetDescriptorType() const
{
	return DescriptorType::descriptor_SRV;
}

D3D12_CPU_DESCRIPTOR_HANDLE Texture::GetCPUDescriptor(Graphics& graphics) const
{
	return graphics.GetDescriptorHeap().GetHandle(m_textureDescriptor).descriptorCpuHandle;
}

D3D12_GPU_DESCRIPTOR_HANDLE Texture::GetDescriptorHeapGPUHandle(Graphics& graphics) const
{
	return graphics.GetDescriptorHeap().GetHandle(m_textureDescriptor).descriptorHeapGpuHandle;
}

TextureType Texture::GetTextureType() const
{
	return m_type;
}

UINT Texture::GetOffsetInDescriptor() const
{
	return m_textureDescriptor;
}

GraphicsTexture* Texture::GetTexture() const
{
	return m_gpuTexture.get();
}

bool Texture::IsAlphaOpaque() const
{
	return m_isAlphaOpaque;
}

DXGI_FORMAT Texture::GetOriginalFormat() const
{
	return m_originalFormat;
}

bool Texture::IsSRGBTypeTexture(TextureType type)
{
	return TextureFormat::IsSRGBTypeTexture(type);
}

DXGI_FORMAT Texture::GetCorrectedFormat(DXGI_FORMAT format)
{
	return TextureFormat::GetCorrectedFormat(format);
}

DXGI_FORMAT Texture::GetLinearFormat(DXGI_FORMAT format)
{
	return TextureFormat::GetLinearFormat(format);
}

DXGI_FORMAT Texture::GetSRGBFormat(DXGI_FORMAT format)
{
	return TextureFormat::GetSRGBFormat(format);
}

DXGI_FORMAT Texture::GetCompressedFormat(DXGI_FORMAT format, bool withAlpha)
{
	return TextureFormat::GetCompressedFormat(format, withAlpha);
}

void Texture::UploadImage(Graphics& graphics, Pipeline& pipeline, const DirectX::ScratchImage& targetImage)
{
	DXGI_FORMAT format = GetCorrectedFormat(targetImage.GetMetadata().format);
	format = m_settings.srgb ? GetSRGBFormat(format) : GetLinearFormat(format);

	for (int targetMip = 0; targetMip < m_mipLevels; targetMip++)
	{
		const DirectX::Image* pTargetImageData = targetImage.GetImage(targetMip, 0, 0);

		THROW_INTERNAL_ERROR_IF("Failed to get image mip", pTargetImageData == nullptr);

		const DirectX::Image& targetImageData = *pTargetImageData;

		unsigned int mipSize = targetImageData.slicePitch;
		unsigned int rowSize = targetImageData.rowPitch; // DirectXTex provides data padding-less, so pitch=size
		unsigned int numRows = mipSize / rowSize;

		m_gpuTexture->Update(graphics, pipeline, targetImageData.pixels, rowSize, numRows, targetImageData.rowPitch, targetMip, format);
	}
}