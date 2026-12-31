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

constexpr unsigned int maxGamepads = 4;

// raw state of a pad, before dead zones. Sticks are -1..1 with up positive, triggers 0..1
struct GamepadReading
{
	bool isConnected = false;
	std::array<bool, static_cast<size_t>(GamepadButton::Count)> buttons = {};
	std::array<float, static_cast<size_t>(GamepadAxis::Count)> axes = {};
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
};

// moves readings from the backend to Input and vibration from Input to the backend, once per frame
class GamepadPoller
{
public:
	GamepadPoller(std::unique_ptr<GamepadBackend> backend);
	~GamepadPoller();
	GamepadPoller(const GamepadPoller&) = delete;
	GamepadPoller& operator=(const GamepadPoller&) = delete;

public:
	// without focus the pads read as neutral and don't vibrate
	void Poll(Input& input, bool isFocused, std::chrono::steady_clock::time_point time);

private:
	struct Pad
	{
		bool isConnected = false;
		std::chrono::steady_clock::time_point nextRead = {};
		float low = 0.0f;
		float high = 0.0f;
	};

private:
	std::unique_ptr<GamepadBackend> m_backend;
	std::array<Pad, maxGamepads> m_pads = {};
};
