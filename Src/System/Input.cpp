#include "Input.h"
#include "System/InputActions.h"

#include <imgui.h>

#include <algorithm>

namespace
{
	SHORT Saturate(long long value)
	{
		return static_cast<SHORT>(std::clamp<long long>(value, SHRT_MIN, SHRT_MAX));
	}

	void AppendUtf8(std::string& text, char32_t codePoint)
	{
		if (codePoint < 0x80)
		{
			text += static_cast<char>(codePoint);
		}
		else if (codePoint < 0x800)
		{
			text += static_cast<char>(0xC0 | (codePoint >> 6));
			text += static_cast<char>(0x80 | (codePoint & 0x3F));
		}
		else if (codePoint < 0x10000)
		{
			text += static_cast<char>(0xE0 | (codePoint >> 12));
			text += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
			text += static_cast<char>(0x80 | (codePoint & 0x3F));
		}
		else
		{
			text += static_cast<char>(0xF0 | (codePoint >> 18));
			text += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
			text += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
			text += static_cast<char>(0x80 | (codePoint & 0x3F));
		}
	}

	const char* GetGamepadTypeName(GamepadType type)
	{
		switch (type)
		{
			case GamepadType::XInput: return "XInput";
			case GamepadType::DualSense: return "DualSense";
			case GamepadType::DualSenseEdge: return "DualSense Edge";
			case GamepadType::Unknown: break;
		}

		return "Unknown";
	}

	const char* GetTriggerFeedbackStateName(GamepadTriggerFeedbackState state)
	{
		switch (state)
		{
			case GamepadTriggerFeedbackState::Inactive: return "Inactive";
			case GamepadTriggerFeedbackState::Resisting: return "Resisting";
			case GamepadTriggerFeedbackState::Completed: return "Completed";
		}

		return "Unknown";
	}
}

/*
			Keyboard
*/

void Input::Keys::DrawImguiWindow() const
{
	ImGui::Text("Keybord:");

	for (unsigned short key = 0; key < keyCount; key++)
	{
		const Key& state = m_keys[key];

		if (!state.isHeld && !state.isPressed && !state.isReleased)
			continue;

		const char* status = state.isReleased ? "Released" : (state.isPressed ? "Pressed" : "Held");

		ImGui::Text("key: %s is %s", GetBindingName(InputBinding::Key(key)).c_str(), status);
	}
}

bool Input::Keys::IsPressed(unsigned short key) const
{
	return key < keyCount && m_keys[key].isPressed;
}

bool Input::Keys::IsReleased(unsigned short key) const
{
	return key < keyCount && m_keys[key].isReleased;
}

bool Input::Keys::IsRepeated(unsigned short key) const
{
	return key < keyCount && m_keys[key].isRepeated;
}

bool Input::Keys::IsHeld(unsigned short key) const
{
	return key < keyCount && m_keys[key].isHeld;
}

bool Input::Keys::WasHeld(unsigned short key) const
{
	return key < keyCount && m_keys[key].wasHeld;
}

void Input::Keys::UpdateEvents()
{
	for (Key& key : m_keys)
	{
		key.wasHeld = key.isHeld;
		key.isPressed = false;
		key.isReleased = false;
		key.isRepeated = false;
	}
}

void Input::Keys::ReleaseAllKeys()
{
	for (Key& key : m_keys)
	{
		if (!key.isHeld)
			continue;

		key.isHeld = false;
		key.isReleased = true;
	}
}

void Input::Keys::PushEvent(unsigned short key, Input::KeyState state)
{
	if (key >= keyCount)
		return;

	Key& entry = m_keys[key];

	switch (state)
	{
		case KeyState::Pressed:
			if (!entry.isHeld)
			{
				entry.isHeld = true;
				entry.isPressed = true;
			}
			break;

		case KeyState::Held:
			entry.isHeld = true;
			break;

		case KeyState::Released:
			// also without a press: some keys, such as print screen, only send this
			entry.isHeld = false;
			entry.isReleased = true;
			break;

		case KeyState::Repeated:
			if (entry.isHeld)
				entry.isRepeated = true;
			break;

		case KeyState::None:
			entry = {};
			break;
	}
}

