#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include "LauncherView.h"

#include <exception>

// the window which opens when Sandbox.exe gets no argument. A sample runs in a process of its own, so that nothing of
// one sample is left for the next one and the launcher needs no graphics device of the engine
class LauncherWindow
{
public:
	LauncherWindow();
	LauncherWindow(const LauncherWindow&) = delete;
	~LauncherWindow();

public:
	LauncherWindow& operator=(const LauncherWindow&) = delete;

	// until the window is closed, returns the exit code of the program
	int Run();

private: // window
	static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
	LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

	void CreateLauncherWindow();
	void PlaceWindow();
	void LimitSize(MINMAXINFO& info) const;
	void OnResize();
	void Paint();
	void RethrowException();

private: // input
	void OnKeyDown(WPARAM key, bool isRepeated);
	void OnMouseMove(POINT position);
	void OnMouseLeave();
	void OnMouseDown(POINT position);
	void OnMouseUp(POINT position);
	void OnWheel(int delta);
	std::optional<size_t> HitTest(POINT position) const;

	// the only highlighted card, by mouse or keyboard
	void Select(std::optional<size_t> index);
	void SelectByKeyboard(size_t index);

private: // animation
	void StartAnimation();
	void Advance();

private: // sample
	void StartSample(size_t index);
	void OnSampleEnded();

private:
	LauncherView m_view;
	HWND m_window = nullptr;
	unsigned int m_dpi = 96;
	std::exception_ptr m_exception; // thrown inside of the window procedure, which can't pass it on

	std::vector<float> m_hover; // 0..1 of each card
	std::vector<float> m_press;
	float m_scroll = 0.0f;
	float m_scrollTarget = 0.0f;
	bool m_isAnimating = false;
	std::chrono::steady_clock::time_point m_lastFrame;

	std::optional<size_t> m_selected;
	std::optional<size_t> m_pressed;
	std::optional<POINT> m_mouse; // in client pixels, empty outside of the window
	bool m_followsMouse = false; // false after keyboard input, so a resting mouse doesn't take the selection back

	Microsoft::WRL::Wrappers::HandleT<Microsoft::WRL::Wrappers::HandleTraits::HANDLENullTraits> m_process; // of the running sample
	std::wstring m_runningArgument;
	std::wstring m_status;
};

// opens the launcher and shows errors, returns the exit code of the program
int RunLauncher();
