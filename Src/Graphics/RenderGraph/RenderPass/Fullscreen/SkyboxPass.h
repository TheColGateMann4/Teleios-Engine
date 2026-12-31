#pragma once
#include "FullscreenPass.h"
#include "Graphics/Bindables/Texture.h"

class CachedConstantBuffer;

struct CameraComponent;

class SkyboxPass : public FullscreenPass
{
public:
	SkyboxPass(Graphics& graphics);
	virtual ~SkyboxPass() = default;

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	virtual void InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

public:
	// the camera whose picture is drawn, Update takes the active one. Records a copy, so outside of render passes
	void SetView(Graphics& graphics, const CameraComponent& camera);

private:
	std::shared_ptr<Texture> m_skyboxTexture;
	RootSignatureConstants* m_pSkyboxTextureIndexConstants = nullptr;
	CachedConstantBuffer* m_pInverseMatriesBuffer = nullptr;
};