/*
			Mouse
*/

void Input::Mouse::DrawImguiWindow() const
{
	ImGui::Text("Mouse:");

	const POINTS delta = GetDelta();

	ImGui::Text("Mouse position: { x=%d, y=%d }", m_position.x, m_position.y);
	ImGui::Text("Mouse delta { x=%d, y=%d }", delta.x, delta.y);
	ImGui::Text("Mouse wheel { vertical=%.2f, horizontal=%.2f }", m_wheel, m_horizontalWheel);
}

POINTS Input::Mouse::GetPosition() const
{
	return m_position;
}

POINTS Input::Mouse::GetDelta() const
{
	return { Saturate(m_deltaX), Saturate(m_deltaY) };
}

POINTS Input::Mouse::GetPreviousDelta() const
{
	return m_previousDelta;
}

float Input::Mouse::GetWheel() const
{
	return m_wheel;
}

float Input::Mouse::GetHorizontalWheel() const
{
	return m_horizontalWheel;
}

void Input::Mouse::SetPosition(POINTS position)
{
	m_position = position;
}

void Input::Mouse::AddDelta(int x, int y)
{
	m_deltaX += x;
	m_deltaY += y;
}

void Input::Mouse::AddWheel(float notches)
{
	m_wheel += notches;
}

void Input::Mouse::AddHorizontalWheel(float notches)
{
	m_horizontalWheel += notches;
}

void Input::Mouse::Cleanup()
{
	m_previousDelta = GetDelta();
	m_deltaX = 0;
	m_deltaY = 0;
	m_wheel = 0.0f;
	m_horizontalWheel = 0.0f;
}

/*
			Gamepads
*/

void Input::Gamepads::DrawImguiWindow() const
{
	ImGui::Text("Gamepads:");

	for (unsigned int index = 0; index < maxGamepads; index++)
	{
		const GamepadReading& reading = m_pads[index].reading;

		if (!reading.isConnected)
			continue;

		ImGui::Text("pad %u (%s): left { %.2f, %.2f }, right { %.2f, %.2f }, triggers { %.2f, %.2f }", index,
			GetGamepadTypeName(reading.type),
			GetPadAxis(reading, GamepadAxis::LeftX), GetPadAxis(reading, GamepadAxis::LeftY),
			GetPadAxis(reading, GamepadAxis::RightX), GetPadAxis(reading, GamepadAxis::RightY),
			GetPadAxis(reading, GamepadAxis::LeftTrigger), GetPadAxis(reading, GamepadAxis::RightTrigger));

		if (reading.supportsAdaptiveTriggers)
		{
			const GamepadTriggerFeedback& left = reading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)];
			const GamepadTriggerFeedback& right = reading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)];

			ImGui::Text("  L2 pressure %.2f (%s, stop %.2f) | R2 pressure %.2f (%s, stop %.2f)",
				left.pressure, GetTriggerFeedbackStateName(left.state), left.stopPosition,
				right.pressure, GetTriggerFeedbackStateName(right.state), right.stopPosition);
		}
	}
}

bool Input::Gamepads::IsConnected(unsigned int index) const
{
	return index < maxGamepads && m_pads[index].reading.isConnected;
}

GamepadType Input::Gamepads::GetType(unsigned int index) const
{
	return index < maxGamepads && m_pads[index].reading.isConnected ? m_pads[index].reading.type : GamepadType::Unknown;
}

bool Input::Gamepads::SupportsAdaptiveTriggers(std::optional<unsigned int> index) const
{
	for (unsigned int pad = 0; pad < maxGamepads; pad++)
		if ((!index || *index == pad) && m_pads[pad].reading.isConnected && m_pads[pad].reading.supportsAdaptiveTriggers)
			return true;

	return false;
}

