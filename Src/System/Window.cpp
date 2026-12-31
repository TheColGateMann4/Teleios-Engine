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
	// Window initialization
	{
		RECT rWindow = { NULL };

		rWindow.left = 100;
		rWindow.right = width + rWindow.left;

		rWindow.top = 100;
		rWindow.bottom = height + rWindow.top;

		if (AdjustWindowRect(&rWindow, windowStyle, FALSE) == 0)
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

	switch (msg)
	{
		case WM_CLOSE:
		{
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
			RECT minimumRect = { 0, 0, minClientWidth, minClientHeight };
			AdjustWindowRect(&minimumRect, windowStyle, FALSE);

			MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
			info->ptMinTrackSize = { minimumRect.right - minimumRect.left, minimumRect.bottom - minimumRect.top };

			return 0;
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