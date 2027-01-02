#include "Window.h"
#include "Macros/ErrorMacros.h"
#include "Macros/KeyMacros.h"
//#include "resource.h" 
#include "hidusage.h"

namespace
{
	constexpr DWORD windowStyle = WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_THICKFRAME;

	// smallest size of the client area the window can be dragged to
	constexpr LONG minClientWidth = 320;
	constexpr LONG minClientHeight = 240;

	constexpr unsigned short mouseButtons[] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2 };

	std::wstring ToUtf16(const char* text)
	{
		// includes the terminating zero
		const int size = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);

		if (size == 0)
			return {};

		std::wstring result(static_cast<size_t>(size), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text, -1, result.data(), size);
		result.pop_back();

		return result;
	}
}

/*
		Window
*/

Window::Window(UINT32 width, UINT32 height, const char* name)
	:
	m_windowClass(name),
	m_width(width),
	m_height(height),
	m_gamepads(GamepadBackend::Create())
{
	// sizes are real pixels of the monitor, otherwise fullscreen is scaled by Windows. Stays set for this thread
	if (SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) == nullptr)
		THROW_LAST_ERROR;

	// Window initialization
	{
		RECT rWindow = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };

		// the monitor of the window isn't known before it is created
		if (AdjustWindowRectExForDpi(&rWindow, windowStyle, FALSE, 0, GetDpiForSystem()) == 0)
			THROW_LAST_ERROR;

		this->m_hWnd = CreateWindowExW(
			0,
			m_windowClass.GetName(),
			ToUtf16(name).c_str(),
			windowStyle,
			CW_USEDEFAULT, CW_USEDEFAULT, // position X-Y 
			rWindow.right - rWindow.left, rWindow.bottom - rWindow.top, //size width-height
			NULL,
			NULL,
			m_windowClass.GetInstance(),
			this
		);

		if (this->m_hWnd == NULL)
			THROW_LAST_ERROR;

		if (GetDpiForWindow(m_hWnd) != GetDpiForSystem())
		{
			const SIZE size = GetWindowSize(m_hWnd, width, height);

			if (SetWindowPos(m_hWnd, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) == 0)
				THROW_LAST_ERROR;
		}

		ShowWindow(m_hWnd, SW_SHOW);
	}

	// regitering for raw input notifications
	{
		RAWINPUTDEVICE rawInputDevice = {};
		rawInputDevice.usUsagePage = HID_USAGE_PAGE_GENERIC;
		rawInputDevice.usUsage = HID_USAGE_GENERIC_MOUSE;
		rawInputDevice.dwFlags = NULL; // RIDEV_NOLEGACY | RIDEV_CAPTUREMOUSE // could make use of these two flags that make mouse ignore everything
		rawInputDevice.hwndTarget = m_hWnd;

		if (RegisterRawInputDevices(&rawInputDevice, 1, sizeof(rawInputDevice)) == NULL)
			THROW_LAST_ERROR;
	}
}

Window::~Window()
{
	DestroyWindow(m_hWnd);
}

HWND Window::GetHWnd() const noexcept
{
	return m_hWnd;
}

BOOL Window::HandleMessages()
{
	MSG msg;

	while (PeekMessageW(&msg, NULL, NULL, NULL, PM_REMOVE))
	{
		if (msg.message == WM_QUIT)
			return static_cast<BOOL>(msg.wParam);

		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}

	return TRUE;
}

void Window::PollGamepads()
{
	m_gamepads.Poll(input, m_focused, std::chrono::steady_clock::now());
}

void Window::SetCloseHandler(std::function<bool()> handler)
{
	m_closeHandler = std::move(handler);
}

void Window::SetImeCallback(WindowMessageCallback callback)
{
	m_imeCallback = std::move(callback);
}

void Window::SetFunctionCallback(WindowMessageCallback callback)
{
	optMessageCallback = callback;
}

UINT32 Window::GetWidth() const
{
	return m_width;
}

UINT32 Window::GetHeight() const
{
	return m_height;
}

bool Window::IsMinimized() const
{
	return m_minimized;
}

bool Window::ConsumeResize(unsigned int& width, unsigned int& height)
{
	if (!m_resizePending)
		return false;

	m_resizePending = false;
	width = m_width;
	height = m_height;

	return true;
}