bool Input::Gamepads::GetButton(GamepadButton button, std::optional<unsigned int> index, bool previous) const
{
	if (button >= GamepadButton::Count)
		return false;

	for (unsigned int pad = 0; pad < maxGamepads; pad++)
	{
		if (index && *index != pad)
			continue;

		const GamepadReading& reading = previous ? m_pads[pad].previousReading : m_pads[pad].reading;

		if (reading.buttons[static_cast<size_t>(button)])
			return true;
	}

	return false;
}

bool Input::Gamepads::GetButtonDown(GamepadButton button, std::optional<unsigned int> index) const
{
	for (unsigned int pad = 0; pad < maxGamepads; pad++)
		if ((!index || *index == pad) && GetButton(button, pad, false) && !GetButton(button, pad, true))
			return true;

	return false;
}

bool Input::Gamepads::GetButtonUp(GamepadButton button, std::optional<unsigned int> index) const
{
	for (unsigned int pad = 0; pad < maxGamepads; pad++)
		if ((!index || *index == pad) && !GetButton(button, pad, false) && GetButton(button, pad, true))
			return true;

	return false;
}

float Input::Gamepads::GetPadAxis(const GamepadReading& reading, GamepadAxis axis) const
{
	const float value = reading.axes[static_cast<size_t>(axis)];

	if (axis == GamepadAxis::LeftTrigger || axis == GamepadAxis::RightTrigger)
	{
		if (value <= m_triggerDeadZone)
			return 0.0f;

		return (std::min)((value - m_triggerDeadZone) / (1.0f - m_triggerDeadZone), 1.0f);
	}

	// the dead zone of a stick is round, so it depends on both of its axes
	const bool isLeft = axis == GamepadAxis::LeftX || axis == GamepadAxis::LeftY;
	const float x = reading.axes[static_cast<size_t>(isLeft ? GamepadAxis::LeftX : GamepadAxis::RightX)];
	const float y = reading.axes[static_cast<size_t>(isLeft ? GamepadAxis::LeftY : GamepadAxis::RightY)];
	const float length = std::sqrt(x * x + y * y);

	if (length <= m_stickDeadZone)
		return 0.0f;

	const float scaledLength = (std::min)((length - m_stickDeadZone) / (1.0f - m_stickDeadZone), 1.0f);

	return value / length * scaledLength;
}

float Input::Gamepads::GetAxis(GamepadAxis axis, std::optional<unsigned int> index, bool previous) const
{
	if (axis >= GamepadAxis::Count)
		return 0.0f;

	float result = 0.0f;

	for (unsigned int pad = 0; pad < maxGamepads; pad++)
	{
		if (index && *index != pad)
			continue;

		const float value = GetPadAxis(previous ? m_pads[pad].previousReading : m_pads[pad].reading, axis);

		if (std::abs(value) > std::abs(result))
			result = value;
	}

	return result;
}

float Input::Gamepads::GetTriggerPressure(GamepadTrigger trigger, std::optional<unsigned int> index) const
{
	if (trigger >= GamepadTrigger::Count)
		return 0.0f;

	float result = 0.0f;

	for (unsigned int pad = 0; pad < maxGamepads; pad++)
	{
		if (index && *index != pad)
			continue;

		const float pressure = m_pads[pad].reading.triggerFeedback[static_cast<size_t>(trigger)].pressure;

		if (pressure > result)
			result = pressure;
	}

	return result;
}

GamepadTriggerFeedback Input::Gamepads::GetTriggerFeedback(GamepadTrigger trigger, unsigned int index) const
{
	if (index >= maxGamepads || trigger >= GamepadTrigger::Count)
		return {};

	return m_pads[index].reading.triggerFeedback[static_cast<size_t>(trigger)];
}

