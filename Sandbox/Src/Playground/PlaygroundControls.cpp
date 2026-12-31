#include "PlaygroundControls.h"

#include "System/Window.h"
#include "Graphics/Imgui/ImguiLayer.h"
#include "Macros/KeyMacros.h"

#include <imgui.h>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
	// in the working directory, which is under Build
	constexpr const char* bindingsFile = "playground-bindings.txt";

	bool IsOfGamepad(const InputBinding& binding)
	{
		return binding.device == InputDevice::GamepadButton || binding.device == InputDevice::GamepadAxis;
	}
}

PlaygroundControls::PlaygroundControls()
{
	walking.AddAction("Walk forward", { InputBinding::Key(KEY_W), InputBinding::Axis(GamepadAxis::LeftY) });
	walking.AddAction("Walk back", { InputBinding::Key(KEY_S), InputBinding::Axis(GamepadAxis::LeftY, -1.0f) });
	walking.AddAction("Walk left", { InputBinding::Key(KEY_A), InputBinding::Axis(GamepadAxis::LeftX, -1.0f) });
	walking.AddAction("Walk right", { InputBinding::Key(KEY_D), InputBinding::Axis(GamepadAxis::LeftX) });
	walking.AddAction("Jump", { InputBinding::Key(VK_SPACE), InputBinding::Button(GamepadButton::A) });
	walking.AddAction("Run", { InputBinding::Key(VK_SHIFT), InputBinding::Button(GamepadButton::LeftStick), InputBinding::Axis(GamepadAxis::RightTrigger) });

	driving.AddAction("Accelerate", { InputBinding::Key(KEY_W), InputBinding::Axis(GamepadAxis::RightTrigger) });
	driving.AddAction("Reverse", { InputBinding::Key(KEY_S), InputBinding::Axis(GamepadAxis::LeftTrigger) });
	driving.AddAction("Steer left", { InputBinding::Key(KEY_A), InputBinding::Axis(GamepadAxis::LeftX, -1.0f) });
	driving.AddAction("Steer right", { InputBinding::Key(KEY_D), InputBinding::Axis(GamepadAxis::LeftX) });
	driving.AddAction("Brake", { InputBinding::Key(VK_SPACE), InputBinding::Button(GamepadButton::A) });

	common.AddAction("Look left", { InputBinding::Axis(GamepadAxis::RightX, -1.0f) });
	common.AddAction("Look right", { InputBinding::Axis(GamepadAxis::RightX) });
	common.AddAction("Look up", { InputBinding::Axis(GamepadAxis::RightY) });
	common.AddAction("Look down", { InputBinding::Axis(GamepadAxis::RightY, -1.0f) });
	common.AddAction("Zoom in", { InputBinding::Button(GamepadButton::Up) });
	common.AddAction("Zoom out", { InputBinding::Button(GamepadButton::Down) });
	common.AddAction("Enter or leave vehicle", { InputBinding::Key(KEY_F), InputBinding::Button(GamepadButton::Y) });
	common.AddAction("Reset", { InputBinding::Key(KEY_R), InputBinding::Button(GamepadButton::Back) });
	common.AddAction("Fullscreen", { InputBinding::Key(VK_F11), InputBinding::Button(GamepadButton::Start) });

	mouse.AddAction("Mouse look X", { InputBinding::MouseX() });
	mouse.AddAction("Mouse look Y", { InputBinding::MouseY() });
	mouse.AddAction("Mouse zoom", { InputBinding::Wheel() });

	std::ifstream file(bindingsFile, std::ios::binary);

	if (file)
	{
		std::ostringstream text;
		text << file.rdbuf();

		// names are unique across the maps, so each one takes its own lines
		for (InputActionMap* map : { &walking, &driving, &common })
			map->Load(text.str());
	}
}

bool PlaygroundControls::UpdateRebinding(Window& window, ImguiLayer& imguiLayer)
{
	if (m_pRebindingMap == nullptr)
		return false;

	if (window.input.GetKeyDown(VK_ESCAPE))
	{
		// the application has already toggled the mouse look with this key, toggled back here
		window.LockCursor(!window.GetCursorLocked());
		window.ShowCursor(!window.GetCursorVisibility());
		imguiLayer.ToggleCaptureInput(!window.GetCursorLocked());

		m_pRebindingMap = nullptr;
		return true;
	}

	const std::optional<InputBinding> pressed = m_pRebindingMap->FindPressedBinding(window.input);

	if (!pressed)
		return true;

	// replaces the bindings of the same kind of device, so keyboard and gamepad are changed on their own
	std::vector<InputBinding> bindings = m_pRebindingMap->GetBindings(m_rebindingAction);
	std::erase_if(bindings, [&](const InputBinding& binding) { return IsOfGamepad(binding) == IsOfGamepad(*pressed); });
	bindings.push_back(*pressed);

	m_pRebindingMap->SetBindings(m_rebindingAction, std::move(bindings));
	m_pRebindingMap = nullptr;
	Save();

	return true;
}

void PlaygroundControls::DrawBindings()
{
	ImGui::TextWrapped("Click an action, then press a key, button or stick. Escape cancels.");

	DrawBindings("On foot", walking);
	DrawBindings("Driving", driving);
	DrawBindings("Always", common);

	if (ImGui::Button("Reset to defaults"))
	{
		walking.ResetAllBindings();
		driving.ResetAllBindings();
		common.ResetAllBindings();
		m_pRebindingMap = nullptr;
		Save();
	}
}

void PlaygroundControls::DrawBindings(const char* title, InputActionMap& map)
{
	ImGui::SeparatorText(title);

	for (const std::string& name : map.GetActionNames())
	{
		if (ImGui::Button(name.c_str(), ImVec2(170.0f, 0.0f)))
		{
			m_pRebindingMap = &map;
			m_rebindingAction = name;
		}

		ImGui::SameLine();

		if (m_pRebindingMap == &map && m_rebindingAction == name)
		{
			ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.2f, 1.0f), "press something...");
			continue;
		}

		std::string keys;

		for (const InputBinding& binding : map.GetBindings(name))
			keys += (keys.empty() ? "" : ", ") + GetBindingName(binding);

		ImGui::TextUnformatted(keys.c_str());
	}
}

void PlaygroundControls::Save() const
{
	std::ofstream file(bindingsFile, std::ios::binary | std::ios::trunc);

	file << walking.Save() << driving.Save() << common.Save();
}
