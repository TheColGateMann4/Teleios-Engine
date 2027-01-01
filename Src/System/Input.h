#pragma once
#include "Includes/CppIncludes.h"
#include "Macros/KeyMacros.h"
#include "System/Gamepad.h"

#include <bitset>

// state of keyboard, mouse and gamepads. Needs no window: Window and GamepadPoller fill it through the internal methods
class Input
{
public:
	enum class KeyState
	{
		None,
		Pressed,
		Held,
		Released,
		Repeated
	};

	static constexpr unsigned short keyCount = 256;

	class Keys
	{
	public:
		void DrawImguiWindow() const;

		bool IsPressed(unsigned short key) const;

		bool IsReleased(unsigned short key) const;

		bool IsRepeated(unsigned short key) const;

		bool IsHeld(unsigned short key) const;

		bool WasHeld(unsigned short key) const;

		void UpdateEvents();

		void ReleaseAllKeys();

		void PushEvent(unsigned short key, KeyState state);

	private:
		struct Key
		{
			bool isHeld = false;
			bool wasHeld = false; // at the end of the last frame
			bool isPressed = false;
			bool isReleased = false;
			bool isRepeated = false;
		};

		std::array<Key, keyCount> m_keys = {};
	};

	class Mouse
	{
	public:
		void DrawImguiWindow() const;

		POINTS GetPosition() const;

		POINTS GetDelta() const;

		POINTS GetPreviousDelta() const;

		float GetWheel() const;

		float GetHorizontalWheel() const;

		void SetPosition(POINTS position);

		void AddDelta(int x, int y);

		void AddWheel(float notches);

		void AddHorizontalWheel(float notches);

		void Cleanup();

	private:
		long long m_deltaX = 0;
		long long m_deltaY = 0;
		POINTS m_previousDelta = {};
		POINTS m_position = {};
		float m_wheel = 0.0f;
		float m_horizontalWheel = 0.0f;
	};

	class Gamepads
	{
	public:
		void DrawImguiWindow() const;

		bool IsConnected(unsigned int index) const;

		GamepadType GetType(unsigned int index) const;

		bool SupportsAdaptiveTriggers(std::optional<unsigned int> index) const;

		bool GetButton(GamepadButton button, std::optional<unsigned int> index, bool previous) const;

		bool GetButtonDown(GamepadButton button, std::optional<unsigned int> index) const;

		bool GetButtonUp(GamepadButton button, std::optional<unsigned int> index) const;

		float GetAxis(GamepadAxis axis, std::optional<unsigned int> index, bool previous) const;

		float GetTriggerPressure(GamepadTrigger trigger, std::optional<unsigned int> index) const;

		GamepadTriggerFeedback GetTriggerFeedback(GamepadTrigger trigger, unsigned int index) const;

		GamepadTriggerFeedbackState GetTriggerFeedbackState(GamepadTrigger trigger, std::optional<unsigned int> index) const;

		void SetVibration(float low, float high, std::optional<unsigned int> index);

		float GetVibrationLow(unsigned int index) const;

		float GetVibrationHigh(unsigned int index) const;

		void SetTriggerEffect(GamepadTrigger trigger, const GamepadTriggerEffect& effect, std::optional<unsigned int> index);

		GamepadTriggerEffect GetTriggerEffect(GamepadTrigger trigger, unsigned int index) const;

		void SetDeadZone(float stick, float trigger);

		void SetReading(unsigned int index, const GamepadReading& reading);

		void Update();

	private:
		struct Pad
		{
			GamepadReading reading = {};
			GamepadReading previousReading = {};
			float vibrationLow = 0.0f;
			float vibrationHigh = 0.0f;
			std::array<GamepadTriggerEffect, static_cast<size_t>(GamepadTrigger::Count)> triggerEffects = {};
		};

		float GetPadAxis(const GamepadReading& reading, GamepadAxis axis) const;

		std::array<Pad, maxGamepads> m_pads = {};

		// close to those of XInput
		float m_stickDeadZone = 0.24f;
		float m_triggerDeadZone = 30.0f / 255.0f;
	};

public: // Keyboard interface, mouse buttons are keys too
	bool GetKeyDown(unsigned short key) const;

	bool GetKeyUp(unsigned short key) const;

	bool GetKey(unsigned short key) const;

	// pressed now, or repeated by the system while held, for text fields
	bool GetKeyRepeated(unsigned short key) const;

	// still down after the last event, false after a tap within this frame
	bool GetKeyHeldNow(unsigned short key) const;

	// was down when the last frame ended
	bool GetKeyWasHeld(unsigned short key) const;

	// UTF-8 text typed in this frame, without control characters
	const std::string& GetTextInput() const;

public: // Mouse interface
	POINTS GetMousePosition() const;