GamepadTriggerFeedbackState Input::Gamepads::GetTriggerFeedbackState(GamepadTrigger trigger, std::optional<unsigned int> index) const
{
	if (trigger >= GamepadTrigger::Count)
		return GamepadTriggerFeedbackState::Inactive;

	GamepadTriggerFeedbackState result = GamepadTriggerFeedbackState::Inactive;

	for (unsigned int pad = 0; pad < maxGamepads; pad++)
	{
		if (index && *index != pad)
			continue;

		const GamepadTriggerFeedbackState state = m_pads[pad].reading.triggerFeedback[static_cast<size_t>(trigger)].state;

		if (static_cast<int>(state) > static_cast<int>(result))
			result = state;
	}

	return result;
}

void Input::Gamepads::SetVibration(float low, float high, std::optional<unsigned int> index)
{
	for (unsigned int pad = 0; pad < maxGamepads; pad++)
	{
		if (index && *index != pad)
			continue;

		m_pads[pad].vibrationLow = std::clamp(low, 0.0f, 1.0f);
		m_pads[pad].vibrationHigh = std::clamp(high, 0.0f, 1.0f);
	}
}

float Input::Gamepads::GetVibrationLow(unsigned int index) const
{
	return index < maxGamepads ? m_pads[index].vibrationLow : 0.0f;
}

float Input::Gamepads::GetVibrationHigh(unsigned int index) const
{
	return index < maxGamepads ? m_pads[index].vibrationHigh : 0.0f;
}

void Input::Gamepads::SetTriggerEffect(GamepadTrigger trigger, const GamepadTriggerEffect& effect, std::optional<unsigned int> index)
{
	if (trigger >= GamepadTrigger::Count)
		return;

	GamepadTriggerEffect clamped = effect;
	clamped.start = std::clamp(clamped.start, 0.0f, 1.0f);
	clamped.end = std::clamp(clamped.end, 0.0f, 1.0f);
	clamped.strength = std::clamp(clamped.strength, 0.0f, 1.0f);
	clamped.frequency = std::clamp(clamped.frequency, 0.0f, 255.0f);

	for (unsigned int pad = 0; pad < maxGamepads; pad++)
	{
		if (index && *index != pad)
			continue;

		m_pads[pad].triggerEffects[static_cast<size_t>(trigger)] = clamped;
	}
}

GamepadTriggerEffect Input::Gamepads::GetTriggerEffect(GamepadTrigger trigger, unsigned int index) const
{
	if (index >= maxGamepads || trigger >= GamepadTrigger::Count)
		return {};

	return m_pads[index].triggerEffects[static_cast<size_t>(trigger)];
}

void Input::Gamepads::SetDeadZone(float stick, float trigger)
{
	// a dead zone of the whole range would divide by zero
	m_stickDeadZone = std::clamp(stick, 0.0f, 0.99f);
	m_triggerDeadZone = std::clamp(trigger, 0.0f, 0.99f);
}

void Input::Gamepads::SetReading(unsigned int index, const GamepadReading& reading)
{
	if (index >= maxGamepads)
		return;

	// a missing pad holds nothing down
	m_pads[index].reading = reading.isConnected ? reading : GamepadReading{};
}

void Input::Gamepads::Update()
{
	for (Pad& pad : m_pads)
		pad.previousReading = pad.reading;
}

/*
			Input
*/

bool Input::GetKeyDown(unsigned short key) const
{
	return keyInput.IsPressed(key);
}

bool Input::GetKeyUp(unsigned short key) const
{
	return keyInput.IsReleased(key);
}

bool Input::GetKey(unsigned short key) const
{
	// a tap within one frame counts as down in that frame
	return keyInput.IsHeld(key) || keyInput.IsPressed(key);
}

bool Input::GetKeyRepeated(unsigned short key) const
{
	return keyInput.IsPressed(key) || keyInput.IsRepeated(key);
}

bool Input::GetKeyHeldNow(unsigned short key) const
{
	return keyInput.IsHeld(key);
}

bool Input::GetKeyWasHeld(unsigned short key) const
{
	return keyInput.WasHeld(key);
}

const std::string& Input::GetTextInput() const
{
	return m_textInput;
}

POINTS Input::GetMousePosition() const
{
	return mouse.GetPosition();
}

