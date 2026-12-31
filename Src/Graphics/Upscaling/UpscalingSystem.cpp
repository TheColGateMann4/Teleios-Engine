#include "UpscalingSystem.h"
#include "UpscalingMath.h"
#include "Graphics/Core/Graphics.h"
#include "Error/ErrorHandler.h"

#include <exception>

namespace
{
	// the smallest output upscalers take
	constexpr DirectX::XMUINT2 minimalOutputSize = { 64, 32 };

	// returns the message if the function throws
	std::string Try(const auto& function)
	{
		try
		{
			function();
		}
		catch (const ErrorHandler::Exception& exception)
		{
			return exception.what();
		}
		catch (const std::exception& exception)
		{
			return exception.what();
		}

		return {};
	}
}

void UpscalingSystem::SetSettings(const UpscalerSettings& settings)
{
	m_settings = settings;
}

const UpscalerSettings& UpscalingSystem::GetSettings() const
{
	return m_settings;
}

void UpscalingSystem::Resize(Graphics& graphics, unsigned int width, unsigned int height)
{
	Apply(graphics, { width, height }, true);
}

void UpscalingSystem::Update(Graphics& graphics, float deltaTime)
{
	m_frameTime = deltaTime * 1000.0f;

	const DirectX::XMUINT2 outputSize = { graphics.GetWidth(), graphics.GetHeight() };

	if (outputSize.x != m_appliedSize.x || outputSize.y != m_appliedSize.y || NeedsConfiguration(m_appliedSettings, m_settings))
		Apply(graphics, outputSize, false);
	else if (m_failed)
	{
		// the upscaler failed while it recorded the last frame. It stays off until the settings or the size change
		graphics.SetSceneSize(outputSize.x, outputSize.y, false); // waits for the GPU
		graphics.WaitForGPU();

		m_upscaler.reset();
		m_configuration.reset();
		m_failed = false;
	}

	m_appliedSettings = m_settings;

	UpdateTemporalState(graphics);
}

void UpscalingSystem::Evaluate(Graphics& graphics, CommandList* commandList, UpscalerInputs inputs)
{
	if (!m_configuration || m_failed)
		return;

	inputs.frameTime = m_frameTime;

	const std::string error = Try([&]() { m_upscaler->Evaluate(graphics, commandList, inputs); });

	if (!error.empty())
		Fail(error);
}

void UpscalingSystem::Shutdown()
{
	m_configuration.reset();
	m_upscaler.reset();
}

UpscalerSupport UpscalingSystem::GetSupport(Graphics& graphics, UpscalerType type)
{
	if (type == UpscalerType::None || (m_upscaler && m_upscaler->GetType() == type))
		return UpscalerSupport::Supported;

	std::optional<UpscalerSupport>& cached = m_support.at(static_cast<size_t>(type));

	if (!cached)
	{
		UpscalerSupport support = UpscalerSupport::Failed;

		std::string details;
		const std::string error = Try([&]() { Upscaler::Create(graphics, type, support, details); });

		cached = error.empty() ? support : UpscalerSupport::Failed;
	}

	return *cached;
}

Upscaler* UpscalingSystem::GetActiveUpscaler() const
{
	return m_configuration ? m_upscaler.get() : nullptr;
}

const UpscalerConfiguration* UpscalingSystem::GetConfiguration() const
{
	return m_configuration ? &*m_configuration : nullptr;
}

std::optional<UpscalerQuality> UpscalingSystem::GetActiveQuality() const
{
	if (!m_configuration)
		return std::nullopt;

	return m_configuration->quality;
}

std::optional<UpscalerResolution> UpscalingSystem::GetResolution(UpscalerQuality quality)
{
	std::optional<UpscalerResolution> resolution;

	if (m_upscaler && !m_failed && m_appliedSize.x >= minimalOutputSize.x && m_appliedSize.y >= minimalOutputSize.y)
	{
		const std::string error = Try([&]() { resolution = m_upscaler->GetResolution(m_appliedSize, UpscalingMath::ResolveQuality(quality, m_appliedSize.y)); });

		if (!error.empty())
			return std::nullopt;
	}

	return resolution;
}

const std::string& UpscalingSystem::GetStatusText() const
{
	return m_statusText;
}

