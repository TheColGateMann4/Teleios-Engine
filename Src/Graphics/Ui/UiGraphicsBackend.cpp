#include "UiGraphicsBackend.h"

#include "Macros/ErrorMacros.h"
#include "Assets/AssetLibrary.h"
#include "Assets/TextureFile.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/ShaderCompiler.h"
#include "Graphics/Bindables/Texture.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "Graphics/Resources/GraphicsBuffer.h"
#include "Graphics/Resources/GraphicsTexture.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	constexpr size_t pageSize = 1 << 20;
	constexpr size_t blockAlignment = 16;
	constexpr DXGI_FORMAT stencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	// flags of PS_Ui.hlsl
	constexpr unsigned int isTextured = 1 << 0;
	constexpr unsigned int isStraightAlpha = 1 << 1; // premultiplied in the shader
	constexpr unsigned int isEncodedToSrgb = 1 << 2; // sampled as linear values
	constexpr unsigned int isOpaque = 1 << 3;

	enum RootParameter
	{
		Root_Draw,
		Root_Transform,
		Root_Textures
	};

	struct DrawConstants
	{
		float x;
		float y;
		std::uint32_t texture;
		std::uint32_t flags;
	};

	size_t Align(size_t value)
	{
		return (value + blockAlignment - 1) & ~(blockAlignment - 1);
	}

	// from pixels of the interface to clip space, and the transform of the element before that. Column major
	void MakeMatrix(const UiDrawList& list, int transform, float (&result)[16])
	{
		const float scaleX = 2.0f / static_cast<float>(std::max(list.width, 1u));
		const float scaleY = -2.0f / static_cast<float>(std::max(list.height, 1u));

		// depth is flattened, so rotated elements are never clipped by the near and far planes
		const float projection[16] = { scaleX, 0, 0, 0,  0, scaleY, 0, 0,  0, 0, 0, 0,  -1, 1, 0.5f, 1 };

		if (transform < 0)
		{
			std::memcpy(result, projection, sizeof(projection));
			return;
		}

		const float* element = list.transforms[static_cast<size_t>(transform)].values;

		for (int column = 0; column < 4; column++)
			for (int row = 0; row < 4; row++)
			{
				float value = 0.0f;

				for (int i = 0; i < 4; i++)
					value += projection[i * 4 + row] * element[column * 4 + i];

				result[column * 4 + row] = value;
			}
	}
}

UiGraphicsBackend::UiGraphicsBackend(Graphics& graphics)
	:
	m_graphics(graphics)
{
	graphics.GetRenderer().SetUiBackend(this);
}

UiGraphicsBackend::~UiGraphicsBackend()
{
	Graphics& graphics = m_graphics;

	graphics.GetRenderer().SetUiBackend(nullptr);

	// frames in flight may still use all of it
	while (!m_geometries.empty())
		ReleaseGeometry(m_geometries.begin()->first);

	while (!m_textures.empty())
		ReleaseTexture(m_textures.begin()->first);

	FrameResourceDeleter& deleter = *graphics.GetFrameResourceDeleter();

	deleter.DeleteResource(graphics, std::move(m_pages));
	deleter.DeleteResource(graphics, std::move(pRootSignature));

	for (Microsoft::WRL::ComPtr<ID3D12PipelineState>& state : pPipelineStates)
		deleter.DeleteResource(graphics, std::move(state));

	deleter.DeleteResource(graphics, std::move(pStencil));
	deleter.DeleteResource(graphics, std::move(pStencilHeap));
}

