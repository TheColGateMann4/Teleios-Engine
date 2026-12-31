#pragma once
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Shaders/TargetShaders.h"

#include "Graphics/Core/DescriptorHeap.h"
#include "Bindable.h"
#include "TextureProcessor.h"

class CommandList;
class RootSignature;
class Graphics;
class Pipeline;

class GraphicsTexture;

namespace DirectX
{
	class ScratchImage;
};

// a texture which shaders reach through its index in the descriptor heap
class IndexedTexture
{
public:
	virtual ~IndexedTexture() = default;

	virtual UINT GetOffsetInDescriptor() const = 0;
	virtual TextureType GetTextureType() const = 0;
};

class Texture : public Bindable, public DescriptorBindable, public IndexedTexture
{
public:
	Texture(Graphics& graphics, const char* path, TextureType type, int flags = TextureFlags::None);

public:
	virtual void Initialize(Graphics& graphics, DescriptorHeap::DescriptorInfo descriptorInfo, unsigned int descriptorNum) override;

protected:
	virtual void Initialize(Graphics& graphics) override;

public:
	static std::shared_ptr<Texture> GetResource(Graphics& graphics, const char* path, TextureType type, int flags = TextureFlags::None);

	static std::string GetIdentifier(const char* path, TextureType type, int flags);

public:
	void InitializeGraphicResources(Graphics& graphics, Pipeline& pipeline);
	
	virtual BindableType GetBindableType() const override;

	virtual DescriptorType GetDescriptorType() const override;

	D3D12_CPU_DESCRIPTOR_HANDLE GetCPUDescriptor(Graphics& graphics) const;

	virtual D3D12_GPU_DESCRIPTOR_HANDLE GetDescriptorHeapGPUHandle(Graphics& graphics) const override;

	virtual TextureType GetTextureType() const override;

	virtual UINT GetOffsetInDescriptor() const override;

	GraphicsTexture* GetTexture() const;

	bool IsAlphaOpaque() const;

	DXGI_FORMAT GetOriginalFormat() const;

	static DXGI_FORMAT GetCorrectedFormat(DXGI_FORMAT format);
	static DXGI_FORMAT GetLinearFormat(DXGI_FORMAT format);
	static DXGI_FORMAT GetSRGBFormat(DXGI_FORMAT format);
	static DXGI_FORMAT GetCompressedFormat(DXGI_FORMAT format, bool withAlpha = false);

	static bool IsSRGBTypeTexture(TextureType type);

private:
	void ReadAndUploadData(Graphics& graphics, Pipeline& pipeline);

	bool LoadCachedImage(const std::filesystem::path& entryPath, DirectX::ScratchImage& targetImage) const;

	// texture saving
	void SaveProcessedTexture(const std::filesystem::path& entryPath, const DirectX::ScratchImage& image) const;

	// data uploading
	void UploadImage(Graphics& graphics, Pipeline& pipeline, const DirectX::ScratchImage& targetImage);

private:
	std::shared_ptr<GraphicsTexture> m_gpuTexture;

	std::string m_path;
	std::filesystem::path m_cacheEntryPath;
	TextureType m_type;
	TextureSettings m_settings;
	TextureInfo m_info;

	unsigned int m_textureDescriptor = -1;

	bool m_resourcesInitialized = false;
};