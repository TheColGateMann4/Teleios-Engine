#include "Texture.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/TempCommandList.h"
#include "Graphics/Core/DescriptorHeap.h"
#include "Macros/ErrorMacros.h"
#include "System/ContentPaths.h"
#include "TextureCache.h"

#include <DirectXTex.h>

#include <mutex>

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

namespace
{
	// cache entries which were not used for this long are removed
	constexpr std::chrono::hours maxUnusedCacheAge = std::chrono::hours(24 * 30);

	std::filesystem::path GetCacheFolder()
	{
		return std::filesystem::current_path() / "Textures";
	}
}

Texture::Texture(Graphics& graphics, const char* path, TextureType type, int flags)
	:
	m_path(ContentPaths::ResolveAsset(path)),
	m_type(type),
	m_settings(TextureProcessor::MakeSettings(type, flags))
{
	graphics.GetDescriptorHeap().RequestMoreSpace();

	// reading file metadata and creating GPU resource
	m_info = TextureProcessor::ReadInfo(m_path, m_settings);

	m_gpuTexture = std::make_shared<GraphicsTexture>(graphics, GraphicsTextureDimensions(m_info.width, m_info.height, m_info.mipLevels), m_info.format, GraphicsTexture::CPUAccess::notavailable, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_NONE);

	// marked already here, so all textures of a scene are marked before the first upload removes unused entries
	if (!m_info.handMadeImagePath)
	{
		m_cacheEntryPath = TextureCache::GetEntryPath(GetCacheFolder(), m_path, TextureProcessor::GetCacheSettings(m_settings, m_info));
		TextureCache::MarkUsed(m_cacheEntryPath);
	}
}

void Texture::Initialize(Graphics& graphics, DescriptorHeap::DescriptorInfo descriptorInfo, unsigned int descriptorNum)
{
	D3D12_SHADER_RESOURCE_VIEW_DESC shaderResourceViewDesc = {};
	shaderResourceViewDesc.Format = m_gpuTexture->GetFormat();
	shaderResourceViewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	shaderResourceViewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	shaderResourceViewDesc.Texture2D.MostDetailedMip = 0;
	shaderResourceViewDesc.Texture2D.MipLevels = m_info.mipLevels;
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

	ReadAndUploadData(graphics, pipeline);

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
	return m_info.isAlphaOpaque;
}

DXGI_FORMAT Texture::GetOriginalFormat() const
{
	return m_info.originalFormat;
}

bool Texture::IsSRGBTypeTexture(TextureType type)
{
	return TextureProcessor::IsSRGBTypeTexture(type);
}

DXGI_FORMAT Texture::GetCorrectedFormat(DXGI_FORMAT format)
{
	return TextureProcessor::GetCorrectedFormat(format);
}

DXGI_FORMAT Texture::GetLinearFormat(DXGI_FORMAT format)
{
	return TextureProcessor::GetLinearFormat(format);
}

DXGI_FORMAT Texture::GetSRGBFormat(DXGI_FORMAT format)
{
	return TextureProcessor::GetSRGBFormat(format);
}

DXGI_FORMAT Texture::GetCompressedFormat(DXGI_FORMAT format, bool withAlpha)
{
	return TextureProcessor::GetCompressedFormat(format, withAlpha);
}

void Texture::ReadAndUploadData(Graphics& graphics, Pipeline& pipeline)
{
	if (!m_info.handMadeImagePath)
	{
		static std::once_flag cacheCleaned;
		std::call_once(cacheCleaned, [] { TextureCache::RemoveUnused(GetCacheFolder(), maxUnusedCacheAge); });

		DirectX::ScratchImage cachedImage = {};

		if (LoadCachedImage(m_cacheEntryPath, cachedImage))
		{
			UploadImage(graphics, pipeline, cachedImage);
			return;
		}
	}

	const DirectX::ScratchImage image = TextureProcessor::Process(m_path, m_settings, m_info);

	// uploading image to gpu
	UploadImage(graphics, pipeline, image);

	// saving image we processed to the cache. Hand made dds files are never cached
	if (!m_info.handMadeImagePath)
		SaveProcessedTexture(m_cacheEntryPath, image);
}

bool Texture::LoadCachedImage(const std::filesystem::path& entryPath, DirectX::ScratchImage& targetImage) const
{
	std::error_code error;

	if (!std::filesystem::exists(entryPath, error))
		return false;

	// not using THROW_ERROR, since a damaged or busy cache file only means the texture has to be processed again
	const HRESULT hr = DirectX::LoadFromDDSFile(
		entryPath.c_str(),
		DirectX::DDS_FLAGS_NONE,
		nullptr,
		targetImage
	);

	if (FAILED(hr))
		return false;

	const DirectX::TexMetadata& metadata = targetImage.GetMetadata();

	return metadata.width == m_info.width &&
		metadata.height == m_info.height &&
		metadata.mipLevels == m_info.mipLevels &&
		DirectX::IsCompressed(metadata.format) == m_settings.compression;
}

void Texture::SaveProcessedTexture(const std::filesystem::path& entryPath, const DirectX::ScratchImage& image) const
{
	// the cache is only an optimisation, so failing to write it is not an error
	std::error_code error;

	std::filesystem::create_directories(entryPath.parent_path(), error);

	const std::filesystem::path temporaryPath = TextureCache::GetTemporaryPath(entryPath);

	const HRESULT hr = DirectX::SaveToDDSFile(
		image.GetImages(),
		image.GetImageCount(),
		image.GetMetadata(),
		DirectX::DDS_FLAGS_NONE,
		temporaryPath.c_str()
	);

	if (FAILED(hr))
	{
		std::filesystem::remove(temporaryPath, error);
		return;
	}

	TextureCache::Commit(temporaryPath, entryPath);
}

void Texture::UploadImage(Graphics& graphics, Pipeline& pipeline, const DirectX::ScratchImage& targetImage)
{
	DXGI_FORMAT format = GetCorrectedFormat(targetImage.GetMetadata().format);
	format = m_settings.srgb ? GetSRGBFormat(format) : GetLinearFormat(format);

	for (int targetMip = 0; targetMip < m_info.mipLevels; targetMip++)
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