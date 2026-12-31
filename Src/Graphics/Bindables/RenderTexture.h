#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Bindable.h"
#include "Texture.h"
#include "Graphics/Resources/GraphicsTexture.h"

class Graphics;
class DescriptorHeap;

// colour texture which a camera draws into and materials sample, in the format of the scene target:
// it holds the scene as it is, without exposure and tone mapping.
// Black until a camera has drawn into it. All render textures which exist at a time have one size
class RenderTexture : public Bindable, public IndexedTexture
{
public:
	// use Create, only textures it returns can be drawn into
	RenderTexture(Graphics& graphics, unsigned int width, unsigned int height);
	RenderTexture(const RenderTexture&) = delete;
	virtual ~RenderTexture();

public:
	static std::shared_ptr<RenderTexture> Create(Graphics& graphics, unsigned int width, unsigned int height);

public:
	virtual BindableType GetBindableType() const override;

	virtual UINT GetOffsetInDescriptor() const override;
	virtual TextureType GetTextureType() const override;

	GraphicsTexture* GetTexture();

	unsigned int GetWidth() const;
	unsigned int GetHeight() const;
	float GetAspectRatio() const;

private:
	DescriptorHeap* m_pDescriptorHeap = nullptr;
	std::unique_ptr<GraphicsTexture> m_texture;
	unsigned int m_descriptorIndex = 0;
	unsigned int m_width;
	unsigned int m_height;
};
