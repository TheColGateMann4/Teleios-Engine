#pragma once
#include "System/Gamepad.h"

// Xbox compatible pads through XInput 1.4
class XInputBackend : public GamepadBackend
{
public:
	virtual GamepadReading Read(unsigned int index) override;
	virtual void SetVibration(unsigned int index, float low, float high) override;
};
