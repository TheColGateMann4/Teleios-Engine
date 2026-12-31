#include "Gamepad.h"
#include "Input.h"
#include "System/XInput/XInputBackend.h"
#include "Macros/ErrorMacros.h"

std::unique_ptr<GamepadBackend> GamepadBackend::Create()
{
	return std::make_unique<XInputBackend>();
}

GamepadPoller::GamepadPoller(std::unique_ptr<GamepadBackend> backend)
	:
	m_backend(std::move(backend))
{
	THROW_INTERNAL_ERROR_IF("Gamepad poller needs a backend", !m_backend);
}

GamepadPoller::~GamepadPoller()
{
	for (unsigned int index = 0; index < maxGamepads; index++)
		if (m_pads[index].low != 0.0f || m_pads[index].high != 0.0f)
			m_backend->SetVibration(index, 0.0f, 0.0f);
}

void GamepadPoller::Poll(Input& input, bool isFocused, std::chrono::steady_clock::time_point time)
{
	for (unsigned int index = 0; index < maxGamepads; index++)
	{
		Pad& pad = m_pads[index];
		GamepadReading reading = {};

		// asking for a missing pad is slow, so it happens only once a second
		if (pad.isConnected || time >= pad.nextRead)
		{
			const bool wasAsked = pad.nextRead != std::chrono::steady_clock::time_point{};

			reading = m_backend->Read(index);
			pad.isConnected = reading.isConnected;

			if (!pad.isConnected)
			{
				// spreads the missing pads over different frames
				const auto offset = wasAsked ? std::chrono::milliseconds(0) : std::chrono::milliseconds(250 * index);

				pad.nextRead = time + std::chrono::seconds(1) + offset;

				pad.low = 0.0f;
				pad.high = 0.0f;
			}
		}

		if (!isFocused)
		{
			reading = {};
			reading.isConnected = pad.isConnected;
		}

		input.SetGamepadReading(index, reading);

		if (!pad.isConnected)
			continue;

		const float low = isFocused ? input.GetGamepadVibrationLow(index) : 0.0f;
		const float high = isFocused ? input.GetGamepadVibrationHigh(index) : 0.0f;

		if (low != pad.low || high != pad.high)
		{
			m_backend->SetVibration(index, low, high);
			pad.low = low;
			pad.high = high;
		}
	}
}
