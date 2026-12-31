#include "DualSenseProtocol.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	float NormalizeStick(uint8_t value, bool invert)
	{
		const float normalized = (static_cast<float>(value) - 127.5f) / 127.5f;
		const float result = std::clamp(invert ? -normalized : normalized, -1.0f, 1.0f);

		return result;
	}

	uint8_t FloatToByte(float value)
	{
		return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
	}

	int QuantizeZone(float position, int minZone, int maxZone)
	{
		return std::clamp(static_cast<int>(std::lround(std::clamp(position, 0.0f, 1.0f) * 9.0f)), minZone, maxZone);
	}

	int QuantizeStrength(float strength)
	{
		return std::clamp(static_cast<int>(std::lround(std::clamp(strength, 0.0f, 1.0f) * 8.0f)), 0, 8);
	}

	void DecodeHatSwitch(uint8_t hat, std::array<bool, static_cast<size_t>(GamepadButton::Count)>& buttons)
	{
		buttons[static_cast<size_t>(GamepadButton::Up)] = (hat == 0 || hat == 1 || hat == 7);
		buttons[static_cast<size_t>(GamepadButton::Right)] = (hat == 1 || hat == 2 || hat == 3);
		buttons[static_cast<size_t>(GamepadButton::Down)] = (hat == 3 || hat == 4 || hat == 5);
		buttons[static_cast<size_t>(GamepadButton::Left)] = (hat == 5 || hat == 6 || hat == 7);
	}

	void ParseButtons0And1(uint8_t buttons0, uint8_t buttons1, std::array<bool, static_cast<size_t>(GamepadButton::Count)>& buttons)
	{
		DecodeHatSwitch(static_cast<uint8_t>(buttons0 & 0x0Fu), buttons);

		buttons[static_cast<size_t>(GamepadButton::X)] = (buttons0 & 0x10) != 0; // Square
		buttons[static_cast<size_t>(GamepadButton::A)] = (buttons0 & 0x20) != 0; // Cross
		buttons[static_cast<size_t>(GamepadButton::B)] = (buttons0 & 0x40) != 0; // Circle
		buttons[static_cast<size_t>(GamepadButton::Y)] = (buttons0 & 0x80) != 0; // Triangle

		buttons[static_cast<size_t>(GamepadButton::LeftShoulder)] = (buttons1 & 0x01) != 0;  // L1
		buttons[static_cast<size_t>(GamepadButton::RightShoulder)] = (buttons1 & 0x02) != 0; // R1
		buttons[static_cast<size_t>(GamepadButton::Back)] = (buttons1 & 0x10) != 0;          // Create
		buttons[static_cast<size_t>(GamepadButton::Start)] = (buttons1 & 0x20) != 0;         // Options
		buttons[static_cast<size_t>(GamepadButton::LeftStick)] = (buttons1 & 0x40) != 0;     // L3
		buttons[static_cast<size_t>(GamepadButton::RightStick)] = (buttons1 & 0x80) != 0;    // R3
	}

	void WriteZoneStrengths(int startZone, int strengthValue, std::array<uint8_t, 10>& params)
	{
		uint16_t activeZones = 0;
		uint32_t strengthZones = 0;

		for (int zone = startZone; zone < 10; zone++)
		{
			activeZones |= static_cast<uint16_t>(1u << zone);
			strengthZones |= static_cast<uint32_t>(strengthValue & 0x07) << (3 * zone);
		}

		params[0] = static_cast<uint8_t>(activeZones & 0xFFu);
		params[1] = static_cast<uint8_t>((activeZones >> 8) & 0xFFu);
		params[2] = static_cast<uint8_t>(strengthZones & 0xFFu);
		params[3] = static_cast<uint8_t>((strengthZones >> 8) & 0xFFu);
		params[4] = static_cast<uint8_t>((strengthZones >> 16) & 0xFFu);
		params[5] = static_cast<uint8_t>((strengthZones >> 24) & 0xFFu);
	}

	uint32_t UpdateCrc32(uint32_t crc, uint8_t byte)
	{
		crc ^= byte;

		for (int bit = 0; bit < 8; bit++)
			crc = (crc & 1u) != 0 ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);

		return crc;
	}
}

namespace DualSenseProtocol
{
	std::optional<GamepadType> GetDeviceType(uint16_t vendor, uint16_t product)
	{
		if (vendor != vendorId)
			return {};

		if (product == productIdDualSense)
			return GamepadType::DualSense;

		if (product == productIdDualSenseEdge)
			return GamepadType::DualSenseEdge;

		return {};
	}

	uint32_t ComputeOutputCrc32(const uint8_t* data, size_t size)
	{
		uint32_t crc = 0xFFFFFFFFu;
		crc = UpdateCrc32(crc, btOutputCrcSeedByte);

		for (size_t i = 0; i < size; i++)
			crc = UpdateCrc32(crc, data[i]);

		return ~crc;
	}

