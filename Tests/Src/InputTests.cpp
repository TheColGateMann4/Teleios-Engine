#include "System/DualSense/DualSenseProtocol.h"
#include "System/Gamepad.h"
#include "System/Input.h"
#include "System/InputActions.h"

#include <doctest/doctest.h>

#include <initializer_list>
#include <string>

namespace
{
	void Press(Input& input, unsigned short key)
	{
		input.PushKeyEvent(key, Input::KeyState::Pressed);
	}

	void Release(Input& input, unsigned short key)
	{
		input.PushKeyEvent(key, Input::KeyState::Released);
	}

	GamepadReading MakeReading(std::initializer_list<GamepadButton> buttons = {})
	{
		GamepadReading reading;
		reading.isConnected = true;

		for (const GamepadButton button : buttons)
			reading.buttons[static_cast<size_t>(button)] = true;

		return reading;
	}

	void SetAxis(GamepadReading& reading, GamepadAxis axis, float value)
	{
		reading.axes[static_cast<size_t>(axis)] = value;
	}

	void Type(Input& input, std::initializer_list<int> units)
	{
		for (const int unit : units)
			input.PushTextInput(static_cast<wchar_t>(unit));
	}

	struct FakePads
	{
		std::array<GamepadReading, maxGamepads> readings = {};
		std::array<int, maxGamepads> readCounts = {};
		std::array<float, maxGamepads> low = {};
		std::array<int, maxGamepads> vibrationCounts = {};
		std::array<GamepadTriggerEffect, maxGamepads> leftTriggerEffect = {};
		std::array<GamepadTriggerEffect, maxGamepads> rightTriggerEffect = {};
		std::array<int, maxGamepads> triggerEffectCounts = {};
	};

	class FakeBackend : public GamepadBackend
	{
	public:
		FakeBackend(FakePads& pads)
			:
			m_pads(pads)
		{}

		virtual GamepadReading Read(unsigned int index) override
		{
			m_pads.readCounts[index]++;
			return m_pads.readings[index];
		}

		virtual void SetVibration(unsigned int index, float low, float high) override
		{
			m_pads.low[index] = low;
			m_pads.vibrationCounts[index]++;
		}

		virtual void SetTriggerEffects(unsigned int index, const GamepadTriggerEffect& left, const GamepadTriggerEffect& right) override
		{
			m_pads.leftTriggerEffect[index] = left;
			m_pads.rightTriggerEffect[index] = right;
			m_pads.triggerEffectCounts[index]++;
		}

	private:
		FakePads& m_pads;
	};
}