POINTS Input::GetMouseDelta() const
{
	return mouse.GetDelta();
}

POINTS Input::GetPreviousMouseDelta() const
{
	return mouse.GetPreviousDelta();
}

float Input::GetMouseWheel() const
{
	return mouse.GetWheel();
}

float Input::GetMouseWheelHorizontal() const
{
	return mouse.GetHorizontalWheel();
}

bool Input::IsGamepadConnected(std::optional<unsigned int> index) const
{
	if (index)
		return gamepads.IsConnected(*index);

	for (unsigned int pad = 0; pad < maxGamepads; pad++)
		if (gamepads.IsConnected(pad))
			return true;

	return false;
}

bool Input::GetGamepadButtonDown(GamepadButton button, std::optional<unsigned int> index) const
{
	return gamepads.GetButtonDown(button, index);
}

bool Input::GetGamepadButtonUp(GamepadButton button, std::optional<unsigned int> index) const
{
	return gamepads.GetButtonUp(button, index);
}

bool Input::GetGamepadButton(GamepadButton button, std::optional<unsigned int> index) const
{
	return gamepads.GetButton(button, index, false);
}

float Input::GetGamepadAxis(GamepadAxis axis, std::optional<unsigned int> index) const
{
	return gamepads.GetAxis(axis, index, false);
}

bool Input::GetPreviousGamepadButton(GamepadButton button, std::optional<unsigned int> index) const
{
	return gamepads.GetButton(button, index, true);
}

float Input::GetPreviousGamepadAxis(GamepadAxis axis, std::optional<unsigned int> index) const
{
	return gamepads.GetAxis(axis, index, true);
}

void Input::SetGamepadVibration(float low, float high, std::optional<unsigned int> index)
{
	gamepads.SetVibration(low, high, index);
}

GamepadType Input::GetGamepadType(unsigned int index) const
{
	return gamepads.GetType(index);
}

bool Input::GamepadSupportsAdaptiveTriggers(std::optional<unsigned int> index) const
{
	return gamepads.SupportsAdaptiveTriggers(index);
}

float Input::GetGamepadTriggerPressure(GamepadTrigger trigger, std::optional<unsigned int> index) const
{
	return gamepads.GetTriggerPressure(trigger, index);
}

GamepadTriggerFeedback Input::GetGamepadTriggerFeedback(GamepadTrigger trigger, unsigned int index) const
{
	return gamepads.GetTriggerFeedback(trigger, index);
}

GamepadTriggerFeedbackState Input::GetGamepadTriggerFeedbackState(GamepadTrigger trigger, std::optional<unsigned int> index) const
{
	return gamepads.GetTriggerFeedbackState(trigger, index);
}

void Input::SetGamepadTriggerEffect(GamepadTrigger trigger, const GamepadTriggerEffect& effect, std::optional<unsigned int> index)
{
	gamepads.SetTriggerEffect(trigger, effect, index);
}

void Input::ResetGamepadTriggerEffects(std::optional<unsigned int> index)
{
	const GamepadTriggerEffect off = GamepadTriggerEffect::Off();

	gamepads.SetTriggerEffect(GamepadTrigger::Left, off, index);
	gamepads.SetTriggerEffect(GamepadTrigger::Right, off, index);
}

void Input::SetGamepadDeadZone(float stick, float trigger)
{
	gamepads.SetDeadZone(stick, trigger);
}

void Input::SetKeyboardCaptured(bool captured)
{
	m_keyboardCaptured = captured;
}

void Input::SetMouseCaptured(bool captured)
{
	m_mouseCaptured = captured;
}

bool Input::IsKeyboardCaptured() const
{
	return m_keyboardCaptured;
}

bool Input::IsMouseCaptured() const
{
	return m_mouseCaptured;
}

bool Input::WasKeyboardCaptured() const
{
	return m_wasKeyboardCaptured;
}

bool Input::WasMouseCaptured() const
{
	return m_wasMouseCaptured;
}

