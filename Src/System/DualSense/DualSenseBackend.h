#pragma once
#include "System/Gamepad.h"

#include <array>
#include <memory>

// Sony DualSense and DualSense Edge controllers over Windows HID (USB and Bluetooth)
class DualSenseBackend : public GamepadBackend
{
public:
	DualSenseBackend();
	virtual ~DualSenseBackend() override;

public:
	virtual GamepadReading Read(unsigned int index) override;
	virtual void SetVibration(unsigned int index, float low, float high) override;
	virtual void SetTriggerEffects(unsigned int index, const GamepadTriggerEffect& left, const GamepadTriggerEffect& right) override;

private:
	struct Device;

private:
	bool TryConnectSlot(unsigned int index);
	void CloseSlot(unsigned int index, bool resetDevice);
	bool IsPathOpen(const std::string& path) const;
	bool PollDevice(Device& device);
	bool StartRead(Device& device);
	void FlushOutput(Device& device, bool waitForCompletion);

private:
	std::array<std::unique_ptr<Device>, maxGamepads> m_devices;
};