UiGraphicsBackend::Geometry UiGraphicsBackend::Allocate(size_t vertexBytes, size_t indexBytes)
{
	const size_t indexOffset = Align(vertexBytes);
	const size_t size = Align(indexOffset + indexBytes);

	std::shared_ptr<Page> page;
	std::map<size_t, size_t>::iterator block;

	for (const std::shared_ptr<Page>& candidate : m_pages)
	{
		block = std::find_if(candidate->freeBlocks.begin(), candidate->freeBlocks.end(), [size](const auto& entry) { return entry.second >= size; });

		if (block != candidate->freeBlocks.end())
		{
			page = candidate;
			break;
		}
	}

	if (!page)
	{
		Graphics& graphics = m_graphics;

		page = std::make_shared<Page>();
		page->size = std::max(pageSize, size);
		page->buffer = std::make_shared<GraphicsBuffer>(graphics, static_cast<unsigned int>(page->size), 1u, GraphicsResource::CPUAccess::write, D3D12_RESOURCE_STATE_GENERIC_READ);
		page->data = static_cast<std::byte*>(page->buffer->Map(graphics));
		page->address = page->buffer->GetResource()->GetGPUVirtualAddress();
		page->freeBlocks[0] = page->size;
		block = page->freeBlocks.begin();
		m_pages.push_back(page);
	}

	const size_t offset = block->first;
	const size_t remaining = block->second - size;

	page->freeBlocks.erase(block);

	if (remaining > 0)
		page->freeBlocks[offset + size] = remaining;

	Geometry geometry;
	geometry.vertices = { page->address + offset, static_cast<UINT>(vertexBytes), sizeof(UiVertex) };
	geometry.indices = { page->address + offset + indexOffset, static_cast<UINT>(indexBytes), DXGI_FORMAT_R32_UINT };

	geometry.block = std::shared_ptr<void>(page->data + offset, [page, offset, size](void*)
		{
			// joined with the free neighbours
			size_t start = offset;
			size_t length = size;

			const auto next = page->freeBlocks.lower_bound(offset);

			if (next != page->freeBlocks.end() && next->first == offset + size)
			{
				length += next->second;
				page->freeBlocks.erase(next);
			}

			const auto after = page->freeBlocks.lower_bound(offset);

			if (after != page->freeBlocks.begin())
			{
				const auto previous = std::prev(after);

				if (previous->first + previous->second == offset)
				{
					start = previous->first;
					length += previous->second;
					page->freeBlocks.erase(previous);
				}
			}

			page->freeBlocks[start] = length;
		});

	return geometry;
}

UiGeometryHandle UiGraphicsBackend::CreateGeometry(std::span<const UiVertex> vertices, std::span<const int> indices)
{
	if (vertices.empty() || indices.empty())
		return 0;

	Geometry geometry = Allocate(vertices.size_bytes(), indices.size_bytes());
	geometry.indexCount = static_cast<unsigned int>(indices.size());

	std::byte* data = static_cast<std::byte*>(geometry.block.get());

	std::memcpy(data, vertices.data(), vertices.size_bytes());
	std::memcpy(data + Align(vertices.size_bytes()), indices.data(), indices.size_bytes());

	m_geometries.emplace(m_nextGeometry, std::move(geometry));

	return m_nextGeometry++;
}

void UiGraphicsBackend::ReleaseGeometry(UiGeometryHandle geometry)
{
	const auto found = m_geometries.find(geometry);

	if (found == m_geometries.end())
		return;

	Graphics& graphics = m_graphics;

	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(found->second.block));
	m_geometries.erase(found);
}

UiTextureHandle UiGraphicsBackend::Add(Image image)
{
	m_textures.emplace(m_nextTexture, std::move(image));

	return m_nextTexture++;
}

UiTextureHandle UiGraphicsBackend::CreateTexture(std::span<const std::byte> pixels, unsigned int width, unsigned int height)
{
	if (width == 0 || height == 0 || pixels.size() < static_cast<size_t>(width) * height * 4)
		return 0;

	Graphics& graphics = m_graphics;

	Image image;
	image.flags = isTextured;
	image.texture = std::make_shared<GraphicsTexture>(graphics, GraphicsTextureDimensions(width, height), DXGI_FORMAT_R8G8B8A8_UNORM,
		GraphicsResource::CPUAccess::notavailable, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_NONE);
	image.upload = image.texture->CreateUploadBuffer(graphics, pixels.data(), width * 4, height, width * 4, 0);

	D3D12_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
	viewDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	viewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	viewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	viewDesc.Texture2D.MipLevels = 1;

	DescriptorHeap& heap = graphics.GetDescriptorHeap();
	heap.RequestMoreSpace();
	heap.Update(graphics);

	image.descriptor = heap.GetNextHandle().offsetInDescriptorFromStart;
	image.descriptorOwner = heap.MakeOwner(image.descriptor);
	heap.CreateShaderResourceView(graphics, image.descriptor, image.texture->GetResource(), &viewDesc);

	const UiTextureHandle handle = Add(std::move(image));
	m_pendingUploads.push_back(handle);

	return handle;
}

