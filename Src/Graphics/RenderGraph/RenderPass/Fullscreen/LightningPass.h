#pragma once
#include "FullscreenPass.h"

struct CameraComponent;

class LightningPass : public FullscreenPass
{
public:
	LightningPass(Graphics& graphics);

public:
	virtual void Initialize(Graphics& graphics, Scene& scene) override;
	virtual void InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void PreDraw(Graphics& graphics, CommandList* commandList) override;
	virtual void PostDraw(Graphics& graphics, CommandList* commandList) override;


public:
	// of AmbientOcclusionPass, has to be set before Initialize. Without it the ambient light arrives everywhere
	void SetAmbientOcclusion(std::shared_ptr<ShaderResourceView> ambientOcclusion);

	// the camera whose picture is drawn, Update takes the active one. Records a copy, so outside of render passes
	void SetView(Graphics& graphics, const CameraComponent& camera);

private:
	CachedConstantBuffer* m_pInverseMatriesBuffer = nullptr;
	ShaderResourceViewMultiResource* rt0 = nullptr;
	ShaderResourceViewMultiResource* rt1 = nullptr;
	ShaderResourceViewMultiResource* rt2 = nullptr;
	ShaderResourceViewMultiResource* ds = nullptr;
	ShaderResourceView* pointShadows = nullptr;
	ShaderResourceView* cascadeShadows = nullptr;
	ShaderResourceView* spotShadows = nullptr;
	std::shared_ptr<ShaderResourceView> m_ambientOcclusion;
};