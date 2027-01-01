#pragma once
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Shaders/TargetShaders.h"

#include "Graphics/Core/DescriptorHeap.h"
#include "Bindable.h"
#include "TextureSettings.h"
#include "Graphics/Core/PreparedResources.h"

#include <span>

class CommandList;
class RootSignature;
class Graphics;
class Pipeline;

class GraphicsTexture;
class GraphicsBuffer;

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

	// reads the texture, creates it and fills its uploads in a job, for a constructor which is called later.
	// The handle owns the result. Only from the main thread
	static PreparedHandle Prepare(Graphics& graphics, JobSystem& jobs, const char* path, TextureType type, int flags = TextureFlags::None, JobPriority priority = JobPriority::Background);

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
	// what a job can make without the texture object
	struct Content
	{
		std::shared_ptr<GraphicsTexture> gpuTexture;
		std::vector<std::byte> dds; // empty once the uploads are filled
		std::vector<std::shared_ptr<GraphicsBuffer>> uploads; // one for each mip
		unsigned int mipLevels = 1;
		DXGI_FORMAT originalFormat = DXGI_FORMAT_UNKNOWN;
		bool isAlphaOpaque = false;
	};

	static Content Load(Graphics& graphics, const std::string& path, const TextureSettings& settings);
	static std::vector<std::shared_ptr<GraphicsBuffer>> CreateUploads(Graphics& graphics, GraphicsTexture& texture, std::span<const std::byte> dds);

private:
	std::shared_ptr<GraphicsTexture> m_gpuTexture;

	std::string m_path;
	TextureType m_type;
	TextureSettings m_settings;
	std::vector<std::byte> m_dds; // of the imported texture, only until it is uploaded
	std::vector<std::shared_ptr<GraphicsBuffer>> m_uploads; // of prepared textures, until they are recorded
	unsigned int m_mipLevels = 1;
	DXGI_FORMAT m_originalFormat = DXGI_FORMAT_UNKNOWN;
	bool m_isAlphaOpaque = false;

	unsigned int m_textureDescriptor = -1;
	std::shared_ptr<void> m_descriptorOwner; // gives the slot back with the texture

	bool m_resourcesInitialized = false;
};