UiTextureHandle UiGraphicsBackend::LoadImageFile(const std::string& path, unsigned int& width, unsigned int& height, std::string& error)
{
	Graphics& graphics = m_graphics;

	// the settings which it was imported with aren't known here, the ones which suit an interface come first
	constexpr int flags[] = { TextureFlags::NoCompression | TextureFlags::NoMipMapping, TextureFlags::NoCompression, TextureFlags::NoMipMapping, TextureFlags::None };
	constexpr TextureType types[] = { TextureType::texture_albedo, TextureType::texture_roughness };

	try
	{
		for (const TextureType type : types)
			for (const int flag : flags)
			{
				const AssetLibrary& library = AssetLibrary::GetShared();

				if (!library.GetInfo(library.Find(path, AssetType::Texture, TextureFile::MakeAssetSettings(TextureFormat::MakeSettings(type, flag)))))
					continue;

				std::shared_ptr<Texture> texture = Texture::GetResource(graphics, path.c_str(), type, flag);

				const GraphicsTextureDimensions dimensions = texture->GetTexture()->GetDimensions();
				width = dimensions.width;
				height = dimensions.height;

				graphics.GetDescriptorHeap().Update(graphics);
				static_cast<DescriptorBindable&>(*texture).Initialize(graphics);

				Image image;
				image.flags = isTextured | isStraightAlpha | (Texture::IsSRGBTypeTexture(type) ? isEncodedToSrgb : 0);
				image.descriptor = texture->GetOffsetInDescriptor();
				image.fileTexture = texture;
				image.engineTexture = std::move(texture);

				const UiTextureHandle handle = Add(std::move(image));
				m_pendingUploads.push_back(handle);

				return handle;
			}

		error = "it isn't an imported texture, run the asset importer";
	}
	catch (const std::exception& exception)
	{
		error = exception.what();
	}

	return 0;
}

UiTextureHandle UiGraphicsBackend::CreateEngineTexture(std::shared_ptr<IndexedTexture> texture)
{
	if (!texture)
		return 0;

	Image image;
	image.flags = isTextured | isStraightAlpha;

	// render textures hold the linear scene and their alpha means nothing
	if (dynamic_cast<RenderTexture*>(texture.get()))
		image.flags |= isEncodedToSrgb | isOpaque;
	else if (Texture::IsSRGBTypeTexture(texture->GetTextureType()))
		image.flags |= isEncodedToSrgb;

	if (std::shared_ptr<Texture> file = std::dynamic_pointer_cast<Texture>(texture))
	{
		Graphics& graphics = m_graphics;

		graphics.GetDescriptorHeap().Update(graphics);
		static_cast<DescriptorBindable&>(*file).Initialize(graphics);
		image.fileTexture = std::move(file);
	}

	image.descriptor = texture->GetOffsetInDescriptor();
	image.engineTexture = std::move(texture);

	const UiTextureHandle handle = Add(std::move(image));

	if (m_textures[handle].fileTexture)
		m_pendingUploads.push_back(handle);

	return handle;
}

void UiGraphicsBackend::ReleaseTexture(UiTextureHandle texture)
{
	const auto found = m_textures.find(texture);

	if (found == m_textures.end())
		return;

	Graphics& graphics = m_graphics;
	Image& image = found->second;

	// the texture and with it its slot in the heap
	graphics.GetFrameResourceDeleter()->DeleteResource(graphics,
		std::make_tuple(std::move(image.texture), std::move(image.upload), std::move(image.descriptorOwner), std::move(image.engineTexture), std::move(image.fileTexture)));

	m_textures.erase(found);
}