void Window::SetFullscreen(bool fullscreen)
{
	if (fullscreen == m_fullscreen)
		return;

	if (fullscreen)
	{
		if (IsIconic(m_hWnd))
			ShowWindow(m_hWnd, SW_RESTORE);

		m_windowedStyle = static_cast<DWORD>(GetWindowLongPtrW(m_hWnd, GWL_STYLE));
		m_windowedPlacement.length = sizeof(m_windowedPlacement);

		if (GetWindowPlacement(m_hWnd, &m_windowedPlacement) == 0)
			THROW_LAST_ERROR;

		m_fullscreen = true;

		// a window which stays maximized would keep its maximized size
		SetWindowLongPtrW(m_hWnd, GWL_STYLE, (m_windowedStyle & ~(WS_CAPTION | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MAXIMIZE)) | WS_POPUP);

		CoverMonitor();
	}
	else
	{
		// the placement maximizes the window again if it was
		SetWindowLongPtrW(m_hWnd, GWL_STYLE, m_windowedStyle & ~WS_MAXIMIZE);

		if (SetWindowPlacement(m_hWnd, &m_windowedPlacement) == 0)
			THROW_LAST_ERROR;

		if (SetWindowPos(m_hWnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED) == 0)
			THROW_LAST_ERROR;

		// cleared last, so that a change of DPI while moving back doesn't resize the restored window
		m_fullscreen = false;
	}

	// the client area can move without getting another size
	if (m_lockCursor && ::GetForegroundWindow() == m_hWnd)
		LockCursor(true, false);
}

bool Window::IsFullscreen() const
{
	return m_fullscreen;
}

void Window::CoverMonitor()
{
	MONITORINFO monitor = {};
	monitor.cbSize = sizeof(monitor);

	if (GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor) == 0)
		THROW_LAST_ERROR;

	const RECT& area = monitor.rcMonitor;

	if (SetWindowPos(m_hWnd, HWND_TOP, area.left, area.top, area.right - area.left, area.bottom - area.top,
		SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED) == 0)
		THROW_LAST_ERROR;
}

SIZE Window::GetWindowSize(HWND hWnd, unsigned int clientWidth, unsigned int clientHeight) const
{
	RECT area = { 0, 0, static_cast<LONG>(clientWidth), static_cast<LONG>(clientHeight) };
	AdjustWindowRectExForDpi(&area, static_cast<DWORD>(GetWindowLongPtrW(hWnd, GWL_STYLE)), FALSE, 0, GetDpiForWindow(hWnd));

	return { area.right - area.left, area.bottom - area.top };
}

void Window::LockCursor(bool lock, bool updateStatus)
{
	if (updateStatus)
		m_lockCursor = lock;

	if (lock)
	{
		RECT cursorClipRect = {};

		::GetClientRect(m_hWnd, &cursorClipRect);
		::MapWindowPoints(m_hWnd, HWND_DESKTOP, reinterpret_cast<POINT*>(&cursorClipRect), 2);

		if (::ClipCursor(&cursorClipRect) == 0)
			THROW_LAST_ERROR;
	}
	else
	{
		if (::ClipCursor(nullptr) == 0)
			THROW_LAST_ERROR;
	}

}

void Window::ShowCursor(bool show, bool updateStatus)
{
	if(updateStatus)
		m_showCursor = show;

	if (show)
		while (::ShowCursor(show) < 0);
	else
		while (::ShowCursor(show) >= 0);
}

bool Window::GetCursorVisibility() const
{
	return m_showCursor;
}

bool Window::GetCursorLocked() const
{
	return m_lockCursor;
}

void Window::OnFocusGain()
{
	// if cursor was previously locked, we lock it back
	if (m_lockCursor)
		LockCursor(m_lockCursor);

	if (!m_showCursor)
		this->ShowCursor(m_showCursor); // using this-> so it definetly calls local function instead windows.h one
}

void Window::OnLFocusLose()
{
	if (!m_showCursor)
		this->ShowCursor(true, false);
}

void Window::PushMouseButton(HWND hWnd, unsigned short button, bool isDown)
{
	input.PushKeyEvent(button, isDown ? Input::KeyState::Pressed : Input::KeyState::Released);

	if (isDown)
	{
		if (::GetCapture() != hWnd)
			::SetCapture(hWnd);
	}
	else if (!IsAnyMouseButtonHeld() && ::GetCapture() == hWnd)
	{
		::ReleaseCapture();
	}
}

bool Window::IsAnyMouseButtonHeld() const
{
	for (const unsigned short button : mouseButtons)
		if (input.GetKeyHeldNow(button))
			return true;

	return false;
}

void Window::ReleaseMouseButtons()
{
	for (const unsigned short button : mouseButtons)
		if (input.GetKeyHeldNow(button))
			input.PushKeyEvent(button, Input::KeyState::Released);
}

/*
		Window Class
*/

