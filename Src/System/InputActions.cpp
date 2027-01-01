#include "InputActions.h"
#include "Input.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <charconv>
#include <string_view>

namespace
{
	// in the order of InputDevice, part of the saved text
	constexpr const char* deviceNames[] = { "key", "mouseX", "mouseY", "wheel", "padButton", "padAxis" };

	constexpr float heldThreshold = 0.5f;

	bool IsMouseButton(unsigned int key)
	{
		return key == VK_LBUTTON || key == VK_RBUTTON || key == VK_MBUTTON || key == VK_XBUTTON1 || key == VK_XBUTTON2;
	}

	unsigned int GetCodeCount(InputDevice device)
	{
		switch (device)
		{
			case InputDevice::Key: return Input::keyCount;
			case InputDevice::MouseWheel: return 2;
			case InputDevice::GamepadButton: return static_cast<unsigned int>(GamepadButton::Count);
			case InputDevice::GamepadAxis: return static_cast<unsigned int>(GamepadAxis::Count);
			case InputDevice::MouseAxisX:
			case InputDevice::MouseAxisY: return 1;
		}

		return 0;
	}

	std::optional<InputBinding> ParseBinding(std::string_view text)
	{
		const size_t first = text.find(':');
		const size_t second = first == std::string_view::npos ? first : text.find(':', first + 1);

		if (second == std::string_view::npos)
			return {};

		InputBinding binding;

		const std::string_view deviceName = text.substr(0, first);
		const auto found = std::find(std::begin(deviceNames), std::end(deviceNames), deviceName);

		if (found == std::end(deviceNames))
			return {};

		binding.device = static_cast<InputDevice>(found - std::begin(deviceNames));

		const char* codeEnd = text.data() + second;
		const auto codeResult = std::from_chars(text.data() + first + 1, codeEnd, binding.code);

		if (codeResult.ec != std::errc() || codeResult.ptr != codeEnd || binding.code >= GetCodeCount(binding.device))
			return {};

		const char* scaleEnd = text.data() + text.size();
		const auto scaleResult = std::from_chars(codeEnd + 1, scaleEnd, binding.scale);

		if (scaleResult.ec != std::errc() || scaleResult.ptr != scaleEnd || !std::isfinite(binding.scale))
			return {};

		return binding;
	}

	std::string ToUtf8(const wchar_t* text, int length)
	{
		const int size = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);

		std::string result(static_cast<size_t>(size), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text, length, result.data(), size, nullptr, nullptr);

		return result;
	}

	std::string GetKeyName(unsigned int key)
	{
		switch (key)
		{
			case VK_LBUTTON: return "Left mouse button";
			case VK_RBUTTON: return "Right mouse button";
			case VK_MBUTTON: return "Middle mouse button";
			case VK_XBUTTON1: return "Thumb mouse button 1";
			case VK_XBUTTON2: return "Thumb mouse button 2";
			case VK_PAUSE: return "Pause"; // its scan code gives a wrong name
			case VK_SNAPSHOT: return "Print Screen";
		}

		const UINT scanCode = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);

		if (scanCode != 0)
		{
			// without the extended flag these get the names of the numpad keys
			bool isExtended = (scanCode & 0xFF00) != 0;

			switch (key)
			{
				case VK_LEFT:
				case VK_UP:
				case VK_RIGHT:
				case VK_DOWN:
				case VK_PRIOR:
				case VK_NEXT:
				case VK_END:
				case VK_HOME:
				case VK_INSERT:
				case VK_DELETE:
				case VK_DIVIDE:
				case VK_NUMLOCK:
				case VK_RCONTROL:
				case VK_RMENU:
				case VK_LWIN:
				case VK_RWIN:
				case VK_APPS:
					isExtended = true;
					break;
			}

			const LONG lParam = static_cast<LONG>(((scanCode & 0xFF) << 16) | (isExtended ? 1u << 24 : 0u));

			wchar_t name[64] = {};
			const int length = GetKeyNameTextW(lParam, name, static_cast<int>(std::size(name)));

			if (length > 0)
				return ToUtf8(name, length);
		}

		return "Key " + std::to_string(key);
	}
}