void UiGraphicsBackend::SetDrawList(const UiDrawList* drawList)
{
	m_drawList = drawList;
}

bool UiGraphicsBackend::HasWork() const
{
	return !m_pendingUploads.empty() || (m_drawList && !m_drawList->commands.empty());
}

void UiGraphicsBackend::RecordUploads(Graphics& graphics, CommandList& commandList)
{
	if (m_pendingUploads.empty())
		return;

	Pipeline& pipeline = graphics.GetRenderer().GetPipeline();

	for (const UiTextureHandle handle : m_pendingUploads)
	{
		const auto found = m_textures.find(handle);

		if (found == m_textures.end())
			continue;

		Image& image = found->second;

		if (image.fileTexture)
			image.fileTexture->InitializeGraphicResources(graphics, pipeline);

		if (image.upload)
			image.texture->CopyUploadBuffer(graphics, pipeline, std::move(image.upload), 0);
	}

	m_pendingUploads.clear();
	commandList.ForgetState(graphics);
}

void UiGraphicsBackend::CreatePipelines(Graphics& graphics)
{
	HRESULT hr;
	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();

	{
		D3D12_DESCRIPTOR_RANGE1 range = {};
		range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		range.NumDescriptors = UINT_MAX; // bindless
		range.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;

		D3D12_ROOT_PARAMETER1 parameters[3] = {};
		parameters[Root_Draw].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[Root_Draw].Constants = { 0, 0, sizeof(DrawConstants) / 4 };
		parameters[Root_Transform].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[Root_Transform].Constants = { 1, 0, 16 };
		parameters[Root_Transform].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		parameters[Root_Textures].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		parameters[Root_Textures].DescriptorTable = { 1, &range };
		parameters[Root_Textures].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_STATIC_SAMPLER_DESC sampler = {};
		sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.MaxLOD = D3D12_FLOAT32_MAX;
		sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc = {};
		desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
		desc.Desc_1_1 = { 3, parameters, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT };

		Microsoft::WRL::ComPtr<ID3DBlob> blob;
		Microsoft::WRL::ComPtr<ID3DBlob> errors;

		THROW_ERROR(D3D12SerializeVersionedRootSignature(&desc, &blob, &errors));
		THROW_ERROR(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&pRootSignature)));
	}

	const CompiledShader vertexShader = ShaderCompiler::Compile(L"VS_Ui.hlsl", ShaderType::VertexShader, {});
	const CompiledShader pixelShader = ShaderCompiler::Compile(L"PS_Ui.hlsl", ShaderType::PixelShader, {});

	const D3D12_INPUT_ELEMENT_DESC layout[] =
	{
		{ "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
	};

	for (int type = 0; type < Pipeline_Count; type++)
	{
		const bool isMaskWrite = type == Pipeline_ClipWrite || type == Pipeline_ClipIncrement;

		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = pRootSignature.Get();
		desc.VS = { vertexShader.bytecode.data(), vertexShader.bytecode.size() };
		desc.PS = { pixelShader.bytecode.data(), pixelShader.bytecode.size() };
		desc.InputLayout = { layout, 3 };
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		desc.SampleMask = UINT_MAX;
		desc.SampleDesc.Count = 1;
		desc.NumRenderTargets = 1;
		desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;

		// premultiplied alpha
		D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
		blend.BlendEnable = TRUE;
		blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
		blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		blend.RenderTargetWriteMask = isMaskWrite ? 0 : D3D12_COLOR_WRITE_ENABLE_ALL;

		if (type != Pipeline_Draw)
		{
			desc.DSVFormat = stencilFormat;
			desc.DepthStencilState.StencilEnable = TRUE;
			desc.DepthStencilState.StencilReadMask = 0xFF;
			desc.DepthStencilState.StencilWriteMask = isMaskWrite ? 0xFF : 0;

			D3D12_DEPTH_STENCILOP_DESC operation = {};
			operation.StencilFailOp = D3D12_STENCIL_OP_KEEP;
			operation.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
			operation.StencilPassOp = type == Pipeline_ClipWrite ? D3D12_STENCIL_OP_REPLACE
				: (type == Pipeline_ClipIncrement ? D3D12_STENCIL_OP_INCR_SAT : D3D12_STENCIL_OP_KEEP);
			operation.StencilFunc = isMaskWrite ? D3D12_COMPARISON_FUNC_ALWAYS : D3D12_COMPARISON_FUNC_EQUAL;

			desc.DepthStencilState.FrontFace = operation;
			desc.DepthStencilState.BackFace = operation;
		}

		THROW_ERROR(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pPipelineStates[type])));
	}
}

