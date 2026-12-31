#include "Upscaler.h"
#include "UpscalingMath.h"
#include "DLSS/DlssUpscaler.h"

std::unique_ptr<Upscaler> Upscaler::Create(Graphics& graphics, UpscalerType type, UpscalerSupport& support, std::string& details)
{
	support = UpscalerSupport::Supported;
	details.clear();

	switch (type)
	{
		case UpscalerType::DLSS:
			return DlssUpscaler::Create(graphics, support, details);
		case UpscalerType::None:
		case UpscalerType::Count:
		default:
			return nullptr;
	}
}

unsigned int Upscaler::GetJitterPhaseCount(DirectX::XMUINT2 renderSize, DirectX::XMUINT2 outputSize, unsigned int basePhaseCount) const
{
	return UpscalingMath::GetJitterPhaseCount(renderSize.x, outputSize.x, basePhaseCount);
}

float Upscaler::GetMipBias(DirectX::XMUINT2 renderSize, DirectX::XMUINT2 outputSize) const
{
	return UpscalingMath::GetAutomaticMipBias(renderSize.x, outputSize.x);
}
