#pragma once
#include "System/Gamepad.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace DualSenseProtocol
{
	constexpr uint16_t vendorId = 0x054C;
	constexpr uint16_t productIdDualSense = 0x0CE6;
	constexpr uint16_t productIdDualSenseEdge = 0x0DF2;

	constexpr uint8_t usbInputReportId = 0x01;
	constexpr size_t usbInputReportSize = 64;

	constexpr uint8_t btBasicInputReportId = 0x01;
	constexpr size_t btBasicInputReportSize = 10;

	constexpr uint8_t btInputReportId = 0x31;
	constexpr size_t btInputReportSize = 78;

	constexpr uint8_t usbOutputReportId = 0x02;
	constexpr size_t usbOutputReportSize = 48;

	constexpr uint8_t btOutputReportId = 0x31;
	constexpr size_t btOutputReportSize = 78;

	constexpr uint8_t btFeatureCalibrationReportId = 0x05;
	constexpr size_t btFeatureCalibrationReportSize = 41;

	constexpr uint8_t btOutputTag = 0x10;
	constexpr uint8_t btOutputCrcSeedByte = 0xA2;

	constexpr uint8_t validFlag0CompatibleVibration = 0x01;
	constexpr uint8_t validFlag0HapticsSelect = 0x02;
	constexpr uint8_t validFlag0RightTriggerMotor = 0x04;
	constexpr uint8_t validFlag0LeftTriggerMotor = 0x08;

	constexpr uint8_t triggerModeOff = 0x05;
	constexpr uint8_t triggerModeFeedback = 0x21;
	constexpr uint8_t triggerModeWeapon = 0x25;
	constexpr uint8_t triggerModeVibration = 0x26;

	std::optional<GamepadType> GetDeviceType(uint16_t vendor, uint16_t product);

	// IEEE 802.3 CRC-32 prefixed with the DualSense Bluetooth output report header byte (0xA2)
	uint32_t ComputeOutputCrc32(const uint8_t* data, size_t size);

	void EncodeTriggerEffect(const GamepadTriggerEffect& effect, uint8_t& outMode, std::array<uint8_t, 10>& outParams);

	GamepadTriggerFeedbackState DecodeTriggerFeedbackState(uint8_t statusNibble, GamepadTriggerEffectType effectType);

	bool ParseInputReport(
		const uint8_t* data,
		size_t size,
		bool isBluetooth,
		GamepadType type,
		const GamepadTriggerEffect& leftEffect,
		const GamepadTriggerEffect& rightEffect,
		GamepadReading& outReading);

	size_t BuildOutputReport(
		bool isBluetooth,
		uint8_t btSequence,
		float lowVibration,
		float highVibration,
		const GamepadTriggerEffect& leftEffect,
		const GamepadTriggerEffect& rightEffect,
		uint8_t* outBuffer,
		size_t outCapacity);
}