	// movement of this frame
	POINTS GetMouseDelta() const;

	POINTS GetPreviousMouseDelta() const;

	// notches turned in this frame, positive away from the user and to the right
	float GetMouseWheel() const;

	float GetMouseWheelHorizontal() const;

public: // Gamepad interface, an empty index means all connected pads
	bool IsGamepadConnected(std::optional<unsigned int> index = {}) const;

	bool GetGamepadButtonDown(GamepadButton button, std::optional<unsigned int> index = {}) const;

	bool GetGamepadButtonUp(GamepadButton button, std::optional<unsigned int> index = {}) const;

	bool GetGamepadButton(GamepadButton button, std::optional<unsigned int> index = {}) const;

	// after dead zones. Of all pads, the value with the largest size
	float GetGamepadAxis(GamepadAxis axis, std::optional<unsigned int> index = {}) const;

	// values of the last frame
	bool GetPreviousGamepadButton(GamepadButton button, std::optional<unsigned int> index = {}) const;

	float GetPreviousGamepadAxis(GamepadAxis axis, std::optional<unsigned int> index = {}) const;

	// strength of the low and high frequency motors, 0..1, kept until it is set again
	void SetGamepadVibration(float low, float high, std::optional<unsigned int> index = {});

	GamepadType GetGamepadType(unsigned int index) const;

	bool GamepadSupportsAdaptiveTriggers(std::optional<unsigned int> index = {}) const;

	// raw analog trigger pressure before dead zone, 0..1. Of all pads, the largest value
	float GetGamepadTriggerPressure(GamepadTrigger trigger, std::optional<unsigned int> index = {}) const;

	GamepadTriggerFeedback GetGamepadTriggerFeedback(GamepadTrigger trigger, unsigned int index) const;

	// physical resistance state reported by adaptive triggers. Of all pads: Completed > Resisting > Inactive
	GamepadTriggerFeedbackState GetGamepadTriggerFeedbackState(GamepadTrigger trigger, std::optional<unsigned int> index = {}) const;

	// adaptive trigger resistance effect, kept until it is set again
	void SetGamepadTriggerEffect(GamepadTrigger trigger, const GamepadTriggerEffect& effect, std::optional<unsigned int> index = {});

	void ResetGamepadTriggerEffects(std::optional<unsigned int> index = {});

	// parts of the range around the center which read as 0, the rest is stretched over 0..1
	void SetGamepadDeadZone(float stick, float trigger);

public: // captured devices, the raw getters above ignore this
	void SetKeyboardCaptured(bool captured);

	void SetMouseCaptured(bool captured);

	bool IsKeyboardCaptured() const;

	bool IsMouseCaptured() const;

	bool WasKeyboardCaptured() const;

	bool WasMouseCaptured() const;

	// of gamepads, set while a menu of the game is open
	void SetGamepadCaptured(bool captured);

	bool IsGamepadCaptured() const;

	bool WasGamepadCaptured() const;

	// for a press which something has used up: it stays away from the input actions until the release
	void ConsumeKey(unsigned short key);

	void ConsumeGamepadButton(GamepadButton button);

	bool IsKeyConsumed(unsigned short key) const;

	bool IsGamepadButtonConsumed(GamepadButton button) const;

public:	// Internal stuff
	void DrawImguiWindow(bool isLayerVisible) const;

	void Update();

	void ReleaseAllKeys();

	void SetMousePosition(POINTS position);

	void AddMouseDelta(int x, int y);

	void AddMouseWheel(float notches);

	void AddMouseWheelHorizontal(float notches);

	// one UTF-16 unit, a surrogate pair comes as two calls
	void PushTextInput(wchar_t character);

	void PushKeyEvent(unsigned short key, KeyState state);

	void SetGamepadReading(unsigned int index, const GamepadReading& reading);

	float GetGamepadVibrationLow(unsigned int index) const;

	float GetGamepadVibrationHigh(unsigned int index) const;

	GamepadTriggerEffect GetGamepadTriggerEffect(GamepadTrigger trigger, unsigned int index) const;

private:
	Mouse mouse;
	Keys keyInput;
	Gamepads gamepads;

	std::string m_textInput;
	wchar_t m_highSurrogate = 0;

	bool m_keyboardCaptured = false;
	bool m_mouseCaptured = false;
	bool m_wasKeyboardCaptured = false;
	bool m_wasMouseCaptured = false;
	bool m_gamepadCaptured = false;
	bool m_wasGamepadCaptured = false;

	std::bitset<keyCount> m_consumedKeys;
	std::bitset<static_cast<size_t>(GamepadButton::Count)> m_consumedButtons;
};