	void EncodeTriggerEffect(const GamepadTriggerEffect& effect, uint8_t& outMode, std::array<uint8_t, 10>& outParams)
	{
		outMode = triggerModeOff;
		outParams = {};

		switch (effect.type)
		{
			case GamepadTriggerEffectType::Off:
				break;

			case GamepadTriggerEffectType::Feedback:
			{
				const int force = QuantizeStrength(effect.strength);

				if (force == 0)
					break;

				const int startZone = QuantizeZone(effect.start, 0, 9);

				outMode = triggerModeFeedback;
				WriteZoneStrengths(startZone, force - 1, outParams);
				break;
			}

			case GamepadTriggerEffectType::Weapon:
			{
				const int force = QuantizeStrength(effect.strength);

				if (force == 0)
					break;

				const int startZone = QuantizeZone(effect.start, 2, 7);
				const int endZone = QuantizeZone(effect.end, startZone + 1, 8);
				const uint16_t startAndStopZones = static_cast<uint16_t>((1u << startZone) | (1u << endZone));

				outMode = triggerModeWeapon;
				outParams[0] = static_cast<uint8_t>(startAndStopZones & 0xFFu);
				outParams[1] = static_cast<uint8_t>((startAndStopZones >> 8) & 0xFFu);
				outParams[2] = static_cast<uint8_t>(force - 1);
				break;
			}

			case GamepadTriggerEffectType::Vibration:
			{
				const int amplitude = QuantizeStrength(effect.strength);
				const int frequency = std::clamp(static_cast<int>(std::lround(effect.frequency)), 0, 255);

				if (amplitude == 0 || frequency == 0)
					break;

				const int startZone = QuantizeZone(effect.start, 0, 9);

				outMode = triggerModeVibration;
				WriteZoneStrengths(startZone, amplitude - 1, outParams);
				outParams[8] = static_cast<uint8_t>(frequency);
				break;
			}
		}
	}

	GamepadTriggerFeedbackState DecodeTriggerFeedbackState(uint8_t statusNibble, GamepadTriggerEffectType effectType)
	{
		switch (effectType)
		{
			case GamepadTriggerEffectType::Off:
				return GamepadTriggerFeedbackState::Inactive;

			case GamepadTriggerEffectType::Feedback:
			case GamepadTriggerEffectType::Vibration:
				return statusNibble != 0 ? GamepadTriggerFeedbackState::Resisting : GamepadTriggerFeedbackState::Inactive;

			case GamepadTriggerEffectType::Weapon:
				if (statusNibble == 2)
					return GamepadTriggerFeedbackState::Completed;

				return statusNibble == 1 ? GamepadTriggerFeedbackState::Resisting : GamepadTriggerFeedbackState::Inactive;
		}

		return GamepadTriggerFeedbackState::Inactive;
	}