/*
			InputBinding
*/

InputBinding InputBinding::Key(unsigned short key, float scale)
{
	return { InputDevice::Key, key, scale };
}

InputBinding InputBinding::MouseX(float scale)
{
	return { InputDevice::MouseAxisX, 0, scale };
}

InputBinding InputBinding::MouseY(float scale)
{
	return { InputDevice::MouseAxisY, 0, scale };
}

InputBinding InputBinding::Wheel(float scale)
{
	return { InputDevice::MouseWheel, 0, scale };
}

InputBinding InputBinding::HorizontalWheel(float scale)
{
	return { InputDevice::MouseWheel, 1, scale };
}

InputBinding InputBinding::Button(::GamepadButton button, float scale)
{
	return { InputDevice::GamepadButton, static_cast<unsigned int>(button), scale };
}

InputBinding InputBinding::Axis(::GamepadAxis axis, float scale)
{
	return { InputDevice::GamepadAxis, static_cast<unsigned int>(axis), scale };
}

std::string GetBindingName(const InputBinding& binding)
{
	static constexpr const char* buttonNames[] = {
		"Gamepad A", "Gamepad B", "Gamepad X", "Gamepad Y", "Left shoulder", "Right shoulder",
		"Left stick button", "Right stick button", "Start", "Back", "D-pad up", "D-pad down", "D-pad left", "D-pad right"
	};

	static constexpr const char* axisNames[] = {
		"Left stick X", "Left stick Y", "Right stick X", "Right stick Y", "Left trigger", "Right trigger"
	};

	static_assert(std::size(buttonNames) == static_cast<size_t>(GamepadButton::Count));
	static_assert(std::size(axisNames) == static_cast<size_t>(GamepadAxis::Count));

	if (binding.code >= GetCodeCount(binding.device))
		return "Unknown";

	switch (binding.device)
	{
		case InputDevice::Key: return GetKeyName(binding.code);
		case InputDevice::MouseAxisX: return "Mouse X";
		case InputDevice::MouseAxisY: return "Mouse Y";
		case InputDevice::MouseWheel: return binding.code == 0 ? "Mouse wheel" : "Horizontal mouse wheel";
		case InputDevice::GamepadButton: return buttonNames[binding.code];
		case InputDevice::GamepadAxis: return axisNames[binding.code];
	}

	return "Unknown";
}

/*
			InputActionMap
*/

void InputActionMap::AddAction(std::string name, std::vector<InputBinding> defaultBindings)
{
	THROW_INTERNAL_ERROR_IF("Name of an input action can't be empty or have line breaks", name.empty() || name.find_first_of("\r\n") != std::string::npos);
	THROW_INTERNAL_ERROR_IF("There already is an input action with this name", FindAction(name) != nullptr);

	m_actions.push_back({ std::move(name), defaultBindings, defaultBindings });
}

void InputActionMap::SetBindings(const std::string& name, std::vector<InputBinding> bindings)
{
	GetAction(name).bindings = std::move(bindings);
}

const std::vector<InputBinding>& InputActionMap::GetBindings(const std::string& name) const
{
	return GetAction(name).bindings;
}

void InputActionMap::ResetBindings(const std::string& name)
{
	Action& action = GetAction(name);

	action.bindings = action.defaultBindings;
}

void InputActionMap::ResetAllBindings()
{
	for (Action& action : m_actions)
		action.bindings = action.defaultBindings;
}

std::vector<std::string> InputActionMap::GetActionNames() const
{
	std::vector<std::string> names;

	for (const Action& action : m_actions)
		names.push_back(action.name);

	return names;
}

void InputActionMap::SetEnabled(bool enabled)
{
	m_enabled = enabled;
}

bool InputActionMap::IsEnabled() const
{
	return m_enabled;
}

void InputActionMap::SetGamepad(std::optional<unsigned int> index)
{
	m_gamepad = index;
}

