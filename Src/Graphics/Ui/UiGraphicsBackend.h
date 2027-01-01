#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Ui/UiRenderBackend.h"

#include <map>
#include <unordered_map>

class Graphics;
class CommandList;
class GraphicsBuffer;
class GraphicsTexture;
class Texture;

// draws the interface of the game with buffers, textures and the descriptor heap of the engine.
// Recorded by UiPass, has to be destroyed before Graphics
class UiGraphicsBackend : public UiRenderBackend
{
public:
	UiGraphicsBackend(Graphics& graphics);
	virtual ~UiGraphicsBackend() override;
	UiGraphicsBackend(const UiGraphicsBackend&) = delete;

public: // UiRenderBackend
	virtual UiGeometryHandle CreateGeometry(std::span<const UiVertex> vertices, std::span<const int> indices) override;
	virtual void ReleaseGeometry(UiGeometryHandle geometry) override;

	virtual UiTextureHandle CreateTexture(std::span<const std::byte> pixels, unsigned int width, unsigned int height) override;
	virtual UiTextureHandle LoadImageFile(const std::string& path, unsigned int& width, unsigned int& height, std::string& error) override;
	virtual UiTextureHandle CreateEngineTexture(std::shared_ptr<IndexedTexture> texture) override;
	virtual void ReleaseTexture(UiTextureHandle texture) override;

	virtual void SetDrawList(const UiDrawList* drawList) override;

public: // Execution, for UiPass
	bool HasWork() const;

	// records into the command list, 'target' of the size of the output is in the render target state
	void Record(Graphics& graphics, CommandList& commandList, D3D12_CPU_DESCRIPTOR_HANDLE target);

private:
	// a part of an upload buffer, which stays mapped
	struct Page
	{
		std::shared_ptr<GraphicsBuffer> buffer;
		std::byte* data = nullptr;
		D3D12_GPU_VIRTUAL_ADDRESS address = 0;
		std::map<size_t, size_t> freeBlocks; // offset and size
		size_t size = 0;
	};

	struct Geometry
	{
		// gives the block back to its page
		std::shared_ptr<void> block;
		D3D12_VERTEX_BUFFER_VIEW vertices = {};
		D3D12_INDEX_BUFFER_VIEW indices = {};
		unsigned int indexCount = 0;
	};

	struct Image
	{
		std::shared_ptr<GraphicsTexture> texture; // made from pixels
		std::shared_ptr<GraphicsBuffer> upload; // until it is recorded
		std::shared_ptr<void> descriptorOwner;
		std::shared_ptr<IndexedTexture> engineTexture;
		std::shared_ptr<Texture> fileTexture; // engineTexture which still has to be uploaded
		unsigned int descriptor = 0;
		unsigned int flags = 0;
	};

private:
	Geometry Allocate(size_t vertexBytes, size_t indexBytes);
	UiTextureHandle Add(Image image);
	void RecordUploads(Graphics& graphics, CommandList& commandList);
	void CreatePipelines(Graphics& graphics);
	void CreateStencil(Graphics& graphics, unsigned int width, unsigned int height);

private:
	enum PipelineType
	{
		Pipeline_Draw,
		Pipeline_DrawClipped,
		Pipeline_ClipWrite,
		Pipeline_ClipIncrement,
		Pipeline_Count
	};

	Graphics& m_graphics;

	// shared with the blocks, which may wait for the GPU longer than the backend lives
	std::vector<std::shared_ptr<Page>> m_pages;

	std::unordered_map<UiGeometryHandle, Geometry> m_geometries;
	std::unordered_map<UiTextureHandle, Image> m_textures;
	std::vector<UiTextureHandle> m_pendingUploads;
	UiGeometryHandle m_nextGeometry = 1;
	UiTextureHandle m_nextTexture = 1;

	const UiDrawList* m_drawList = nullptr;

	Microsoft::WRL::ComPtr<ID3D12RootSignature> pRootSignature;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pPipelineStates[Pipeline_Count];

	// for clip masks, made when one is used first
	Microsoft::WRL::ComPtr<ID3D12Resource> pStencil;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pStencilHeap;
	unsigned int m_stencilWidth = 0;
	unsigned int m_stencilHeight = 0;
};