	bool ParseInputReport(
		const uint8_t* data,
		size_t size,
		bool isBluetooth,
		GamepadType type,
		const GamepadTriggerEffect& leftEffect,
		const GamepadTriggerEffect& rightEffect,
		GamepadReading& outReading)
	{
		if (data == nullptr || size == 0)
			return false;

		// basic Bluetooth report (0x01) sent before extended mode is enabled via feature report 0x05
		if (isBluetooth && data[0] == btBasicInputReportId && size >= btBasicInputReportSize)
		{
			outReading = {};
			outReading.isConnected = true;
			outReading.type = type;
			outReading.supportsAdaptiveTriggers = false;

			outReading.axes[static_cast<size_t>(GamepadAxis::LeftX)] = NormalizeStick(data[1], false);
			outReading.axes[static_cast<size_t>(GamepadAxis::LeftY)] = NormalizeStick(data[2], true);
			outReading.axes[static_cast<size_t>(GamepadAxis::RightX)] = NormalizeStick(data[3], false);
			outReading.axes[static_cast<size_t>(GamepadAxis::RightY)] = NormalizeStick(data[4], true);

			const uint8_t buttons0 = data[5];
			const uint8_t buttons1 = data[6];
			ParseButtons0And1(buttons0, buttons1, outReading.buttons);

			const bool l2Down = (buttons1 & 0x04) != 0;
			const bool r2Down = (buttons1 & 0x08) != 0;

			outReading.axes[static_cast<size_t>(GamepadAxis::LeftTrigger)] = l2Down ? 1.0f : 0.0f;
			outReading.axes[static_cast<size_t>(GamepadAxis::RightTrigger)] = r2Down ? 1.0f : 0.0f;

			outReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)].pressure = l2Down ? 1.0f : 0.0f;
			outReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)].isPressed = l2Down;
			outReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)].pressure = r2Down ? 1.0f : 0.0f;
			outReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)].isPressed = r2Down;
			return true;
		}

		size_t commonOffset = 0;

		if (isBluetooth)
		{
			if (data[0] != btInputReportId || size < 56)
				return false;

			// Bluetooth report 0x31 has report ID at [0] and seq_tag at [1]
			commonOffset = 2;
		}
		else
		{
			if (data[0] != usbInputReportId || size < 55)
				return false;

			commonOffset = 1;
		}

		const uint8_t* common = data + commonOffset;

		outReading = {};
		outReading.isConnected = true;
		outReading.type = type;
		outReading.supportsAdaptiveTriggers = true;

		// DualSense Y axes point down, the engine expects up to be positive
		outReading.axes[static_cast<size_t>(GamepadAxis::LeftX)] = NormalizeStick(common[0], false);
		outReading.axes[static_cast<size_t>(GamepadAxis::LeftY)] = NormalizeStick(common[1], true);
		outReading.axes[static_cast<size_t>(GamepadAxis::RightX)] = NormalizeStick(common[2], false);
		outReading.axes[static_cast<size_t>(GamepadAxis::RightY)] = NormalizeStick(common[3], true);

		const float leftPressure = static_cast<float>(common[4]) / 255.0f;
		const float rightPressure = static_cast<float>(common[5]) / 255.0f;

		outReading.axes[static_cast<size_t>(GamepadAxis::LeftTrigger)] = leftPressure;
		outReading.axes[static_cast<size_t>(GamepadAxis::RightTrigger)] = rightPressure;

		const uint8_t buttons0 = common[7];
		const uint8_t buttons1 = common[8];
		ParseButtons0And1(buttons0, buttons1, outReading.buttons);

		// bytes 41 and 42 of the common payload report stop location (low nibble, 0..9) and status (high nibble)
		const uint8_t rightTriggerRaw = common[41];
		const uint8_t leftTriggerRaw = common[42];

		GamepadTriggerFeedback& leftFeedback = outReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)];
		leftFeedback.pressure = leftPressure;
		leftFeedback.isPressed = (buttons1 & 0x04) != 0;
		leftFeedback.stopPosition = std::clamp(static_cast<float>(leftTriggerRaw & 0x0Fu) / 9.0f, 0.0f, 1.0f);
		leftFeedback.state = DecodeTriggerFeedbackState((leftTriggerRaw >> 4) & 0x0Fu, leftEffect.type);

		GamepadTriggerFeedback& rightFeedback = outReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)];
		rightFeedback.pressure = rightPressure;
		rightFeedback.isPressed = (buttons1 & 0x08) != 0;
		rightFeedback.stopPosition = std::clamp(static_cast<float>(rightTriggerRaw & 0x0Fu) / 9.0f, 0.0f, 1.0f);
		rightFeedback.state = DecodeTriggerFeedbackState((rightTriggerRaw >> 4) & 0x0Fu, rightEffect.type);

		return true;
	}

	size_t BuildOutputReport(
		bool isBluetooth,
		uint8_t btSequence,
		float lowVibration,
		float highVibration,
		const GamepadTriggerEffect& leftEffect,
		const GamepadTriggerEffect& rightEffect,
		uint8_t* outBuffer,
		size_t outCapacity)
	{
		const size_t reportSize = isBluetooth ? btOutputReportSize : usbOutputReportSize;

		if (outBuffer == nullptr || outCapacity < reportSize)
			return 0;

		std::memset(outBuffer, 0, reportSize);

		uint8_t* common = nullptr;

		if (isBluetooth)
		{
			outBuffer[0] = btOutputReportId;
			outBuffer[1] = static_cast<uint8_t>((btSequence & 0x0Fu) << 4);
			outBuffer[2] = btOutputTag;
			common = outBuffer + 3;
		}
		else
		{
			outBuffer[0] = usbOutputReportId;
			common = outBuffer + 1;
		}

		common[0] = validFlag0CompatibleVibration | validFlag0HapticsSelect | validFlag0RightTriggerMotor | validFlag0LeftTriggerMotor;
		common[2] = FloatToByte(highVibration);
		common[3] = FloatToByte(lowVibration);

		uint8_t rightMode = triggerModeOff;
		std::array<uint8_t, 10> rightParams = {};
		EncodeTriggerEffect(rightEffect, rightMode, rightParams);

		common[10] = rightMode;
		std::memcpy(common + 11, rightParams.data(), rightParams.size());

		uint8_t leftMode = triggerModeOff;
		std::array<uint8_t, 10> leftParams = {};
		EncodeTriggerEffect(leftEffect, leftMode, leftParams);

		common[21] = leftMode;
		std::memcpy(common + 22, leftParams.data(), leftParams.size());

		if (isBluetooth)
		{
			const uint32_t crc = ComputeOutputCrc32(outBuffer, btOutputReportSize - 4);
			outBuffer[btOutputReportSize - 4] = static_cast<uint8_t>(crc & 0xFFu);
			outBuffer[btOutputReportSize - 3] = static_cast<uint8_t>((crc >> 8) & 0xFFu);
			outBuffer[btOutputReportSize - 2] = static_cast<uint8_t>((crc >> 16) & 0xFFu);
			outBuffer[btOutputReportSize - 1] = static_cast<uint8_t>((crc >> 24) & 0xFFu);
		}

		return reportSize;
	}
}
