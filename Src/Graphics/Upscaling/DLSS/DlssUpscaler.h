#pragma once
#include "Graphics/Upscaling/Upscaler.h"
#include "Includes/WRLNoWarnings.h"

struct NVSDK_NGX_Parameter;
struct NVSDK_NGX_Handle;

// DLSS Super Resolution and DLAA through NGX. NGX is one per process, so only one of these may exist
class DlssUpscaler : public Upscaler
{
public:
	// null if this machine can't use DLSS, support and details then tell why. Doesn't throw for that
	static std::unique_ptr<DlssUpscaler> Create(Graphics& graphics, UpscalerSupport& support, std::string& details);

	// the GPU has to be idle
	virtual ~DlssUpscaler() override;
	DlssUpscaler(const DlssUpscaler&) = delete;

public:
	virtual UpscalerType GetType() const override;
	virtual std::string GetVersion() const override;

	virtual std::optional<UpscalerResolution> GetResolution(DirectX::XMUINT2 outputSize, UpscalerQuality quality) override;

	virtual void Configure(Graphics& graphics, const UpscalerConfiguration& configuration) override;

	virtual void Evaluate(Graphics& graphics, CommandList* commandList, const UpscalerInputs& inputs) override;

	virtual UpscalerStatistics GetStatistics() override;

private:
	DlssUpscaler() = default;

	UpscalerSupport Initialize(Graphics& graphics, std::string& details);
	void CreateFeature(CommandList* commandList);
	void ReleaseFeature();

private:
	Microsoft::WRL::ComPtr<ID3D12Device> pDevice; // only set while NGX is initialized for it
	NVSDK_NGX_Parameter* m_pParameters = nullptr;
	NVSDK_NGX_Handle* m_pFeature = nullptr; // created by the first Evaluate after Configure
	UpscalerConfiguration m_configuration = {};
	DirectX::XMUINT2 m_createSize = {};
	std::string m_version;
};