void UiGraphicsBackend::CreateStencil(Graphics& graphics, unsigned int width, unsigned int height)
{
	HRESULT hr;
	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();

	if (pStencil)
		graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(pStencil));

	if (pStencilHeap)
		graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(pStencilHeap));

	D3D12_HEAP_PROPERTIES heapProperties = {};
	heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = stencilFormat;
	desc.SampleDesc.Count = 1;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;

	D3D12_CLEAR_VALUE clearValue = {};
	clearValue.Format = stencilFormat;

	THROW_ERROR(device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_DEPTH_WRITE, &clearValue, IID_PPV_ARGS(&pStencil)));

	D3D12_DESCRIPTOR_HEAP_DESC descriptorDesc = {};
	descriptorDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
	descriptorDesc.NumDescriptors = 1;

	THROW_ERROR(device->CreateDescriptorHeap(&descriptorDesc, IID_PPV_ARGS(&pStencilHeap)));

	device->CreateDepthStencilView(pStencil.Get(), nullptr, pStencilHeap->GetCPUDescriptorHandleForHeapStart());

	m_stencilWidth = width;
	m_stencilHeight = height;
}

void UiGraphicsBackend::Record(Graphics& graphics, CommandList& commandList, D3D12_CPU_DESCRIPTOR_HANDLE target)
{
	RecordUploads(graphics, commandList);

	if (!m_drawList || m_drawList->commands.empty())
		return;

	const UiDrawList& list = *m_drawList;
	const unsigned int width = graphics.GetWidth();
	const unsigned int height = graphics.GetHeight();

	if (!pRootSignature)
		CreatePipelines(graphics);

	bool usesMask = false;

	// render textures have to be readable, before anything is drawn
	for (const UiDrawCommand& command : list.commands)
	{
		usesMask |= command.type != UiDrawType::Draw || command.hasClip;

		if (command.texture == 0)
			continue;

		const auto image = m_textures.find(command.texture);

		if (image != m_textures.end())
			if (RenderTexture* renderTexture = dynamic_cast<RenderTexture*>(image->second.engineTexture.get()))
				commandList.SetResourceState(graphics, renderTexture->GetTexture(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}

	if (usesMask && (!pStencil || m_stencilWidth != width || m_stencilHeight != height))
		CreateStencil(graphics, width, height);

	commandList.ForgetState(graphics);

	ID3D12GraphicsCommandList* native = commandList.Get();

	D3D12_CPU_DESCRIPTOR_HANDLE stencil = {};

	if (usesMask)
		stencil = pStencilHeap->GetCPUDescriptorHandleForHeapStart();

	native->OMSetRenderTargets(1, &target, FALSE, usesMask ? &stencil : nullptr);
	native->SetGraphicsRootSignature(pRootSignature.Get());
	native->SetGraphicsRootDescriptorTable(Root_Textures, graphics.GetDescriptorHeap().GetHandle(0).descriptorHeapGpuHandle);
	native->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	// the projection is from the layout to the viewport, which scales and places it
	const bool hasArea = list.area.right > list.area.left && list.area.bottom > list.area.top;
	const UiRect area = hasArea ? list.area : UiRect{ 0, 0, static_cast<int>(width), static_cast<int>(height) };
	const float scaleX = hasArea ? static_cast<float>(area.right - area.left) / static_cast<float>(std::max(list.width, 1u)) : 1.0f;
	const float scaleY = hasArea ? static_cast<float>(area.bottom - area.top) / static_cast<float>(std::max(list.height, 1u)) : 1.0f;

	const D3D12_VIEWPORT viewport = { static_cast<float>(area.left), static_cast<float>(area.top),
		static_cast<float>(area.right - area.left), static_cast<float>(area.bottom - area.top), 0.0f, 1.0f };
	native->RSSetViewports(1, &viewport);

	// nothing is drawn outside of the area
	const D3D12_RECT full = { std::max<LONG>(area.left, 0), std::max<LONG>(area.top, 0),
		std::min<LONG>(area.right, static_cast<LONG>(width)), std::min<LONG>(area.bottom, static_cast<LONG>(height)) };

	// what is set, so that it is set only when it changes
	int currentPipeline = -1;
	int currentTransform = -2;
	int currentReference = -1;
	D3D12_RECT currentScissor = { -1, -1, -1, -1 };

	for (const UiDrawCommand& command : list.commands)
	{
		const auto geometry = m_geometries.find(command.geometry);

		D3D12_RECT scissor = full;

		if (command.hasScissor)
		{
			const auto toX = [&](int x) { return hasArea ? static_cast<LONG>(std::lround(area.left + x * scaleX)) : static_cast<LONG>(x); };
			const auto toY = [&](int y) { return hasArea ? static_cast<LONG>(std::lround(area.top + y * scaleY)) : static_cast<LONG>(y); };

			scissor.left = std::clamp(toX(command.scissor.left), full.left, std::max(full.left, full.right));
			scissor.top = std::clamp(toY(command.scissor.top), full.top, std::max(full.top, full.bottom));
			scissor.right = std::clamp(toX(command.scissor.right), scissor.left, std::max(scissor.left, full.right));
			scissor.bottom = std::clamp(toY(command.scissor.bottom), scissor.top, std::max(scissor.top, full.bottom));
		}

		int pipeline = command.hasClip ? Pipeline_DrawClipped : Pipeline_Draw;

		if (command.type != UiDrawType::Draw)
		{
			pipeline = command.type == UiDrawType::ClipIntersect ? Pipeline_ClipIncrement : Pipeline_ClipWrite;

			// an intersection keeps what is there
			if (command.type != UiDrawType::ClipIntersect)
				native->ClearDepthStencilView(stencil, D3D12_CLEAR_FLAG_STENCIL, 0.0f, 0, 0, nullptr);
		}

		if (geometry == m_geometries.end())
			continue;

		DrawConstants constants = { command.x, command.y, 0, 0 };

		if (command.texture != 0)
		{
			const auto image = m_textures.find(command.texture);

			if (image != m_textures.end())
			{
				constants.texture = image->second.descriptor;
				constants.flags = image->second.flags;
			}
		}

		if (pipeline != currentPipeline)
		{
			native->SetPipelineState(pPipelineStates[pipeline].Get());
			currentPipeline = pipeline;
		}

		// the mask is written with 1 and read with the reference of the draw
		const int reference = command.type == UiDrawType::Draw ? command.clipReference : 1;

		if (reference != currentReference)
		{
			native->OMSetStencilRef(static_cast<UINT>(reference));
			currentReference = reference;
		}

		if (command.transform != currentTransform)
		{
			float matrix[16];
			MakeMatrix(list, command.transform, matrix);
			native->SetGraphicsRoot32BitConstants(Root_Transform, 16, matrix, 0);
			currentTransform = command.transform;
		}

		if (std::memcmp(&scissor, &currentScissor, sizeof(scissor)) != 0)
		{
			native->RSSetScissorRects(1, &scissor);
			currentScissor = scissor;
		}

		native->SetGraphicsRoot32BitConstants(Root_Draw, sizeof(DrawConstants) / 4, &constants, 0);
		native->IASetVertexBuffers(0, 1, &geometry->second.vertices);
		native->IASetIndexBuffer(&geometry->second.indices);
		native->DrawIndexedInstanced(geometry->second.indexCount, 1, 0, 0, 0);
	}

	commandList.ForgetState(graphics);
}
