#pragma once
#include "UpscalerSettings.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

class Graphics;
class CommandList;
class GraphicsTexture;

struct UpscalerConfiguration
{
	DirectX::XMUINT2 outputSize;
	DirectX::XMUINT2 renderSize; // inside the range of GetResolution
	UpscalerQuality quality; // never Auto
	UpscalerSettings settings; // mip bias and jitter settings can be older than those in use
};

// of one frame. Textures are those of the whole size, without offsets
struct UpscalerInputs
{
	// at the render size
	GraphicsTexture* color = nullptr; // linear HDR, before exposure and tone mapping
	GraphicsTexture* depth = nullptr; // D24S8, 0 near, 1 far
	GraphicsTexture* velocity = nullptr; // R16G16_FLOAT in UV (x right, y down): position in the last frame minus that in this one, without jitter

	GraphicsTexture* exposure = nullptr; // 1x1 R32_FLOAT which multiplies the color, null with UpscalerExposure::Automatic
	GraphicsTexture* output = nullptr; // at the output size

	// what was added to the projection, in render pixels, x right, y down, -0.5 to 0.5.
	// So pixel (x, y) has the color of the point (x + 0.5 - jitter.x, y + 0.5 - jitter.y) of the unjittered picture
	DirectX::XMFLOAT2 jitter = {};

	float exposureScale = 1.0f; // multiplies the value of the exposure texture
	float frameTime = 0.0f; // milliseconds since the last frame
	bool resetHistory = false; // the frames before don't belong to this one
};

struct UpscalerStatistics
{
	std::uint64_t gpuMemory = 0; // bytes, 0 if unknown
};

// implementations are in a folder of their own, only Create may include them
class Upscaler
{
public:
	virtual ~Upscaler() = default;

	// null without an upscaler for the type, support and details then tell why
	static std::unique_ptr<Upscaler> Create(Graphics& graphics, UpscalerType type, UpscalerSupport& support, std::string& details);

public:
	virtual UpscalerType GetType() const = 0;
	virtual std::string GetVersion() const = 0;

	// sizes for a quality (never Auto). Empty if the upscaler doesn't offer it for this output
	virtual std::optional<UpscalerResolution> GetResolution(DirectX::XMUINT2 outputSize, UpscalerQuality quality) = 0;

	// takes effect with the next Evaluate. The GPU is idle
	virtual void Configure(Graphics& graphics, const UpscalerConfiguration& configuration) = 0;

	// records the upscaling. Inputs are readable by compute shaders, the output is an unordered access target.
	// May change every state of the command list, the caller restores its own
	virtual void Evaluate(Graphics& graphics, CommandList* commandList, const UpscalerInputs& inputs) = 0;

	virtual unsigned int GetJitterPhaseCount(DirectX::XMUINT2 renderSize, DirectX::XMUINT2 outputSize, unsigned int basePhaseCount) const;

	// automatic mip bias, without the offset of the settings
	virtual float GetMipBias(DirectX::XMUINT2 renderSize, DirectX::XMUINT2 outputSize) const;

	virtual UpscalerStatistics GetStatistics() = 0;
};
