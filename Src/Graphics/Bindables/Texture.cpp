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

namespace
{
	struct MipData
	{
		const std::uint8_t* pixels = nullptr;
		size_t rowPitch = 0;
		size_t slicePitch = 0;
	};

	// the mips of a DDS, which points into it. Only if they are stored as they are used, which the importer does.
	// Empty otherwise
	std::vector<MipData> FindMips(std::span<const std::byte> dds, const DirectX::TexMetadata& metadata)
	{
		constexpr size_t headerSize = 4 + 124; // magic number and header
		constexpr size_t extendedHeaderSize = 20;

		if (dds.size() < headerSize)
			return {};

		// the four letters which say that the second header follows
		const bool isExtended = std::memcmp(dds.data() + 84, "DX10", 4) == 0;

		std::vector<MipData> mips(metadata.mipLevels);
		size_t size = isExtended ? headerSize + extendedHeaderSize : headerSize;

		for (size_t mip = 0; mip < mips.size(); mip++)
		{
			HRESULT hr;
			THROW_ERROR_NO_MSGS(DirectX::ComputePitch(metadata.format, std::max<size_t>(metadata.width >> mip, 1), std::max<size_t>(metadata.height >> mip, 1), mips[mip].rowPitch, mips[mip].slicePitch));

			mips[mip].pixels = reinterpret_cast<const std::uint8_t*>(dds.data()) + size;
			size += mips[mip].slicePitch;
		}

		if (size != dds.size())
			return {};

		return mips;
	}
}

Texture::Texture(Graphics& graphics, const char* path, TextureType type, int flags)
	:
	m_path(path),
	m_type(type),
	m_settings(TextureFormat::MakeSettings(type, flags))
{
	graphics.GetDescriptorHeap().RequestMoreSpace();

	std::optional<Content> content = graphics.GetPreparedResources().Take<Texture, Content>(GetIdentifier(path, type, flags));

	if (!content)
		content = Load(graphics, m_path, m_settings);

	m_gpuTexture = std::move(content->gpuTexture);
	m_dds = std::move(content->dds);
	m_uploads = std::move(content->uploads);
	m_mipLevels = content->mipLevels;
	m_originalFormat = content->originalFormat;
	m_isAlphaOpaque = content->isAlphaOpaque;
}

PreparedHandle Texture::Prepare(Graphics& graphics, JobSystem& jobs, const char* path, TextureType type, int flags, JobPriority priority)
{
	const std::string identifier = GetIdentifier(path, type, flags);

	if (ResourceList::Contains<Texture>(identifier))
		return {};

	return graphics.GetPreparedResources().Prepare<Texture, Content>(identifier, jobs, priority,
		[&graphics, path = std::string(path), settings = TextureFormat::MakeSettings(type, flags)]()
		{
			Content content = Load(graphics, path, settings);

			content.uploads = CreateUploads(graphics, *content.gpuTexture, content.dds);
			content.dds = {};

			return content;
		});
}

// reading the imported texture and creating the GPU resource
Texture::Content Texture::Load(Graphics& graphics, const std::string& path, const TextureSettings& settings)
{
	TextureContent texture = TextureFile::Load(path, TextureFile::MakeAssetSettings(settings));

	DirectX::TexMetadata metadata = {};

	HRESULT hr;
	THROW_ERROR_NO_MSGS(DirectX::GetMetadataFromDDSMemory(texture.dds.data(), texture.dds.size(), DirectX::DDS_FLAGS_NONE, metadata));

	Content content;
	content.mipLevels = static_cast<unsigned int>(metadata.mipLevels);
	content.originalFormat = texture.originalFormat;
	content.isAlphaOpaque = texture.isAlphaOpaque;
	content.dds = std::move(texture.dds);
	// vertex shaders sample too, see Surface.hlsli
	content.gpuTexture = std::make_shared<GraphicsTexture>(graphics, GraphicsTextureDimensions(metadata.width, metadata.height, content.mipLevels), texture.format, GraphicsTexture::CPUAccess::notavailable, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_NONE);

	return content;
}

std::vector<std::shared_ptr<GraphicsBuffer>> Texture::CreateUploads(Graphics& graphics, GraphicsTexture& texture, std::span<const std::byte> dds)
{
	HRESULT hr;

	DirectX::TexMetadata metadata = {};
	THROW_ERROR_NO_MSGS(DirectX::GetMetadataFromDDSMemory(dds.data(), dds.size(), DirectX::DDS_FLAGS_NONE, metadata));

	std::vector<MipData> mips = FindMips(dds, metadata);

	// one which DirectXTex has to convert
	DirectX::ScratchImage image;

	if (mips.empty())
	{
		THROW_ERROR_NO_MSGS(DirectX::LoadFromDDSMemory(dds.data(), dds.size(), DirectX::DDS_FLAGS_NONE, nullptr, image));

		for (size_t mip = 0; mip < metadata.mipLevels; mip++)
		{
			const DirectX::Image* pImage = image.GetImage(mip, 0, 0);

			THROW_INTERNAL_ERROR_IF("Failed to get image mip", pImage == nullptr);

			mips.push_back({ pImage->pixels, pImage->rowPitch, pImage->slicePitch });
		}
	}

	std::vector<std::shared_ptr<GraphicsBuffer>> uploads;

	for (unsigned int mip = 0; mip < mips.size(); mip++)
	{
		// DirectXTex provides data padding-less, so pitch=size
		const unsigned int rowSize = static_cast<unsigned int>(mips[mip].rowPitch);
		const unsigned int numRows = static_cast<unsigned int>(mips[mip].slicePitch / mips[mip].rowPitch);

		uploads.push_back(texture.CreateUploadBuffer(graphics, mips[mip].pixels, rowSize, numRows, rowSize, mip));
	}

	return uploads;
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

	if (!m_descriptorOwner)
		m_descriptorOwner = graphics.GetDescriptorHeap().MakeOwner(descriptorInfo.offsetInDescriptorFromStart);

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

	// prepared textures have them already
	if (m_uploads.empty())
		m_uploads = CreateUploads(graphics, *m_gpuTexture, m_dds);

	for (unsigned int mip = 0; mip < m_uploads.size(); mip++)
		m_gpuTexture->CopyUploadBuffer(graphics, pipeline, std::move(m_uploads[mip]), mip);

	m_uploads = {};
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