void Input::DrawImguiWindow(bool isLayerVisible) const
{
	if (!isLayerVisible)
		return;

	if(ImGui::Begin("Input"))
	{
		mouse.DrawImguiWindow();
		keyInput.DrawImguiWindow();
		gamepads.DrawImguiWindow();
	}

	ImGui::End();
}

void Input::Update()
{
	// used up presses are forgotten once the frame of their release is over
	for (unsigned short key = 0; key < keyCount; key++)
		if (m_consumedKeys[key] && !keyInput.IsHeld(key))
			m_consumedKeys[key] = false;

	for (size_t button = 0; button < m_consumedButtons.size(); button++)
		if (m_consumedButtons[button] && !GetGamepadButton(static_cast<GamepadButton>(button)))
			m_consumedButtons[button] = false;

	keyInput.UpdateEvents();
	mouse.Cleanup();
	gamepads.Update();
	m_textInput.clear();

	m_wasKeyboardCaptured = m_keyboardCaptured;
	m_wasMouseCaptured = m_mouseCaptured;
	m_wasGamepadCaptured = m_gamepadCaptured;
}

void Input::SetGamepadCaptured(bool captured)
{
	m_gamepadCaptured = captured;
}

bool Input::IsGamepadCaptured() const
{
	return m_gamepadCaptured;
}

bool Input::WasGamepadCaptured() const
{
	return m_wasGamepadCaptured;
}

void Input::ConsumeKey(unsigned short key)
{
	if (key < keyCount)
		m_consumedKeys[key] = true;
}

void Input::ConsumeGamepadButton(GamepadButton button)
{
	m_consumedButtons[static_cast<size_t>(button)] = true;
}

bool Input::IsKeyConsumed(unsigned short key) const
{
	return key < keyCount && m_consumedKeys[key];
}

bool Input::IsGamepadButtonConsumed(GamepadButton button) const
{
	return m_consumedButtons[static_cast<size_t>(button)];
}

void Input::ReleaseAllKeys()
{
	keyInput.ReleaseAllKeys();
	m_highSurrogate = 0;
}

void Input::SetMousePosition(POINTS position)
{
	mouse.SetPosition(position);
}

void Input::AddMouseDelta(int x, int y)
{
	mouse.AddDelta(x, y);
}

void Input::AddMouseWheel(float notches)
{
	mouse.AddWheel(notches);
}

void Input::AddMouseWheelHorizontal(float notches)
{
	mouse.AddHorizontalWheel(notches);
}

void Input::PushTextInput(wchar_t character)
{
	// the first half of a surrogate pair waits for the second one, also until the next frame
	if (character >= 0xD800 && character <= 0xDBFF)
	{
		m_highSurrogate = character;
		return;
	}

	const wchar_t highSurrogate = m_highSurrogate;
	m_highSurrogate = 0;

	if (character >= 0xDC00 && character <= 0xDFFF)
	{
		if (highSurrogate != 0)
			AppendUtf8(m_textInput, static_cast<char32_t>(0x10000 + ((highSurrogate - 0xD800) << 10) + (character - 0xDC00)));

		return;
	}

	const bool isControlCharacter = character < 0x20 || (character >= 0x7F && character <= 0x9F);

	if (!isControlCharacter)
		AppendUtf8(m_textInput, character);
}

void Input::PushKeyEvent(unsigned short key, KeyState state)
{
	keyInput.PushEvent(key, state);
}

void Input::SetGamepadReading(unsigned int index, const GamepadReading& reading)
{
	gamepads.SetReading(index, reading);
}

float Input::GetGamepadVibrationLow(unsigned int index) const
{
	return gamepads.GetVibrationLow(index);
}

float Input::GetGamepadVibrationHigh(unsigned int index) const
{
	return gamepads.GetVibrationHigh(index);
}

GamepadTriggerEffect Input::GetGamepadTriggerEffect(GamepadTrigger trigger, unsigned int index) const
{
	return gamepads.GetTriggerEffect(trigger, index);
}