Window::WindowClass::WindowClass(const char* name) noexcept
	:
	m_name(ToUtf16(name)),
	m_hInstance(GetModuleHandle(NULL))
{
	WNDCLASSEXW windowClass = {};
	windowClass.cbSize = sizeof(WNDCLASSEXW);
	windowClass.style = CS_OWNDC;
	windowClass.lpfnWndProc = ::Window::HandleStartMessage;
	windowClass.cbClsExtra = NULL;
	windowClass.cbWndExtra = NULL;
	windowClass.hInstance = m_hInstance;
	windowClass.hIcon = NULL;
	//windowClass.hIcon = static_cast<HICON>(LoadImage(m_hInstance, MAKEINTRESOURCE(IDI_APPICON), IMAGE_ICON, 96, 96, NULL));
	windowClass.hCursor = NULL;
	windowClass.hbrBackground = NULL;
	windowClass.lpszMenuName = nullptr;
	windowClass.lpszClassName = GetName();
	windowClass.hIconSm = NULL;
	//windowClass.hIconSm = static_cast<HICON>(LoadImage(m_hInstance, MAKEINTRESOURCE(IDI_APPICON), IMAGE_ICON, 96, 96, NULL));;

	RegisterClassExW(&windowClass);
}

Window::WindowClass::~WindowClass()
{
	UnregisterClassW(m_name.c_str(), GetInstance());
}

const wchar_t* Window::WindowClass::GetName() const noexcept
{
	return m_name.c_str();
}

HINSTANCE Window::WindowClass::GetInstance() const noexcept
{
	return m_hInstance;
}

/*
		Functions fed to winapi that will be called from there
*/

LRESULT WINAPI Window::HandleStartMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (msg == WM_CREATE)
	{
		const CREATESTRUCTW* const pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
		Window* const pWindow = static_cast<Window*>(pCreate->lpCreateParams);

		SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pWindow));

		SetWindowLongPtrW(hWnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&MessageHub));

		return pWindow->HandleMessage(hWnd, msg, wParam, lParam);
	}

	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

LRESULT WINAPI Window::MessageHub(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
	Window* pWindow = reinterpret_cast<Window*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));

	return pWindow->HandleMessage(hWnd, msg, wParam, lParam);
}

