#include "Upscaler.h"
#include "UpscalingMath.h"

std::unique_ptr<Upscaler> Upscaler::Create(Graphics& graphics, UpscalerType type, UpscalerSupport& support)
{
	support = UpscalerSupport::Supported;

	switch (type)
	{
		case UpscalerType::DLSS:
		{
			support = UpscalerSupport::MissingRuntime; // not implemented yet
			return nullptr;
		}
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