TEST_SUITE("Input")
{
	TEST_CASE("A key goes through its states over several frames")
	{
		Input input;

		CHECK_FALSE(input.GetKey(KEY_A));

		input.Update();
		Press(input, KEY_A);
		CHECK(input.GetKeyDown(KEY_A));
		CHECK(input.GetKey(KEY_A));
		CHECK_FALSE(input.GetKeyUp(KEY_A));
		CHECK_FALSE(input.GetKeyWasHeld(KEY_A));

		input.Update();
		CHECK_FALSE(input.GetKeyDown(KEY_A));
		CHECK(input.GetKey(KEY_A));
		CHECK(input.GetKeyWasHeld(KEY_A));

		input.Update();
		Release(input, KEY_A);
		CHECK(input.GetKeyUp(KEY_A));
		CHECK_FALSE(input.GetKey(KEY_A));

		input.Update();
		CHECK_FALSE(input.GetKeyUp(KEY_A));
		CHECK_FALSE(input.GetKey(KEY_A));
		CHECK_FALSE(input.GetKeyWasHeld(KEY_A));
	}

	TEST_CASE("A tap within one frame is both a press and a release")
	{
		Input input;

		Press(input, KEY_A);
		Release(input, KEY_A);

		CHECK(input.GetKeyDown(KEY_A));
		CHECK(input.GetKeyUp(KEY_A));
		CHECK(input.GetKey(KEY_A));
		CHECK_FALSE(input.GetKeyHeldNow(KEY_A));

		input.Update();
		CHECK_FALSE(input.GetKeyDown(KEY_A));
		CHECK_FALSE(input.GetKeyUp(KEY_A));
		CHECK_FALSE(input.GetKey(KEY_A));
	}

	TEST_CASE("Keys repeat while held and are all released together")
	{
		Input input;

		Press(input, KEY_A);
		CHECK(input.GetKeyRepeated(KEY_A));
		Press(input, VK_LBUTTON);

		input.Update();
		CHECK_FALSE(input.GetKeyRepeated(KEY_A));

		input.PushKeyEvent(KEY_A, Input::KeyState::Repeated);
		CHECK(input.GetKeyRepeated(KEY_A));
		CHECK_FALSE(input.GetKeyDown(KEY_A));

		// a repeat of a key whose press was not seen does nothing
		input.PushKeyEvent(KEY_B, Input::KeyState::Repeated);
		CHECK_FALSE(input.GetKey(KEY_B));

		input.Update();
		input.ReleaseAllKeys();
		CHECK(input.GetKeyUp(KEY_A));
		CHECK(input.GetKeyUp(VK_LBUTTON));
		CHECK_FALSE(input.GetKeyUp(KEY_B));
		CHECK_FALSE(input.GetKey(KEY_A));
	}

	TEST_CASE("Keys out of range are ignored")
	{
		Input input;

		Press(input, 256);
		Press(input, 0xFFFF);

		CHECK_FALSE(input.GetKey(256));
		CHECK_FALSE(input.GetKeyDown(0xFFFF));
		CHECK_FALSE(input.GetKey(0));
	}

	TEST_CASE("Mouse movement and wheel are added up within a frame")
	{
		Input input;

		input.SetMousePosition({ 10, -20 });
		input.AddMouseDelta(3, -4);
		input.AddMouseDelta(2, 1);
		input.AddMouseWheel(1.0f);
		input.AddMouseWheel(0.25f);
		input.AddMouseWheelHorizontal(-0.5f);

		CHECK(input.GetMouseDelta().x == 5);
		CHECK(input.GetMouseDelta().y == -3);
		CHECK(input.GetMouseWheel() == doctest::Approx(1.25f));
		CHECK(input.GetMouseWheelHorizontal() == doctest::Approx(-0.5f));
		CHECK(input.GetMousePosition().x == 10);
		CHECK(input.GetMousePosition().y == -20);

		input.Update();
		CHECK(input.GetMouseDelta().x == 0);
		CHECK(input.GetPreviousMouseDelta().x == 5);
		CHECK(input.GetMouseWheel() == 0.0f);
		CHECK(input.GetMouseWheelHorizontal() == 0.0f);
		CHECK(input.GetMousePosition().x == 10);

		input.AddMouseDelta(100000, -100000);
		CHECK(input.GetMouseDelta().x == 32767);
		CHECK(input.GetMouseDelta().y == -32768);
	}

	TEST_CASE("Typed text is UTF-8 without control characters")
	{
		Input input;

		Type(input, { 'a', ' ', 0x017C, 0x65E5, 0x672C, 0xD55C, 0xAE00 });
		CHECK(input.GetTextInput() == "a \xC5\xBC\xE6\x97\xA5\xE6\x9C\xAC\xED\x95\x9C\xEA\xB8\x80");

		input.Update();
		CHECK(input.GetTextInput().empty());

		Type(input, { 0x08, 0x09, 0x0D, 0x1B, 0x7F, 0x85 });
		CHECK(input.GetTextInput().empty());

		// an emoji as a surrogate pair
		Type(input, { 0xD83D, 0xDE00 });
		CHECK(input.GetTextInput() == "\xF0\x9F\x98\x80");

		input.Update();
		Type(input, { 0xD83D });
		CHECK(input.GetTextInput().empty());

		input.Update();
		Type(input, { 0xDE00 });
		CHECK(input.GetTextInput() == "\xF0\x9F\x98\x80");

		// halves without a partner are dropped, also after the focus was lost
		input.Update();
		Type(input, { 0xDE00, 0xD83D, 'b', 0xDE00 });
		CHECK(input.GetTextInput() == "b");

		input.Update();
		Type(input, { 0xD83D });
		input.ReleaseAllKeys();
		Type(input, { 0xDE00 });
		CHECK(input.GetTextInput().empty());
	}

	TEST_CASE("Gamepad buttons have edges, for one pad and for all")
	{
		Input input;

		CHECK_FALSE(input.IsGamepadConnected());

		input.Update();
		input.SetGamepadReading(1, MakeReading({ GamepadButton::A }));

		CHECK(input.IsGamepadConnected());
		CHECK(input.IsGamepadConnected(1));
		CHECK_FALSE(input.IsGamepadConnected(0));
		CHECK(input.GetGamepadButtonDown(GamepadButton::A, 1));
		CHECK(input.GetGamepadButtonDown(GamepadButton::A));
		CHECK(input.GetGamepadButton(GamepadButton::A));
		CHECK_FALSE(input.GetGamepadButton(GamepadButton::A, 0));
		CHECK_FALSE(input.GetGamepadButton(GamepadButton::B));
		CHECK_FALSE(input.GetGamepadButton(GamepadButton::A, maxGamepads));

		input.Update();
		CHECK_FALSE(input.GetGamepadButtonDown(GamepadButton::A));
		CHECK(input.GetGamepadButton(GamepadButton::A, 1));

		// unplugged while held: one release
		input.SetGamepadReading(1, GamepadReading{});
		CHECK(input.GetGamepadButtonUp(GamepadButton::A, 1));
		CHECK(input.GetGamepadButtonUp(GamepadButton::A));
		CHECK_FALSE(input.GetGamepadButton(GamepadButton::A));
		CHECK_FALSE(input.IsGamepadConnected(1));

		input.Update();
		CHECK_FALSE(input.GetGamepadButtonUp(GamepadButton::A));
	}

	TEST_CASE("Dead zones are stretched over the rest of the range")
	{
		Input input;
		input.SetGamepadDeadZone(0.2f, 0.1f);

		GamepadReading reading = MakeReading();
		SetAxis(reading, GamepadAxis::LeftX, 0.12f);
		SetAxis(reading, GamepadAxis::LeftY, 0.12f); // together 0.17, inside the round dead zone
		SetAxis(reading, GamepadAxis::RightX, 0.6f);
		SetAxis(reading, GamepadAxis::LeftTrigger, 0.1f);
		SetAxis(reading, GamepadAxis::RightTrigger, 0.55f);
		input.SetGamepadReading(0, reading);

		CHECK(input.GetGamepadAxis(GamepadAxis::LeftX) == 0.0f);
		CHECK(input.GetGamepadAxis(GamepadAxis::LeftY) == 0.0f);
		CHECK(input.GetGamepadAxis(GamepadAxis::RightX) == doctest::Approx(0.5f));
		CHECK(input.GetGamepadAxis(GamepadAxis::LeftTrigger) == 0.0f);
		CHECK(input.GetGamepadAxis(GamepadAxis::RightTrigger) == doctest::Approx(0.5f));

		SetAxis(reading, GamepadAxis::RightX, -1.0f);
		SetAxis(reading, GamepadAxis::RightTrigger, 1.0f);
		input.SetGamepadReading(0, reading);

		CHECK(input.GetGamepadAxis(GamepadAxis::RightX) == doctest::Approx(-1.0f));
		CHECK(input.GetGamepadAxis(GamepadAxis::RightTrigger) == doctest::Approx(1.0f));

		// of all pads, the value with the largest size
		GamepadReading other = MakeReading();
		SetAxis(other, GamepadAxis::RightX, 0.6f);
		input.SetGamepadReading(2, other);

		CHECK(input.GetGamepadAxis(GamepadAxis::RightX) == doctest::Approx(-1.0f));
		CHECK(input.GetGamepadAxis(GamepadAxis::RightX, 2) == doctest::Approx(0.5f));
		CHECK(input.GetGamepadAxis(GamepadAxis::RightX, 3) == 0.0f);
	}

	TEST_CASE("Poller asks for missing pads once a second and stops vibration without focus")
	{
		FakePads pads;
		pads.readings[0] = MakeReading({ GamepadButton::A });

		Input input;
		std::chrono::steady_clock::time_point time{ std::chrono::seconds(10) };

		{
			GamepadPoller poller(std::make_unique<FakeBackend>(pads));

			input.SetGamepadVibration(0.5f, 0.0f);

			for (int frame = 0; frame < 200; frame++)
			{
				input.Update();
				poller.Poll(input, true, time);
				time += std::chrono::milliseconds(10);
			}

			CHECK(pads.readCounts[0] == 200);
			CHECK(pads.readCounts[1] == 2);
			CHECK(pads.readCounts[3] <= 2);
			CHECK(pads.low[0] == 0.5f);
			CHECK(pads.vibrationCounts[0] == 1);
			CHECK(pads.vibrationCounts[1] == 0);
			CHECK(input.GetGamepadButton(GamepadButton::A));

			input.Update();
			poller.Poll(input, false, time);

			CHECK(input.GetGamepadButtonUp(GamepadButton::A));
			CHECK(input.IsGamepadConnected(0));
			CHECK(pads.low[0] == 0.0f);

			input.Update();
			poller.Poll(input, true, time);

			CHECK(input.GetGamepadButtonDown(GamepadButton::A));
			CHECK(pads.low[0] == 0.5f);
		}

		// also at exit
		CHECK(pads.low[0] == 0.0f);
	}

	TEST_CASE("The gamepad backend reads all pads")
	{
		const std::unique_ptr<GamepadBackend> backend = GamepadBackend::Create();

		for (unsigned int index = 0; index < maxGamepads; index++)
		{
			const GamepadReading reading = backend->Read(index);

			for (const float value : reading.axes)
			{
				CHECK(value >= -1.0f);
				CHECK(value <= 1.0f);
			}
		}
	}

	TEST_CASE("Adaptive trigger effects are sent on change and cleared without focus or at exit")
	{
		FakePads pads;
		pads.readings[0] = MakeReading();
		pads.readings[0].type = GamepadType::DualSense;
		pads.readings[0].supportsAdaptiveTriggers = true;
		pads.readings[0].triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)] = { GamepadTriggerFeedbackState::Resisting, 0.4f, 0.5f, false };
		pads.readings[0].triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)] = { GamepadTriggerFeedbackState::Completed, 0.9f, 0.7f, true };

		Input input;
		input.SetGamepadDeadZone(0.2f, 0.5f);
		std::chrono::steady_clock::time_point time{ std::chrono::seconds(20) };

		const GamepadTriggerEffect weapon = GamepadTriggerEffect::Weapon(0.3f, 0.7f, 0.9f);
		const GamepadTriggerEffect feedback = GamepadTriggerEffect::Feedback(0.2f, 0.6f);

		{
			GamepadPoller poller(std::make_unique<FakeBackend>(pads));

			input.SetGamepadTriggerEffect(GamepadTrigger::Left, feedback);
			input.SetGamepadTriggerEffect(GamepadTrigger::Right, weapon);

			for (int frame = 0; frame < 5; frame++)
			{
				input.Update();
				poller.Poll(input, true, time);
				time += std::chrono::milliseconds(10);
			}

			CHECK(input.GetGamepadType(0) == GamepadType::DualSense);
			CHECK(input.GamepadSupportsAdaptiveTriggers(0));
			CHECK(input.GetGamepadTriggerPressure(GamepadTrigger::Left, 0) == doctest::Approx(0.4f));
			CHECK(input.GetGamepadTriggerPressure(GamepadTrigger::Right, 0) == doctest::Approx(0.9f));
			CHECK(input.GetGamepadTriggerFeedbackState(GamepadTrigger::Left, 0) == GamepadTriggerFeedbackState::Resisting);
			CHECK(input.GetGamepadTriggerFeedbackState(GamepadTrigger::Right, 0) == GamepadTriggerFeedbackState::Completed);
			CHECK(input.GetGamepadTriggerFeedbackState(GamepadTrigger::Right) == GamepadTriggerFeedbackState::Completed);
			CHECK(pads.leftTriggerEffect[0] == feedback);
			CHECK(pads.rightTriggerEffect[0] == weapon);
			CHECK(pads.triggerEffectCounts[0] == 1);

			// losing focus keeps type/capability and releases trigger resistance
			input.Update();
			poller.Poll(input, false, time);

			CHECK(input.GetGamepadType(0) == GamepadType::DualSense);
			CHECK(input.GamepadSupportsAdaptiveTriggers(0));
			CHECK(pads.leftTriggerEffect[0] == GamepadTriggerEffect::Off());
			CHECK(pads.rightTriggerEffect[0] == GamepadTriggerEffect::Off());

			// regaining focus restores the effects
			input.Update();
			poller.Poll(input, true, time);

			CHECK(pads.leftTriggerEffect[0] == feedback);
			CHECK(pads.rightTriggerEffect[0] == weapon);
		}

		// cleared at exit
		CHECK(pads.leftTriggerEffect[0] == GamepadTriggerEffect::Off());
		CHECK(pads.rightTriggerEffect[0] == GamepadTriggerEffect::Off());
	}

	TEST_CASE("DualSense device IDs and input reports are parsed correctly")
	{
		CHECK(DualSenseProtocol::GetDeviceType(DualSenseProtocol::vendorId, DualSenseProtocol::productIdDualSense) == GamepadType::DualSense);
		CHECK(DualSenseProtocol::GetDeviceType(DualSenseProtocol::vendorId, DualSenseProtocol::productIdDualSenseEdge) == GamepadType::DualSenseEdge);
		CHECK_FALSE(DualSenseProtocol::GetDeviceType(0x045E, 0x028E).has_value());

		const GamepadTriggerEffect leftEffect = GamepadTriggerEffect::Feedback(0.2f, 0.8f);
		const GamepadTriggerEffect rightEffect = GamepadTriggerEffect::Weapon(0.3f, 0.7f, 1.0f);

		// USB input report 0x01
		std::array<uint8_t, DualSenseProtocol::usbInputReportSize> usbReport = {};
		usbReport[0] = DualSenseProtocol::usbInputReportId;
		usbReport[1] = 255; // left X right
		usbReport[2] = 0;   // left Y up (inverted)
		usbReport[3] = 0;   // right X left
		usbReport[4] = 255; // right Y down (inverted)
		usbReport[5] = 128; // L2 analog
		usbReport[6] = 255; // R2 analog
		usbReport[8] = 0x20 | 0x01; // Cross (A) + D-pad NE (Up + Right)
		usbReport[9] = 0x02 | 0x08 | 0x20 | 0x40; // R1 + R2 digital + Options (Start) + L3
		usbReport[42] = static_cast<uint8_t>((2u << 4) | 6u); // R2 Completed, stop 6/9
		usbReport[43] = static_cast<uint8_t>((1u << 4) | 3u); // L2 Resisting, stop 3/9

		GamepadReading usbReading = {};
		REQUIRE(DualSenseProtocol::ParseInputReport(usbReport.data(), usbReport.size(), false, GamepadType::DualSense, leftEffect, rightEffect, usbReading));
		CHECK(usbReading.isConnected);
		CHECK(usbReading.type == GamepadType::DualSense);
		CHECK(usbReading.supportsAdaptiveTriggers);
		CHECK(usbReading.axes[static_cast<size_t>(GamepadAxis::LeftX)] == doctest::Approx(1.0f));
		CHECK(usbReading.axes[static_cast<size_t>(GamepadAxis::LeftY)] == doctest::Approx(1.0f));
		CHECK(usbReading.axes[static_cast<size_t>(GamepadAxis::RightX)] == doctest::Approx(-1.0f));
		CHECK(usbReading.axes[static_cast<size_t>(GamepadAxis::RightY)] == doctest::Approx(-1.0f));
		CHECK(usbReading.axes[static_cast<size_t>(GamepadAxis::LeftTrigger)] == doctest::Approx(128.0f / 255.0f));
		CHECK(usbReading.axes[static_cast<size_t>(GamepadAxis::RightTrigger)] == doctest::Approx(1.0f));
		CHECK(usbReading.buttons[static_cast<size_t>(GamepadButton::A)]);
		CHECK(usbReading.buttons[static_cast<size_t>(GamepadButton::Up)]);
		CHECK(usbReading.buttons[static_cast<size_t>(GamepadButton::Right)]);
		CHECK_FALSE(usbReading.buttons[static_cast<size_t>(GamepadButton::Down)]);
		CHECK(usbReading.buttons[static_cast<size_t>(GamepadButton::RightShoulder)]);
		CHECK(usbReading.buttons[static_cast<size_t>(GamepadButton::Start)]);
		CHECK(usbReading.buttons[static_cast<size_t>(GamepadButton::LeftStick)]);
		CHECK(usbReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)].state == GamepadTriggerFeedbackState::Resisting);
		CHECK(usbReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)].stopPosition == doctest::Approx(3.0f / 9.0f));
		CHECK(usbReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)].state == GamepadTriggerFeedbackState::Completed);
		CHECK(usbReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)].stopPosition == doctest::Approx(6.0f / 9.0f));
		CHECK(usbReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)].isPressed);

		// Bluetooth extended input report 0x31 (common payload shifted by +1 byte for seq_tag)
		std::array<uint8_t, DualSenseProtocol::btInputReportSize> btReport = {};
		btReport[0] = DualSenseProtocol::btInputReportId;
		btReport[1] = 0x10; // seq_tag
		btReport[6] = 200; // L2 analog
		btReport[9] = 0x80; // Triangle (Y)
		btReport[44] = static_cast<uint8_t>((1u << 4) | 4u); // L2 Resisting, stop 4/9

		GamepadReading btReading = {};
		REQUIRE(DualSenseProtocol::ParseInputReport(btReport.data(), btReport.size(), true, GamepadType::DualSenseEdge, leftEffect, GamepadTriggerEffect::Off(), btReading));
		CHECK(btReading.type == GamepadType::DualSenseEdge);
		CHECK(btReading.supportsAdaptiveTriggers);
		CHECK(btReading.axes[static_cast<size_t>(GamepadAxis::LeftTrigger)] == doctest::Approx(200.0f / 255.0f));
		CHECK(btReading.buttons[static_cast<size_t>(GamepadButton::Y)]);
		CHECK(btReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Left)].state == GamepadTriggerFeedbackState::Resisting);
		CHECK(btReading.triggerFeedback[static_cast<size_t>(GamepadTrigger::Right)].state == GamepadTriggerFeedbackState::Inactive);

		// Bluetooth basic fallback report 0x01
		std::array<uint8_t, DualSenseProtocol::btBasicInputReportSize> btBasic = {};
		btBasic[0] = DualSenseProtocol::btBasicInputReportId;
		btBasic[5] = 0x10 | 0x08; // Square (X) + D-pad released
		btBasic[6] = 0x04; // L2 digital

		GamepadReading basicReading = {};
		REQUIRE(DualSenseProtocol::ParseInputReport(btBasic.data(), btBasic.size(), true, GamepadType::DualSense, leftEffect, rightEffect, basicReading));
		CHECK_FALSE(basicReading.supportsAdaptiveTriggers);
		CHECK(basicReading.buttons[static_cast<size_t>(GamepadButton::X)]);
		CHECK(basicReading.axes[static_cast<size_t>(GamepadAxis::LeftTrigger)] == doctest::Approx(1.0f));
		CHECK(basicReading.axes[static_cast<size_t>(GamepadAxis::RightTrigger)] == doctest::Approx(0.0f));
	}

	TEST_CASE("DualSense output reports encode rumble, adaptive triggers and Bluetooth CRC32")
	{
		const GamepadTriggerEffect leftEffect = GamepadTriggerEffect::Feedback(0.0f, 0.5f);
		const GamepadTriggerEffect rightEffect = GamepadTriggerEffect::Weapon(0.3f, 0.7f, 1.0f);

		// USB output report 0x02
		std::array<uint8_t, DualSenseProtocol::usbOutputReportSize> usbOut = {};
		REQUIRE(DualSenseProtocol::BuildOutputReport(false, 0, 0.5f, 1.0f, leftEffect, rightEffect, usbOut.data(), usbOut.size()) == DualSenseProtocol::usbOutputReportSize);
		CHECK(usbOut[0] == DualSenseProtocol::usbOutputReportId);
		CHECK((usbOut[1] & 0x0F) == 0x0F);
		CHECK(usbOut[3] == 255); // high frequency (right motor)
		CHECK(usbOut[4] == 128); // low frequency (left motor)
		CHECK(usbOut[11] == DualSenseProtocol::triggerModeWeapon);
		CHECK(usbOut[14] == 7); // strength 8 -> value 7
		CHECK(usbOut[22] == DualSenseProtocol::triggerModeFeedback);

		// zero strength encodes as Off
		uint8_t mode = 0;
		std::array<uint8_t, 10> params = {};
		DualSenseProtocol::EncodeTriggerEffect(GamepadTriggerEffect::Feedback(0.2f, 0.0f), mode, params);
		CHECK(mode == DualSenseProtocol::triggerModeOff);

		// vibration encodes mode 0x26 and frequency in params[8]
		DualSenseProtocol::EncodeTriggerEffect(GamepadTriggerEffect::Vibration(0.0f, 0.75f, 40.0f), mode, params);
		CHECK(mode == DualSenseProtocol::triggerModeVibration);
		CHECK(params[8] == 40);

		// Bluetooth output report 0x31
		std::array<uint8_t, DualSenseProtocol::btOutputReportSize> btOut = {};
		REQUIRE(DualSenseProtocol::BuildOutputReport(true, 5, 0.25f, 0.75f, leftEffect, rightEffect, btOut.data(), btOut.size()) == DualSenseProtocol::btOutputReportSize);
		CHECK(btOut[0] == DualSenseProtocol::btOutputReportId);
		CHECK(btOut[1] == (5u << 4));
		CHECK(btOut[2] == DualSenseProtocol::btOutputTag);
		CHECK(btOut[3] == 0x0F);
		CHECK(btOut[13] == DualSenseProtocol::triggerModeWeapon);
		CHECK(btOut[24] == DualSenseProtocol::triggerModeFeedback);

		const uint32_t expectedCrc = DualSenseProtocol::ComputeOutputCrc32(btOut.data(), btOut.size() - 4);
		const uint32_t storedCrc = static_cast<uint32_t>(btOut[74])
			| (static_cast<uint32_t>(btOut[75]) << 8)
			| (static_cast<uint32_t>(btOut[76]) << 16)
			| (static_cast<uint32_t>(btOut[77]) << 24);
		CHECK(storedCrc == expectedCrc);
	}

	TEST_CASE("Actions follow their bindings")
	{
		Input input;
		InputActionMap actions;

		actions.AddAction("jump", { InputBinding::Key(VK_SPACE), InputBinding::Button(GamepadButton::A) });
		actions.AddAction("move", { InputBinding::Key('D'), InputBinding::Key('A', -1.0f), InputBinding::Axis(GamepadAxis::LeftX) });

		input.Update();
		Press(input, VK_SPACE);
		CHECK(actions.IsPressed(input, "jump"));
		CHECK(actions.IsHeld(input, "jump"));
		CHECK_FALSE(actions.IsReleased(input, "jump"));
		CHECK(actions.GetValue(input, "jump") == 1.0f);

		// a second binding while the first one is held is not a new press
		input.Update();
		input.SetGamepadReading(0, MakeReading({ GamepadButton::A }));
		CHECK_FALSE(actions.IsPressed(input, "jump"));
		CHECK(actions.IsHeld(input, "jump"));
		CHECK(actions.GetValue(input, "jump") == 1.0f);

		// and releasing one of two is not a release
		input.Update();
		Release(input, VK_SPACE);
		CHECK_FALSE(actions.IsReleased(input, "jump"));

		input.Update();
		input.SetGamepadReading(0, MakeReading());
		CHECK(actions.IsReleased(input, "jump"));
		CHECK_FALSE(actions.IsHeld(input, "jump"));

		// a tap within one frame
		input.Update();
		Press(input, VK_SPACE);
		Release(input, VK_SPACE);
		CHECK(actions.IsPressed(input, "jump"));
		CHECK(actions.IsReleased(input, "jump"));

		input.Update();
		CHECK_FALSE(actions.IsPressed(input, "jump"));
		CHECK_FALSE(actions.IsReleased(input, "jump"));

		// the sum is clamped
		GamepadReading reading = MakeReading();
		SetAxis(reading, GamepadAxis::LeftX, 1.0f);
		input.SetGamepadReading(0, reading);
		Press(input, 'D');
		CHECK(actions.GetValue(input, "move") == 1.0f);

		input.SetGamepadReading(0, MakeReading());
		Release(input, 'D');
		input.Update();
		Press(input, 'A');
		CHECK(actions.GetValue(input, "move") == -1.0f);
		CHECK(actions.IsHeld(input, "move"));
		CHECK(actions.IsPressed(input, "move"));
	}

	TEST_CASE("Mouse movement and wheel are not clamped")
	{
		Input input;
		InputActionMap actions;

		actions.AddAction("look", { InputBinding::Key('L'), InputBinding::MouseX(0.5f), InputBinding::MouseY(-1.0f) });
		actions.AddAction("next", { InputBinding::Wheel() });
		actions.AddAction("side", { InputBinding::HorizontalWheel(-1.0f) });

		Press(input, 'L');
		input.AddMouseDelta(10, 2);
		CHECK(actions.GetValue(input, "look") == doctest::Approx(4.0f));

		input.Update();
		input.AddMouseWheel(2.0f);
		CHECK(actions.GetValue(input, "next") == 2.0f);
		CHECK(actions.IsPressed(input, "next"));
		CHECK(actions.IsReleased(input, "next"));
		CHECK(actions.GetValue(input, "side") == 0.0f);

		// every turn is a new press
		input.Update();
		input.AddMouseWheel(1.0f);
		input.AddMouseWheelHorizontal(1.0f);
		CHECK(actions.IsPressed(input, "next"));
		CHECK(actions.GetValue(input, "side") == -1.0f);
	}

	TEST_CASE("Actions use the chosen gamepad")
	{
		Input input;
		InputActionMap actions;
		actions.AddAction("fire", { InputBinding::Button(GamepadButton::X) });

		input.SetGamepadReading(2, MakeReading({ GamepadButton::X }));
		CHECK(actions.IsHeld(input, "fire"));

		actions.SetGamepad(0);
		CHECK_FALSE(actions.IsHeld(input, "fire"));

		actions.SetGamepad(2);
		CHECK(actions.IsPressed(input, "fire"));
	}

	TEST_CASE("Captured devices and disabled maps read as neutral")
	{
		Input input;
		InputActionMap actions;
		actions.AddAction("key", { InputBinding::Key('W') });
		actions.AddAction("mouse", { InputBinding::Key(VK_LBUTTON), InputBinding::MouseX(), InputBinding::Wheel() });
		actions.AddAction("pad", { InputBinding::Button(GamepadButton::A) });

		Press(input, 'W');
		Press(input, VK_LBUTTON);
		input.SetGamepadReading(0, MakeReading({ GamepadButton::A }));

		input.Update();
		input.SetKeyboardCaptured(true);
		input.AddMouseDelta(5, 0);

		CHECK(input.GetKey('W'));
		CHECK_FALSE(actions.IsHeld(input, "key"));
		CHECK(actions.IsReleased(input, "key"));
		CHECK(actions.IsHeld(input, "mouse"));
		CHECK(actions.IsHeld(input, "pad"));

		input.Update();
		CHECK_FALSE(actions.IsReleased(input, "key"));

		input.SetMouseCaptured(true);
		input.AddMouseDelta(5, 0);
		input.AddMouseWheel(1.0f);
		CHECK(actions.GetValue(input, "mouse") == 0.0f);
		CHECK(actions.IsHeld(input, "pad"));

		input.Update();
		input.SetKeyboardCaptured(false);
		input.SetMouseCaptured(false);

		actions.SetEnabled(false);
		CHECK(actions.GetValue(input, "key") == 0.0f);
		CHECK_FALSE(actions.IsHeld(input, "pad"));
		CHECK_FALSE(actions.IsReleased(input, "pad"));

		actions.SetEnabled(true);
		CHECK(actions.IsHeld(input, "key"));
		CHECK(actions.IsHeld(input, "pad"));
	}

	TEST_CASE("Bindings can be changed, reset, saved and loaded")
	{
		InputActionMap actions;
		actions.AddAction("Move forward", { InputBinding::Key('W'), InputBinding::Axis(GamepadAxis::LeftY) });
		actions.AddAction("a=b", { InputBinding::MouseX(0.1f) });
		actions.AddAction("unbound", {});

		CHECK_THROWS(actions.AddAction("unbound", {}));
		CHECK_THROWS(actions.AddAction("", {}));
		CHECK_THROWS(actions.AddAction("two\nlines", {}));
		CHECK_THROWS(actions.GetBindings("nothing"));
		CHECK_THROWS(actions.SetBindings("nothing", {}));
		CHECK(actions.GetActionNames() == std::vector<std::string>{ "Move forward", "a=b", "unbound" });

		actions.SetBindings("Move forward", { InputBinding::Key(VK_UP, -0.25f), InputBinding::HorizontalWheel() });

		const std::string saved = actions.Save();

		InputActionMap loaded;
		loaded.AddAction("Move forward", { InputBinding::Key('W') });
		loaded.AddAction("a=b", {});
		loaded.AddAction("unbound", { InputBinding::Key('U') });
		loaded.Load(saved);

		for (const std::string& name : actions.GetActionNames())
			CHECK(loaded.GetBindings(name) == actions.GetBindings(name));

		CHECK(loaded.Save() == saved);

		loaded.ResetBindings("Move forward");
		CHECK(loaded.GetBindings("Move forward") == std::vector<InputBinding>{ InputBinding::Key('W') });
		loaded.ResetAllBindings();
		CHECK(loaded.GetBindings("unbound") == std::vector<InputBinding>{ InputBinding::Key('U') });

		const std::string before = loaded.Save();

		loaded.Load("");
		loaded.Load("unknown=key:65:1\nno separator\nunbound=key:65\nunbound=key:999:1\nunbound=knob:1:1\n"
			"unbound=key:65:1x\nunbound=key:65:1 broken\nunbound=padButton:14:1\nunbound=key:65:nan\n=\n\n");
		CHECK(loaded.Save() == before);

		// windows line ends, and actions which aren't in the text stay
		loaded.Load("unbound=key:65:1\r\n");
		CHECK(loaded.GetBindings("unbound") == std::vector<InputBinding>{ InputBinding::Key('A') });
		CHECK(loaded.GetBindings("Move forward") == std::vector<InputBinding>{ InputBinding::Key('W') });
	}

	TEST_CASE("The pressed binding is found for rebinding")
	{
		Input input;
		InputActionMap actions;

		CHECK_FALSE(actions.FindPressedBinding(input));

		input.AddMouseDelta(10, 10);
		CHECK_FALSE(actions.FindPressedBinding(input));

		Press(input, 'K');
		CHECK(actions.FindPressedBinding(input) == InputBinding::Key('K'));

		input.SetKeyboardCaptured(true);
		CHECK_FALSE(actions.FindPressedBinding(input));

		Press(input, VK_RBUTTON);
		CHECK(actions.FindPressedBinding(input) == InputBinding::Key(VK_RBUTTON));

		input.SetMouseCaptured(true);
		CHECK_FALSE(actions.FindPressedBinding(input));

		input.SetKeyboardCaptured(false);
		input.SetMouseCaptured(false);

		input.Update();
		CHECK_FALSE(actions.FindPressedBinding(input));

		input.AddMouseWheel(-1.0f);
		CHECK(actions.FindPressedBinding(input) == InputBinding::Wheel(-1.0f));

		input.Update();
		input.SetGamepadReading(0, MakeReading({ GamepadButton::Start }));
		CHECK(actions.FindPressedBinding(input) == InputBinding::Button(GamepadButton::Start));

		input.Update();
		CHECK_FALSE(actions.FindPressedBinding(input));

		GamepadReading reading = MakeReading();
		SetAxis(reading, GamepadAxis::LeftY, -0.9f);
		input.SetGamepadReading(0, reading);
		CHECK(actions.FindPressedBinding(input) == InputBinding::Axis(GamepadAxis::LeftY, -1.0f));

		input.Update();
		CHECK_FALSE(actions.FindPressedBinding(input));
	}

	TEST_CASE("Bindings have names")
	{
		CHECK(GetBindingName(InputBinding::Key(VK_LBUTTON)) == "Left mouse button");
		CHECK(GetBindingName(InputBinding::Button(GamepadButton::A)) == "Gamepad A");
		CHECK(GetBindingName(InputBinding::Axis(GamepadAxis::RightTrigger)) == "Right trigger");
		CHECK_FALSE(GetBindingName(InputBinding::Key('W')).empty());

		// extended keys don't get the names of the numpad keys
		CHECK(GetBindingName(InputBinding::Key(VK_UP)) != GetBindingName(InputBinding::Key(VK_NUMPAD8)));
		CHECK(GetBindingName(InputBinding::Key(VK_UP)).find("Num") == std::string::npos);
		CHECK(GetBindingName(InputBinding::Key(VK_INSERT)).find("Num") == std::string::npos);
	}
}