LRESULT Window::HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
	if (optMessageCallback && (*optMessageCallback)(hWnd, msg, wParam, lParam))
		return true;

	if (m_imeCallback && ((msg >= WM_IME_STARTCOMPOSITION && msg <= WM_IME_COMPOSITION) || msg == WM_IME_CHAR) && m_imeCallback(hWnd, msg, wParam, lParam))
		return 0;

	switch (msg)
	{
		case WM_CLOSE:
		{
			if (!m_closeHandler || m_closeHandler())
				PostQuitMessage(0);

			return 0;
		}
		case WM_SIZE:
		{
			if (wParam == SIZE_MINIMIZED)
			{
				m_minimized = true;
				break;
			}

			if (wParam != SIZE_RESTORED && wParam != SIZE_MAXIMIZED)
				break;

			m_minimized = false;

			const unsigned int width = LOWORD(lParam);
			const unsigned int height = HIWORD(lParam);

			if (width == 0 || height == 0)
				break;

			m_width = width;
			m_height = height;
			m_resizePending = true;

			// the locked cursor follows the new client area. WM_SIZE also arrives inside CreateWindow, before m_hWnd is set
			if (m_lockCursor && ::GetForegroundWindow() == hWnd)
				LockCursor(true, false);

			break;
		}

		case WM_GETMINMAXINFO:
		{
			const SIZE minimumSize = GetWindowSize(hWnd, minClientWidth, minClientHeight);

			MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
			info->ptMinTrackSize = { minimumSize.cx, minimumSize.cy };

			return 0;
		}

		case WM_DPICHANGED:
		{
			// fullscreen covers its monitor whatever the DPI is
			if (!m_fullscreen)
			{
				const RECT& suggested = *reinterpret_cast<const RECT*>(lParam);

				SetWindowPos(hWnd, nullptr, suggested.left, suggested.top, suggested.right - suggested.left, suggested.bottom - suggested.top,
					SWP_NOZORDER | SWP_NOACTIVATE);
			}

			return 0;
		}

		case WM_DISPLAYCHANGE:
		{
			// the resolution of the monitor may be another one now. CoverMonitor throws, which can't leave this function
			MONITORINFO monitor = {};
			monitor.cbSize = sizeof(monitor);

			if (m_fullscreen && !m_minimized && GetMonitorInfoW(MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST), &monitor) != 0)
				SetWindowPos(hWnd, nullptr, monitor.rcMonitor.left, monitor.rcMonitor.top, monitor.rcMonitor.right - monitor.rcMonitor.left,
					monitor.rcMonitor.bottom - monitor.rcMonitor.top, SWP_NOZORDER | SWP_NOACTIVATE);

			break;
		}

		case WM_ACTIVATE:
		{
			if (wParam == WA_ACTIVE || wParam == WA_CLICKACTIVE)
				OnFocusGain();
			else if (wParam == WA_INACTIVE)
				OnLFocusLose();

			break;
		}

		case WM_SETFOCUS:
		{
			m_focused = true;

			break;
		}

		case WM_KILLFOCUS:
		{
			m_focused = false;
			input.ReleaseAllKeys();

			if (::GetCapture() == hWnd)
				::ReleaseCapture();

			break;
		}

		case WM_CAPTURECHANGED:
		{
			// something else took the mouse, so the releases won't arrive here
			if (reinterpret_cast<HWND>(lParam) != hWnd)
				ReleaseMouseButtons();

			break;
		}

		/*
					Keyboard 
		*/ 

		case WM_SYSCHAR:
		{
			// Alt+Enter toggles fullscreen, Windows would beep for it
			if (wParam == VK_RETURN)
				return 0;

			break;
		}

		case WM_SYSCOMMAND:
		{
			// SC_KEYMENU, which CppIncludes leaves out of the Windows headers
			constexpr WPARAM keyMenuCommand = 0xF100;

			// Alt or F10 alone would wait for keys of a menu which the window doesn't have, such as after an Alt drag
			if ((wParam & 0xFFF0) == keyMenuCommand && lParam == 0)
				return 0;

			break;
		}

		case WM_SYSKEYDOWN:
		case WM_KEYDOWN:
		{
			const bool isRepeat = lParam & (0b1 << 30); // 30th bit counting from 0 coresponds to previous key state

			input.PushKeyEvent(static_cast<unsigned short>(wParam), isRepeat ? Input::KeyState::Repeated : Input::KeyState::Pressed);

			break;
		}
		case WM_SYSKEYUP:
		case WM_KEYUP:
		{
			input.PushKeyEvent(static_cast<unsigned short>(wParam), Input::KeyState::Released);

			break;
		}

		/*
					Mouse
		*/

		case WM_LBUTTONDOWN:
			PushMouseButton(hWnd, VK_LBUTTON, true); break;
		case WM_LBUTTONUP:
			PushMouseButton(hWnd, VK_LBUTTON, false); break;

		case WM_MBUTTONDOWN:
			PushMouseButton(hWnd, VK_MBUTTON, true); break;
		case WM_MBUTTONUP:
			PushMouseButton(hWnd, VK_MBUTTON, false); break;

		case WM_RBUTTONDOWN:
			PushMouseButton(hWnd, VK_RBUTTON, true); break;
		case WM_RBUTTONUP:
			PushMouseButton(hWnd, VK_RBUTTON, false); break;

		case WM_XBUTTONDOWN:
			PushMouseButton(hWnd, (static_cast<unsigned int>(wParam >> 16) == XBUTTON1) ? VK_XBUTTON1 : VK_XBUTTON2, true); break;
		case WM_XBUTTONUP:
			PushMouseButton(hWnd, (static_cast<unsigned int>(wParam >> 16) == XBUTTON1) ? VK_XBUTTON1 : VK_XBUTTON2, false); break;

		case WM_MOUSEWHEEL:
			input.AddMouseWheel(static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA); break;
		case WM_MOUSEHWHEEL:
			input.AddMouseWheelHorizontal(static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA); break;

		// UTF-16 since the window is a unicode one
		case WM_CHAR:
			input.PushTextInput(static_cast<wchar_t>(wParam)); break;

		case WM_MOUSEMOVE:
		{
			POINTS mousePosition = {};
			mousePosition.x = static_cast<SHORT>(lParam); // low order represents X position
			mousePosition.y = static_cast<SHORT>(lParam >> 16); // high order represents Y position

			input.SetMousePosition(mousePosition);

			break;
		}

		case WM_INPUT:
		{
			// only the mouse is registered, whose data fits
			RAWINPUT rawInput = {};
			UINT size = sizeof(rawInput);

			const UINT result = GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &rawInput, &size, sizeof(RAWINPUTHEADER));

			if (result == static_cast<UINT>(-1) || result < sizeof(RAWINPUTHEADER) || rawInput.header.dwType != RIM_TYPEMOUSE)
				break;

			// absolute reports, as from tablets and remote desktop, are positions and not movement
			if ((rawInput.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0)
				input.AddMouseDelta(rawInput.data.mouse.lLastX, rawInput.data.mouse.lLastY);

			break;
		}
	}

	return DefWindowProcW(hWnd, msg, wParam, lParam);
}