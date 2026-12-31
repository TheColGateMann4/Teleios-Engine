#pragma once
#include "Upscaler.h"

#include <array>

// applies UpscalerSettings: creates the upscaler, sizes the scene and sets the TemporalState of each frame.
// Failures of an upscaler end in drawing without it, with a message in GetStatusText
class UpscalingSystem
{
public:
	UpscalingSystem() = default;
	UpscalingSystem(const UpscalingSystem&) = delete;

public:
	// applied by the next Update
	void SetSettings(const UpscalerSettings& settings);
	const UpscalerSettings& GetSettings() const;

public: // of the frame, between frames
	// instead of Graphics::Resize, so that the targets of the scene are only created once
	void Resize(Graphics& graphics, unsigned int width, unsigned int height);

	// before the frame and the scene are updated. deltaTime in seconds
	void Update(Graphics& graphics, float deltaTime);

	// records the upscaling, called by UpscalePass
	void Evaluate(Graphics& graphics, CommandList* commandList, UpscalerInputs inputs);

	// releases the upscaler, the GPU has to be idle
	void Shutdown();

public:
	// the first call for a type creates its upscaler, which can take 100 ms or more
	UpscalerSupport GetSupport(Graphics& graphics, UpscalerType type);

	// null while the scene is drawn without an upscaler
	Upscaler* GetActiveUpscaler() const;
	// of the active upscaler, null without one
	const UpscalerConfiguration* GetConfiguration() const;
	std::optional<UpscalerQuality> GetActiveQuality() const;

	// sizes of the active upscaler at the size of the output
	std::optional<UpscalerResolution> GetResolution(UpscalerQuality quality);

	// why the settings aren't in use, empty otherwise
	const std::string& GetStatusText() const;

private:
	void Apply(Graphics& graphics, DirectX::XMUINT2 outputSize, bool resizeWindow);
	std::optional<UpscalerConfiguration> Prepare(Graphics& graphics, DirectX::XMUINT2 outputSize);
	void Fail(const std::string& message);
	void UpdateTemporalState(Graphics& graphics);

private:
	UpscalerSettings m_settings;
	UpscalerSettings m_appliedSettings;
	DirectX::XMUINT2 m_appliedSize = {};

	std::unique_ptr<Upscaler> m_upscaler;
	std::optional<UpscalerConfiguration> m_configuration; // only while the scene is upscaled
	std::array<std::optional<UpscalerSupport>, static_cast<size_t>(UpscalerType::Count)> m_support;

	std::string m_statusText;
	unsigned int m_frameIndex = 0;
	float m_frameTime = 0.0f; // milliseconds
	bool m_failed = false;
};
