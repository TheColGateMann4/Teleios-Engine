#include "RenderTexture.h"

#include "Graphics/Core/Graphics.h"
#include "Macros/ErrorMacros.h"

RenderTexture::RenderTexture(Graphics& graphics, unsigned int width, unsigned int height)
	:
	m_pDescriptorHeap(&graphics.GetDescriptorHeap()),
	m_width(width),
	m_height(height)
{
	THROW_INTERNAL_ERROR_IF("Tried to create an empty render texture", width == 0 || height == 0);

	const DXGI_FORMAT format = graphics.GetBackBuffer()->GetFormat();
	static constexpr DirectX::XMFLOAT4 clearValue = { 0.0f, 0.0f, 0.0f, 1.0f };

	m_texture = std::make_unique<GraphicsTexture>(graphics, GraphicsTextureDimensions(width, height), format, RenderTargetClearValue(clearValue), GraphicsResource::CPUAccess::notavailable, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);

	D3D12_SHADER_RESOURCE_VIEW_DESC shaderResourceViewDesc = {};
	shaderResourceViewDesc.Format = format;
	shaderResourceViewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	shaderResourceViewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	shaderResourceViewDesc.Texture2D.MipLevels = 1;

	// materials read the index while they are initialized, so it is taken at once
	m_pDescriptorHeap->RequestMoreSpace();
	m_descriptorIndex = m_pDescriptorHeap->GetNextHandle().offsetInDescriptorFromStart;
	m_pDescriptorHeap->CreateShaderResourceView(graphics, m_descriptorIndex, m_texture->GetResource(), &shaderResourceViewDesc);
}

RenderTexture::~RenderTexture()
{
	// the render graph releases textures through FrameResourceDeleter, so the GPU no longer reads the slot
	m_pDescriptorHeap->Free(m_descriptorIndex);
}

std::shared_ptr<RenderTexture> RenderTexture::Create(Graphics& graphics, unsigned int width, unsigned int height)
{
	std::shared_ptr<RenderTexture> texture = std::make_shared<RenderTexture>(graphics, width, height);

	graphics.GetRenderer().AddRenderTexture(texture);

	return texture;
}

BindableType RenderTexture::GetBindableType() const
{
	return BindableType::bindable_renderTexture;
}

UINT RenderTexture::GetOffsetInDescriptor() const
{
	return m_descriptorIndex;
}

TextureType RenderTexture::GetTextureType() const
{
	return TextureType::texture_albedo;
}

GraphicsTexture* RenderTexture::GetTexture()
{
	return m_texture.get();
}

unsigned int RenderTexture::GetWidth() const
{
	return m_width;
}

unsigned int RenderTexture::GetHeight() const
{
	return m_height;
}

float RenderTexture::GetAspectRatio() const
{
	return static_cast<float>(m_width) / static_cast<float>(m_height);
}
