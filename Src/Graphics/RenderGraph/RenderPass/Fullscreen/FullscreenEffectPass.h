#pragma once
#include "FullscreenPass.h"

#include <optional>

class CachedConstantBuffer;
class ScaledRenderTarget;
class ShaderResourceView;

// how the output of the pixel shader is put over the target. The alpha of the target is kept
enum class EffectBlending
{
	Opaque, // replaces the color
	Alpha, // by the alpha of the output
	Additive,
	Multiply
};

// what an effect reads and does, see Effect.hlsli for the registers
struct FullscreenEffectDescription
{
	// pixel shader file in the shader folder without ".hlsl", its entry point is PSMain
	std::wstring shader;
	// of the Performance window, the name of the shader if empty
	std::string name;
	// at b0, without one the effect has no constants of its own
	std::optional<DynamicConstantBuffer::Layout> constants;

	bool readsSceneColor = false; // a copy of what the target holds before the effect, t0
	bool readsDepth = false; // t1
	bool readsNormals = false; // t2
	bool readsAlbedo = false; // t3
	bool readsMaterial = false; // t4

	EffectBlending blending = EffectBlending::Opaque;
};

// a pixel shader over the whole target of its stage, added with Renderer::AddPass. The camera and the size
// of the target are at b1. At AfterGBuffer the target is the albedo of the G-buffer
class FullscreenEffectPass : public FullscreenPass
{
public:
	FullscreenEffectPass(Graphics& graphics, FullscreenEffectDescription description);
	virtual ~FullscreenEffectPass() = default;

	virtual void Initialize(Graphics& graphics, Scene& scene) override;
	virtual void InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;
	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;
	virtual void OnResize(Graphics& graphics) override;
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

	virtual bool IsActive(const Graphics& graphics) const override;
	virtual std::string GetName() const override;
	virtual void ValidateStage(RenderStage stage) const override;

public:
	// the values of the constants. Changes up to the update of the scene are used by the frame. Only with a layout
	DynamicConstantBuffer::Data& GetConstants();

	// a disabled effect costs nothing
	void SetEnabled(bool enabled);
	bool IsEnabled() const;

private:
	// of a constant buffer, if they changed. Records a copy
	static void Upload(Graphics& graphics, CachedConstantBuffer& buffer, std::vector<char>& uploaded);

private:
	std::string m_name;
	std::shared_ptr<Shader> m_pixelShader;
	std::shared_ptr<CachedConstantBuffer> m_constants;
	std::shared_ptr<CachedConstantBuffer> m_camera;
	std::vector<char> m_uploadedConstants;
	std::vector<char> m_uploadedCamera;

	std::shared_ptr<ScaledRenderTarget> m_sceneCopy; // only if the effect reads it
	std::shared_ptr<ShaderResourceView> m_sceneCopyView;
	std::shared_ptr<void> m_sceneCopyDescriptor; // frees the slot of the view

	bool m_readsSceneColor;
	bool m_readsDepth;
	bool m_readsNormals;
	bool m_readsAlbedo;
	bool m_readsMaterial;
	EffectBlending m_blending;
	bool m_enabled = true;
};
