#pragma once
#include "Includes/CppIncludes.h"
#include "System/Gamepad.h"

class Input;

enum class InputDevice
{
	Key,
	MouseAxisX,
	MouseAxisY,
	MouseWheel,
	GamepadButton,
	GamepadAxis
};

// one source of an action. The value of the source is multiplied by scale
struct InputBinding
{
	InputDevice device = InputDevice::Key;
	unsigned int code = 0; // virtual key, GamepadButton or GamepadAxis, for the wheel 0 is vertical and 1 horizontal
	float scale = 1.0f;

	static InputBinding Key(unsigned short key, float scale = 1.0f); // mouse buttons are keys too, such as VK_LBUTTON
	static InputBinding MouseX(float scale = 1.0f);
	static InputBinding MouseY(float scale = 1.0f); // positive towards the user
	static InputBinding Wheel(float scale = 1.0f);
	static InputBinding HorizontalWheel(float scale = 1.0f);
	static InputBinding Button(::GamepadButton button, float scale = 1.0f);
	static InputBinding Axis(::GamepadAxis axis, float scale = 1.0f);

	bool operator==(const InputBinding&) const = default;
};

// for display, in the language of the keyboard layout where Windows has a name
std::string GetBindingName(const InputBinding& binding);

// Named actions with bindings which can be changed. Calculated from Input, so it needs no update of its own.
// Use separate actions for looking with the mouse, whose value is the movement of the frame,
// and with a stick, whose value has to be multiplied by deltaTime
class InputActionMap
{
public:
	void AddAction(std::string name, std::vector<InputBinding> defaultBindings);

	void SetBindings(const std::string& name, std::vector<InputBinding> bindings);
	const std::vector<InputBinding>& GetBindings(const std::string& name) const;
	void ResetBindings(const std::string& name);
	void ResetAllBindings();

	// in the order they were added
	std::vector<std::string> GetActionNames() const;

	// while disabled everything reads as neutral
	void SetEnabled(bool enabled);
	bool IsEnabled() const;

	// empty means all connected pads
	void SetGamepad(std::optional<unsigned int> index);

public: // queries
	bool IsPressed(const Input& input, const std::string& name) const;
	bool IsHeld(const Input& input, const std::string& name) const;
	bool IsReleased(const Input& input, const std::string& name) const;

	// -1..1, mouse movement and wheel are added on top without a limit
	float GetValue(const Input& input, const std::string& name) const;

public: // rebinding
	// what was pressed in this frame, apart from mouse movement and captured devices
	std::optional<InputBinding> FindPressedBinding(const Input& input) const;

	// one line for each action
	std::string Save() const;

	// skips unknown actions and broken lines, actions which aren't in the text keep their bindings
	void Load(const std::string& text);

private:
	enum class Moment
	{
		FrameStart, // end of the last frame
		Frame,      // includes taps
		FrameEnd    // after the last event
	};

	struct Action
	{
		std::string name;
		std::vector<InputBinding> defaultBindings;
		std::vector<InputBinding> bindings;
	};

	const Action* FindAction(const std::string& name) const;
	Action& GetAction(const std::string& name);
	const Action& GetAction(const std::string& name) const;

	float CalculateValue(const Input& input, const Action& action, Moment moment) const;
	bool IsDown(const Input& input, const Action& action, Moment moment) const;

private:
	std::vector<Action> m_actions;
	std::optional<unsigned int> m_gamepad;
	bool m_enabled = true;
};