bool InputActionMap::IsPressed(const Input& input, const std::string& name) const
{
	const Action& action = GetAction(name);

	return IsDown(input, action, Moment::Frame) && !IsDown(input, action, Moment::FrameStart);
}

bool InputActionMap::IsHeld(const Input& input, const std::string& name) const
{
	return IsDown(input, GetAction(name), Moment::Frame);
}

bool InputActionMap::IsReleased(const Input& input, const std::string& name) const
{
	const Action& action = GetAction(name);

	// also true for a tap, which was down only within this frame
	return !IsDown(input, action, Moment::FrameEnd)
		&& (IsDown(input, action, Moment::FrameStart) || IsDown(input, action, Moment::Frame));
}

float InputActionMap::GetValue(const Input& input, const std::string& name) const
{
	return CalculateValue(input, GetAction(name), Moment::Frame);
}

std::optional<InputBinding> InputActionMap::FindPressedBinding(const Input& input) const
{
	for (unsigned short key = 0; key < Input::keyCount; key++)
	{
		const bool isCaptured = IsMouseButton(key) ? input.IsMouseCaptured() : input.IsKeyboardCaptured();

		if (!isCaptured && !input.IsKeyConsumed(key) && input.GetKeyDown(key))
			return InputBinding::Key(key);
	}

	if (!input.IsMouseCaptured())
	{
		if (const float wheel = input.GetMouseWheel(); wheel != 0.0f)
			return InputBinding::Wheel(wheel > 0.0f ? 1.0f : -1.0f);

		if (const float wheel = input.GetMouseWheelHorizontal(); wheel != 0.0f)
			return InputBinding::HorizontalWheel(wheel > 0.0f ? 1.0f : -1.0f);
	}

	for (int code = 0; code < static_cast<int>(GamepadButton::Count); code++)
	{
		const GamepadButton button = static_cast<GamepadButton>(code);

		if (!input.IsGamepadCaptured() && !input.IsGamepadButtonConsumed(button)
			&& input.GetGamepadButton(button, m_gamepad) && !input.GetPreviousGamepadButton(button, m_gamepad))
			return InputBinding::Button(button);
	}

	for (int code = 0; code < static_cast<int>(GamepadAxis::Count); code++)
	{
		const GamepadAxis axis = static_cast<GamepadAxis>(code);
		const float value = input.GetGamepadAxis(axis, m_gamepad);
		const float sign = value > 0.0f ? 1.0f : -1.0f;

		if (!input.IsGamepadCaptured() && value * sign > heldThreshold && !(input.GetPreviousGamepadAxis(axis, m_gamepad) * sign > heldThreshold))
			return InputBinding::Axis(axis, sign);
	}

	return {};
}

std::string InputActionMap::Save() const
{
	std::string text;

	for (const Action& action : m_actions)
	{
		text += action.name;
		text += '=';

		for (size_t i = 0; i < action.bindings.size(); i++)
		{
			const InputBinding& binding = action.bindings[i];

			// to_chars doesn't depend on the locale and keeps the exact value
			char scale[32] = {};
			const auto result = std::to_chars(std::begin(scale), std::end(scale), binding.scale);

			if (i != 0)
				text += ' ';

			text += deviceNames[static_cast<size_t>(binding.device)];
			text += ':';
			text += std::to_string(binding.code);
			text += ':';
			text.append(scale, result.ptr);
		}

		text += '\n';
	}

	return text;
}

void InputActionMap::Load(const std::string& text)
{
	std::string_view rest = text;

	while (!rest.empty())
	{
		const size_t lineEnd = rest.find('\n');
		std::string_view line = rest.substr(0, lineEnd);

		rest.remove_prefix(lineEnd == std::string_view::npos ? rest.size() : lineEnd + 1);

		if (!line.empty() && line.back() == '\r')
			line.remove_suffix(1);

		// bindings have no '=', names may
		const size_t separator = line.rfind('=');

		if (separator == std::string_view::npos)
			continue;

		const std::string name(line.substr(0, separator));

		if (FindAction(name) == nullptr)
			continue;

		std::vector<InputBinding> bindings;
		std::string_view values = line.substr(separator + 1);
		bool isBroken = false;

		while (!values.empty() && !isBroken)
		{
			const size_t valueEnd = values.find(' ');

			if (const std::optional<InputBinding> binding = ParseBinding(values.substr(0, valueEnd)))
				bindings.push_back(*binding);
			else
				isBroken = true;

			values.remove_prefix(valueEnd == std::string_view::npos ? values.size() : valueEnd + 1);
		}

		if (!isBroken)
			GetAction(name).bindings = std::move(bindings);
	}
}

