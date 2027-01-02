#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"

class Graphics;
class CommandList;
class ImguiManager;

class ImguiLayer
{
public:
	void Initialize(Graphics& graphics);

	void Render();

	void Draw(Graphics& graphics, CommandList* commandList);

	void ToggleCaptureInput(bool captureInput);

	// of the two above and below to ImGui, by the engine before each frame
	void ApplySettings();

	void ToggleVisibility(bool newVisibility);

	void ToggleDemoVisibility(bool newDemoVisibility);

	void DrawDemoWindow();

	// for tests which post mouse messages to the window: ImGui then only takes those which have the mark in their
	// wParam, whatever the real mouse does meanwhile
	static constexpr WPARAM postedMouseMark = 0x4000;
	void SetPostedInput(bool isPosted);

	bool IsDemoVisible() const;

	bool IsVisible() const;

public: // layout
	// where ImGui keeps the places of windows, "imgui.ini" in the working directory by default. For a program which must
	// not share it, such as an editor. Has to be set before the first frame
	void SetIniFile(std::string path);

public: // docking, off unless an application asks for it. Windows stay inside of the window of the application
	// windows can be dropped into each other and against the sides of the window
	void SetDocking(bool isEnabled);
	bool IsDockingEnabled() const;

	// once per frame before the windows, which Application does: a space over the whole window to dock into. Its middle
	// stays empty until something is dropped there, shows the scene and leaves it the mouse. Returns its ImGuiID,
	// 0 without docking
	unsigned int DrawDockSpace();

	// of the last DrawDockSpace, for a first layout of an application with the dock builder of ImGui
	unsigned int GetDockSpaceId() const;

private:
	void GetImguiCommands(Graphics& graphics, ID3D12GraphicsCommandList* pDirectCommandList);

private:
	ImguiManager* m_imguiManager = nullptr;
	bool m_isVisible = true;
	bool m_isDemoVisible = false;
	bool m_isInputCaptured = true;
	bool m_isDockingEnabled = false;
	unsigned int m_dockSpaceId = 0;
	std::string m_iniFile; // empty: the one of ImGui
};