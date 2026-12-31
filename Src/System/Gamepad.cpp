#include "Gamepad.h"
#include "Input.h"
#include "System/DualSense/DualSenseBackend.h"
#include "System/XInput/XInputBackend.h"
#include "Macros/ErrorMacros.h"

namespace
{
	class CompositeGamepadBackend : public GamepadBackend
	{
	public:
		CompositeGamepadBackend()
			:
			m_xInput(std::make_unique<XInputBackend>()),
			m_dualSense(std::make_unique<DualSenseBackend>())
		{
		}

		virtual GamepadReading Read(unsigned int index) override
		{
			if (index >= maxGamepads)
				return {};

			Slot& slot = m_slots[index];

			if (slot.source != Source::None)
			{
				GamepadBackend& backend = slot.source == Source::XInput ? *m_xInput : *m_dualSense;
				const GamepadReading reading = backend.Read(slot.backendIndex);

				if (reading.isConnected)
					return reading;

				slot = {};
				return {};
			}

			GamepadReading foundReading = {};

			if (const std::optional<unsigned int> xInputIndex = FindUnclaimed(Source::XInput, *m_xInput, foundReading))
			{
				slot = { Source::XInput, *xInputIndex };
				return foundReading;
			}

			if (const std::optional<unsigned int> dualSenseIndex = FindUnclaimed(Source::DualSense, *m_dualSense, foundReading))
			{
				slot = { Source::DualSense, *dualSenseIndex };
				return foundReading;
			}

			return {};
		}

		virtual void SetVibration(unsigned int index, float low, float high) override
		{
			if (index >= maxGamepads)
				return;

			const Slot& slot = m_slots[index];

			if (slot.source == Source::XInput)
				m_xInput->SetVibration(slot.backendIndex, low, high);
			else if (slot.source == Source::DualSense)
				m_dualSense->SetVibration(slot.backendIndex, low, high);
		}

		virtual void SetTriggerEffects(unsigned int index, const GamepadTriggerEffect& left, const GamepadTriggerEffect& right) override
		{
			if (index >= maxGamepads)
				return;

			const Slot& slot = m_slots[index];

			if (slot.source == Source::DualSense)
				m_dualSense->SetTriggerEffects(slot.backendIndex, left, right);
		}

	private:
		enum class Source
		{
			None,
			XInput,
			DualSense
		};

		struct Slot
		{
			Source source = Source::None;
			unsigned int backendIndex = 0;
		};

		bool IsClaimed(Source source, unsigned int backendIndex) const
		{
			for (const Slot& slot : m_slots)
				if (slot.source == source && slot.backendIndex == backendIndex)
					return true;

			return false;
		}

		std::optional<unsigned int> FindUnclaimed(Source source, GamepadBackend& backend, GamepadReading& outReading)
		{
			for (unsigned int backendIndex = 0; backendIndex < maxGamepads; backendIndex++)
			{
				if (IsClaimed(source, backendIndex))
					continue;

				GamepadReading reading = backend.Read(backendIndex);

				if (reading.isConnected)
				{
					outReading = reading;
					return backendIndex;
				}
			}

			outReading = {};
			return {};
		}

	private:
		std::unique_ptr<GamepadBackend> m_xInput;
		std::unique_ptr<GamepadBackend> m_dualSense;
		std::array<Slot, maxGamepads> m_slots = {};
	};
}

GamepadTriggerEffect GamepadTriggerEffect::Off()
{
	return {};
}

GamepadTriggerEffect GamepadTriggerEffect::Feedback(float start, float strength)
{
	return { GamepadTriggerEffectType::Feedback, start, 1.0f, strength, 0.0f };
}

GamepadTriggerEffect GamepadTriggerEffect::Weapon(float start, float end, float strength)
{
	return { GamepadTriggerEffectType::Weapon, start, end, strength, 0.0f };
}

GamepadTriggerEffect GamepadTriggerEffect::Vibration(float start, float strength, float frequency)
{
	return { GamepadTriggerEffectType::Vibration, start, 1.0f, strength, frequency };
}

void GamepadBackend::SetTriggerEffects(unsigned int, const GamepadTriggerEffect&, const GamepadTriggerEffect&)
{
}

std::unique_ptr<GamepadBackend> GamepadBackend::Create()
{
	return std::make_unique<CompositeGamepadBackend>();
}

GamepadPoller::GamepadPoller(std::unique_ptr<GamepadBackend> backend)
	:
	m_backend(std::move(backend))
{
	THROW_INTERNAL_ERROR_IF("Gamepad poller needs a backend", !m_backend);
}

GamepadPoller::~GamepadPoller()
{
	const GamepadTriggerEffect off = GamepadTriggerEffect::Off();

	for (unsigned int index = 0; index < maxGamepads; index++)
	{
		if (m_pads[index].low != 0.0f || m_pads[index].high != 0.0f)
			m_backend->SetVibration(index, 0.0f, 0.0f);

		if (m_pads[index].leftTriggerEffect != off || m_pads[index].rightTriggerEffect != off)
			m_backend->SetTriggerEffects(index, off, off);
	}
}

void GamepadPoller::Poll(Input& input, bool isFocused, std::chrono::steady_clock::time_point time)
{
	const GamepadTriggerEffect off = GamepadTriggerEffect::Off();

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
			pad.type = reading.type;
			pad.supportsAdaptiveTriggers = reading.supportsAdaptiveTriggers;

			if (!pad.isConnected)
			{
				// spreads the missing pads over different frames
				const auto offset = wasAsked ? std::chrono::milliseconds(0) : std::chrono::milliseconds(250 * index);

				pad.nextRead = time + std::chrono::seconds(1) + offset;

				pad.low = 0.0f;
				pad.high = 0.0f;
				pad.leftTriggerEffect = off;
				pad.rightTriggerEffect = off;
			}
		}

		if (!isFocused)
		{
			reading = {};
			reading.isConnected = pad.isConnected;
			reading.type = pad.type;
			reading.supportsAdaptiveTriggers = pad.supportsAdaptiveTriggers;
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

		const GamepadTriggerEffect leftEffect = isFocused ? input.GetGamepadTriggerEffect(GamepadTrigger::Left, index) : off;
		const GamepadTriggerEffect rightEffect = isFocused ? input.GetGamepadTriggerEffect(GamepadTrigger::Right, index) : off;

		if (leftEffect != pad.leftTriggerEffect || rightEffect != pad.rightTriggerEffect)
		{
			m_backend->SetTriggerEffects(index, leftEffect, rightEffect);
			pad.leftTriggerEffect = leftEffect;
			pad.rightTriggerEffect = rightEffect;
		}
	}
}
