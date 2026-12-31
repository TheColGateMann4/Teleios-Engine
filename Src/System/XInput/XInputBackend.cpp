#include "XInputBackend.h"

#include <Xinput.h>

#include <algorithm>

namespace
{
	float GetStickValue(SHORT value)
	{
		// the negative side has one step more
		return (std::max)(static_cast<float>(value) / 32767.0f, -1.0f);
	}

	WORD GetMotorSpeed(float strength)
	{
		return static_cast<WORD>(std::clamp(strength, 0.0f, 1.0f) * 65535.0f);
	}
}

GamepadReading XInputBackend::Read(unsigned int index)
{
	GamepadReading reading = {};
	XINPUT_STATE state = {};

	if (index >= maxGamepads || XInputGetState(index, &state) != ERROR_SUCCESS)
		return reading;

	reading.isConnected = true;
	reading.type = GamepadType::XInput;

	// in the order of GamepadButton
	static constexpr WORD buttonMasks[] = {
		XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
		XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
		XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
		XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_BACK,
		XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT
	};

	static_assert(std::size(buttonMasks) == static_cast<size_t>(GamepadButton::Count));

	for (size_t button = 0; button < std::size(buttonMasks); button++)
		reading.buttons[button] = (state.Gamepad.wButtons & buttonMasks[button]) != 0;

	const float leftTrigger = static_cast<float>(state.Gamepad.bLeftTrigger) / 255.0f;
	const float rightTrigger = static_cast<float>(state.Gamepad.bRightTrigger) / 255.0f;

	reading.axes[static_cast<size_t>(GamepadAxis::LeftX)] = GetStickValue(state.Gamepad.sThumbLX);
	reading.axes[static_cast<size_t>(GamepadAxis::LeftY)] = GetStickValue(state.Gamepad.sThumbLY);
	reading.axes[static_cast<size_t>(GamepadAxis::RightX)] = GetStickValue(state.Gamepad.sThumbRX);
	reading.axes[static_cast<size_t>(GamepadAxis::RightY)] = GetStickValue(state.Gamepad.sThumbRY);
	reading.axes[static_cast<size_t>(GamepadAxis::LeftTrigger)] = leftTrigger;
	reading.axes[static_cast<size_t>(GamepadAxis::RightTrigger)] = rightTrigger;

	reading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)].pressure = leftTrigger;
	reading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)].isPressed = state.Gamepad.bLeftTrigger >= XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
	reading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)].pressure = rightTrigger;
	reading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)].isPressed = state.Gamepad.bRightTrigger >= XINPUT_GAMEPAD_TRIGGER_THRESHOLD;

	return reading;
}

void XInputBackend::SetVibration(unsigned int index, float low, float high)
{
	if (index >= maxGamepads)
		return;

	XINPUT_VIBRATION vibration = {};
	vibration.wLeftMotorSpeed = GetMotorSpeed(low);
	vibration.wRightMotorSpeed = GetMotorSpeed(high);

	// fails only when the pad was just unplugged, which the next read reports
	XInputSetState(index, &vibration);
}