const InputActionMap::Action* InputActionMap::FindAction(const std::string& name) const
{
	for (const Action& action : m_actions)
		if (action.name == name)
			return &action;

	return nullptr;
}

InputActionMap::Action& InputActionMap::GetAction(const std::string& name)
{
	return const_cast<Action&>(static_cast<const InputActionMap*>(this)->GetAction(name));
}

const InputActionMap::Action& InputActionMap::GetAction(const std::string& name) const
{
	const Action* action = FindAction(name);

	THROW_INTERNAL_ERROR_IF("There is no input action with this name", action == nullptr);

	return *action;
}

float InputActionMap::CalculateValue(const Input& input, const Action& action, Moment moment) const
{
	if (!m_enabled)
		return 0.0f;

	const bool isStart = moment == Moment::FrameStart;

	// a device which got captured while held releases its actions once
	const bool isKeyboardCaptured = isStart ? input.WasKeyboardCaptured() : input.IsKeyboardCaptured();
	const bool isMouseCaptured = isStart ? input.WasMouseCaptured() : input.IsMouseCaptured();
	const bool isGamepadCaptured = isStart ? input.WasGamepadCaptured() : input.IsGamepadCaptured();

	float value = 0.0f;
	float mouseValue = 0.0f;

	for (const InputBinding& binding : action.bindings)
	{
		switch (binding.device)
		{
			case InputDevice::Key:
			{
				const unsigned short key = static_cast<unsigned short>(binding.code);

				if ((IsMouseButton(key) ? isMouseCaptured : isKeyboardCaptured) || input.IsKeyConsumed(key))
					break;

				const bool isDown = isStart ? input.GetKeyWasHeld(key)
					: (moment == Moment::Frame ? input.GetKey(key) : input.GetKeyHeldNow(key));

				if (isDown)
					value += binding.scale;

				break;
			}

			case InputDevice::MouseAxisX:
			case InputDevice::MouseAxisY:
			{
				if (isMouseCaptured)
					break;

				const POINTS delta = isStart ? input.GetPreviousMouseDelta() : input.GetMouseDelta();

				mouseValue += binding.scale * (binding.device == InputDevice::MouseAxisX ? delta.x : delta.y);
				break;
			}

			case InputDevice::MouseWheel:
			{
				// a turn of the wheel is a tap: it doesn't stay down
				if (isMouseCaptured || moment != Moment::Frame)
					break;

				mouseValue += binding.scale * (binding.code == 0 ? input.GetMouseWheel() : input.GetMouseWheelHorizontal());
				break;
			}

			case InputDevice::GamepadButton:
			{
				const GamepadButton button = static_cast<GamepadButton>(binding.code);

				if (isGamepadCaptured || input.IsGamepadButtonConsumed(button))
					break;

				if (isStart ? input.GetPreviousGamepadButton(button, m_gamepad) : input.GetGamepadButton(button, m_gamepad))
					value += binding.scale;

				break;
			}

			case InputDevice::GamepadAxis:
			{
				const GamepadAxis axis = static_cast<GamepadAxis>(binding.code);

				if (isGamepadCaptured)
					break;

				value += binding.scale * (isStart ? input.GetPreviousGamepadAxis(axis, m_gamepad) : input.GetGamepadAxis(axis, m_gamepad));
				break;
			}
		}
	}

	return std::clamp(value, -1.0f, 1.0f) + mouseValue;
}

bool InputActionMap::IsDown(const Input& input, const Action& action, Moment moment) const
{
	return std::abs(CalculateValue(input, action, moment)) >= heldThreshold;
}
