#pragma once
#include "Includes/CppIncludes.h"

class Input;

enum class GamepadButton
{
	A,
	B,
	X,
	Y,
	LeftShoulder,
	RightShoulder,
	LeftStick,
	RightStick,
	Start,
	Back,
	Up,
	Down,
	Left,
	Right,
	Count
};

enum class GamepadAxis
{
	LeftX,
	LeftY,
	RightX,
	RightY,
	LeftTrigger,
	RightTrigger,
	Count
};

enum class GamepadType
{
	Unknown,
	XInput,
	DualSense,
	DualSenseEdge
};

enum class GamepadTrigger
{
	Left,
	Right,
	Count
};

enum class GamepadTriggerEffectType
{
	Off,
	Feedback,
	Weapon,
	Vibration
};

// adaptive trigger effect. Values are normalized 0..1 except frequency (Hz, 1..255)
struct GamepadTriggerEffect
{
	GamepadTriggerEffectType type = GamepadTriggerEffectType::Off;
	float start = 0.0f;
	float end = 1.0f;
	float strength = 0.0f;
	float frequency = 0.0f;

	static GamepadTriggerEffect Off();
	static GamepadTriggerEffect Feedback(float start, float strength);
	static GamepadTriggerEffect Weapon(float start, float end, float strength);
	static GamepadTriggerEffect Vibration(float start, float strength, float frequency);

	bool operator==(const GamepadTriggerEffect&) const = default;
};

// physical resistance state reported by adaptive triggers
enum class GamepadTriggerFeedbackState
{
	Inactive,
	Resisting,
	Completed
};

struct GamepadTriggerFeedback
{
	GamepadTriggerFeedbackState state = GamepadTriggerFeedbackState::Inactive;
	float pressure = 0.0f; // raw analog travel, 0..1
	float stopPosition = 0.0f; // reported stop position, 0..1
	bool isPressed = false; // digital click/threshold

	bool operator==(const GamepadTriggerFeedback&) const = default;
};

constexpr unsigned int maxGamepads = 4;

// raw state of a pad, before dead zones. Sticks are -1..1 with up positive, triggers 0..1
struct GamepadReading
{
	bool isConnected = false;
	GamepadType type = GamepadType::Unknown;
	bool supportsAdaptiveTriggers = false;
	std::array<bool, static_cast<size_t>(GamepadButton::Count)> buttons = {};
	std::array<float, static_cast<size_t>(GamepadAxis::Count)> axes = {};
	std::array<GamepadTriggerFeedback, static_cast<size_t>(GamepadTrigger::Count)> triggerFeedback = {};
};

class GamepadBackend
{
public:
	static std::unique_ptr<GamepadBackend> Create();

	GamepadBackend() = default;
	GamepadBackend(const GamepadBackend&) = delete;
	GamepadBackend& operator=(const GamepadBackend&) = delete;
	virtual ~GamepadBackend() = default;

public:
	virtual GamepadReading Read(unsigned int index) = 0;

	// strength of the low and high frequency motors, 0..1
	virtual void SetVibration(unsigned int index, float low, float high) = 0;

	// adaptive trigger resistance effects, ignored by backends without support
	virtual void SetTriggerEffects(unsigned int index, const GamepadTriggerEffect& left, const GamepadTriggerEffect& right);
};

// moves readings from the backend to Input and vibration/trigger effects from Input to the backend, once per frame
class GamepadPoller
{
public:
	GamepadPoller(std::unique_ptr<GamepadBackend> backend);
	~GamepadPoller();
	GamepadPoller(const GamepadPoller&) = delete;
	GamepadPoller& operator=(const GamepadPoller&) = delete;

public:
	// without focus the pads read as neutral, don't vibrate and release trigger effects
	void Poll(Input& input, bool isFocused, std::chrono::steady_clock::time_point time);

private:
	struct Pad
	{
		bool isConnected = false;
		GamepadType type = GamepadType::Unknown;
		bool supportsAdaptiveTriggers = false;
		std::chrono::steady_clock::time_point nextRead = {};
		float low = 0.0f;
		float high = 0.0f;
		GamepadTriggerEffect leftTriggerEffect = {};
		GamepadTriggerEffect rightTriggerEffect = {};
	};

private:
	std::unique_ptr<GamepadBackend> m_backend;
	std::array<Pad, maxGamepads> m_pads = {};
};
