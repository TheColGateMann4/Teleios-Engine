#pragma once
#include "Includes/CppIncludes.h"
#include "Error/ErrorHandler.h"
#include "Graphics/Core/Graphics.h"
#include "Input.h"
#include "Gamepad.h"

class Window
{
	using WindowMessageCallback = std::function<bool(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)>;

public:
	Window(UINT32 width, UINT32 height, const char* name);
	~Window();
	Window(const Window&) = delete;
	Window& operator= (const Window&) = delete;

public:
	HWND GetHWnd() const noexcept;
	BOOL HandleMessages();
	// reads the gamepads into input and applies their vibration, once per frame
	void PollGamepads();

	void SetFunctionCallback(WindowMessageCallback callback);
	// asked when the user closes the window: false keeps it open, such as to ask about unsaved changes
	void SetCloseHandler(std::function<bool()> handler);
	// of the input method (WM_IME_*), after the one above. Returns true if the message is used up
	void SetImeCallback(WindowMessageCallback callback);

public:
	unsigned int GetWidth() const;
	unsigned int GetHeight() const;

	bool IsMinimized() const;

	// borderless over the whole monitor the window is on. The new size arrives through ConsumeResize
	void SetFullscreen(bool fullscreen);
	bool IsFullscreen() const;

	// true once after the client area got a new size
	bool ConsumeResize(unsigned int& width, unsigned int& height);

public:
	void LockCursor(bool lock, bool updateStatus = true);
	void ShowCursor(bool show, bool updateStatus = true);

	bool GetCursorVisibility() const;
	bool GetCursorLocked() const;

private:
	void OnFocusGain();
	void OnLFocusLose();

	// the mouse is captured while any button is held, otherwise a release outside of the window is lost
	void PushMouseButton(HWND hWnd, unsigned short button, bool isDown);
	bool IsAnyMouseButtonHeld() const;
	void ReleaseMouseButtons();

	void CoverMonitor();
	// size of the whole window with a client area of the given size, at the DPI of its monitor
	SIZE GetWindowSize(HWND hWnd, unsigned int clientWidth, unsigned int clientHeight) const;

private:
	class WindowClass
	{
	public:
		WindowClass(const char* windowClassName) noexcept;
		~WindowClass();
		WindowClass(const WindowClass&) = delete;
		WindowClass& operator= (const WindowClass&) = delete;

	public:
		const wchar_t* GetName() const noexcept;
		HINSTANCE GetInstance()const noexcept;

	private:
		std::wstring m_name;
		HINSTANCE m_hInstance;
	};

private:
	static LRESULT WINAPI HandleStartMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
	static LRESULT WINAPI MessageHub(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;
	LRESULT HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;

private:
	WindowClass m_windowClass;
	HWND m_hWnd;
	unsigned int m_width;
	unsigned int m_height;

	bool m_minimized = false;
	bool m_resizePending = false;

	// the window as it was before it became fullscreen
	bool m_fullscreen = false;
	DWORD m_windowedStyle = 0;
	WINDOWPLACEMENT m_windowedPlacement = {};

	bool m_focused = false;
	bool m_lockCursor = false;
	bool m_showCursor = true;
	std::optional<WindowMessageCallback> optMessageCallback = {};
	WindowMessageCallback m_imeCallback;
	std::function<bool()> m_closeHandler;
	GamepadPoller m_gamepads;

public:
	Input input;
};