void UpscalingSystem::Apply(Graphics& graphics, DirectX::XMUINT2 outputSize, bool resizeWindow)
{
	m_appliedSettings = m_settings;
	m_appliedSize = outputSize;
	m_statusText.clear();
	m_failed = false;
	m_frameIndex = 0;
	m_configuration.reset();

	const std::optional<UpscalerConfiguration> configuration = Prepare(graphics, outputSize);

	if (resizeWindow)
		graphics.Resize(outputSize.x, outputSize.y, configuration ? std::optional(configuration->renderSize) : std::nullopt);
	else if (configuration)
		graphics.SetSceneSize(configuration->renderSize.x, configuration->renderSize.y, true);
	else
		graphics.SetSceneSize(outputSize.x, outputSize.y, false);

	if (!configuration)
		return;

	graphics.WaitForGPU(); // the size may have stayed the same

	const std::string error = Try([&]() { m_upscaler->Configure(graphics, *configuration); });

	if (!error.empty())
	{
		Fail(error);
		m_failed = false; // nothing was recorded, so it is handled here

		graphics.SetSceneSize(outputSize.x, outputSize.y, false);
		graphics.WaitForGPU();
		m_upscaler.reset();

		return;
	}

	m_configuration = configuration;
	graphics.GetTemporalState().resetRequested = true;
}

std::optional<UpscalerConfiguration> UpscalingSystem::Prepare(Graphics& graphics, DirectX::XMUINT2 outputSize)
{
	if (m_upscaler && m_upscaler->GetType() != m_settings.type)
	{
		graphics.WaitForGPU();
		m_upscaler.reset();
	}

	if (m_settings.type == UpscalerType::None)
		return std::nullopt;

	const std::string name = GetName(m_settings.type);

	if (outputSize.x < minimalOutputSize.x || outputSize.y < minimalOutputSize.y)
	{
		m_statusText = name + ": the window is too small";
		return std::nullopt;
	}

	std::optional<UpscalerConfiguration> configuration;

	const std::string error = Try([&]()
		{
			if (!m_upscaler)
			{
				UpscalerSupport support = UpscalerSupport::Failed;
				std::string details;
				m_upscaler = Upscaler::Create(graphics, m_settings.type, support, details);
				m_support.at(static_cast<size_t>(m_settings.type)) = support;

				if (!m_upscaler)
				{
					m_statusText = name + " can't be used: " + GetName(support);

					if (!details.empty())
						m_statusText += ", " + details;
					return;
				}
			}

			const UpscalerQuality quality = UpscalingMath::ResolveQuality(m_settings.quality, outputSize.y);
			const std::optional<UpscalerResolution> resolution = m_upscaler->GetResolution(outputSize, quality);

			if (!resolution)
			{
				m_statusText = name + " doesn't offer " + GetName(quality) + " for this output";
				return;
			}

			configuration = UpscalerConfiguration{ outputSize, UpscalingMath::GetRenderSize(outputSize, *resolution, m_settings.renderScale), quality, m_settings };
		});

	if (!error.empty())
	{
		Fail(error);
		m_failed = false;
		m_upscaler.reset();

		return std::nullopt;
	}

	return configuration;
}

void UpscalingSystem::Fail(const std::string& message)
{
	m_statusText = std::string(GetName(m_settings.type)) + " failed: " + message;
	m_failed = true;
}

void UpscalingSystem::UpdateTemporalState(Graphics& graphics)
{
	TemporalState& temporalState = graphics.GetTemporalState();

	if (!m_configuration)
	{
		temporalState.jitter = {};
		temporalState.mipBias = 0.0f;
		return;
	}

	const DirectX::XMUINT2 renderSize = m_configuration->renderSize;
	const DirectX::XMUINT2 outputSize = m_configuration->outputSize;

	const unsigned int phaseCount = m_settings.jitterPhases > 0 ? m_settings.jitterPhases
		: m_upscaler->GetJitterPhaseCount(renderSize, outputSize, m_settings.basePhaseCount);

	temporalState.jitter = UpscalingMath::GetJitter(m_frameIndex++, phaseCount);
	temporalState.mipBias = UpscalingMath::GetMipBias(m_upscaler->GetMipBias(renderSize, outputSize), m_settings.mipBiasOffset, m_settings.applyMipBias);
}
