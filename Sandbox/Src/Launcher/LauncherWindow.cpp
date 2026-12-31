#include "LauncherWindow.h"

#include "LauncherSamples.h"
#include "Macros/ErrorMacros.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <algorithm>
#include <format>

namespace
{
	constexpr const wchar_t* windowClassName = L"TeleiosLauncher";

	// in device independent pixels
	constexpr int defaultWidth = 1480; // five cards in a row, the height is the one at which all of them fit
	constexpr int minimumWidth = 720;
	constexpr int minimumHeight = 520;

	constexpr float hoverDuration = 0.15f; // seconds
	constexpr float pressDuration = 0.07f;
	constexpr float scrollSpeed = 18.0f; // part of the remaining way per second, exponential
	constexpr float wheelStep = 110.0f; // of one notch

	constexpr DWORD windowStyle = WS_OVERLAPPEDWINDOW;

	float MoveTowards(float value, float target, float step)
	{
		return value < target ? (std::min)(value + step, target) : (std::max)(value - step, target);
	}

	std::wstring GetExecutablePath()
	{
		std::wstring path(MAX_PATH, L'\0');

		while (true)
		{
			const DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));

			if (length == 0)
			{
				THROW_LAST_ERROR;
			}

			if (length < path.size())
			{
				path.resize(length);
				return path;
			}

			path.resize(path.size() * 2);
		}
	}

	std::wstring GetSystemMessage(DWORD error)
	{
		wchar_t* buffer = nullptr;
		const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
			nullptr, error, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);

		if (length == 0)
			return std::format(L"error {}", error);

		std::wstring message(buffer, length);
		LocalFree(buffer);

		while (!message.empty() && (message.back() == L'\n' || message.back() == L'\r' || message.back() == L' '))
			message.pop_back();

		return message;
	}
}

LauncherWindow::LauncherWindow()
	:
	m_hover(GetLauncherSamples().size(), 0.0f),
	m_press(GetLauncherSamples().size(), 0.0f)
{
	CreateLauncherWindow();
}

LauncherWindow::~LauncherWindow()
{
	if (m_window != nullptr)
		DestroyWindow(m_window);

	UnregisterClassW(windowClassName, GetModuleHandleW(nullptr));
}

int LauncherWindow::Run()
{
	ShowWindow(m_window, SW_SHOWNORMAL);
	SetForegroundWindow(m_window);

	while (true)
	{
		MSG message = {};

		while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
		{
			if (message.message == WM_QUIT)
			{
				RethrowException();
				return int(message.wParam);
			}

			TranslateMessage(&message);
			DispatchMessageW(&message);
		}

		RethrowException();

		// frames follow each other only while something moves, presenting waits for the display
		if (m_isAnimating && !m_process.IsValid() && !IsIconic(m_window))
		{
			const std::chrono::steady_clock::time_point previousFrame = m_lastFrame;

			InvalidateRect(m_window, nullptr, FALSE);
			UpdateWindow(m_window);

			// a window of which nothing can be seen gets no WM_PAINT, then there is nothing to do until a message comes
			if (m_lastFrame != previousFrame)
				continue;
		}

		const HANDLE process = m_process.Get();
		const DWORD handleCount = m_process.IsValid() ? 1 : 0;
		const DWORD result = MsgWaitForMultipleObjectsEx(handleCount, &process, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);

		if (result == WAIT_FAILED)
		{
			THROW_LAST_ERROR;
		}

		if (handleCount == 1 && result == WAIT_OBJECT_0)
			OnSampleEnded();
	}
}

LRESULT CALLBACK LauncherWindow::WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE)
	{
		LauncherWindow* const launcher = static_cast<LauncherWindow*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
		launcher->m_window = window;
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(launcher));
	}

	LauncherWindow* const launcher = reinterpret_cast<LauncherWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));

	if (launcher == nullptr)
		return DefWindowProcW(window, message, wParam, lParam);

	try
	{
		return launcher->HandleMessage(message, wParam, lParam);
	}
	catch (...)
	{
		launcher->m_exception = std::current_exception();
		ValidateRect(window, nullptr);
		PostQuitMessage(EXIT_FAILURE);
		return 0;
	}
}

LRESULT LauncherWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
	const POINT position = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

	switch (message)
	{
		case WM_PAINT:
			Paint();
			return 0;

		case WM_ERASEBKGND:
			return 1;

		case WM_SIZE:
			if (wParam != SIZE_MINIMIZED)
				OnResize();
			return 0;

		case WM_GETMINMAXINFO:
			LimitSize(*reinterpret_cast<MINMAXINFO*>(lParam));
			return 0;

		case WM_DPICHANGED:
		{
			m_dpi = HIWORD(wParam);

			const RECT& suggested = *reinterpret_cast<const RECT*>(lParam);
			SetWindowPos(m_window, nullptr, suggested.left, suggested.top, suggested.right - suggested.left, suggested.bottom - suggested.top, SWP_NOZORDER | SWP_NOACTIVATE);
			OnResize();
			return 0;
		}

		case WM_KEYDOWN:
			OnKeyDown(wParam, (lParam & (1 << 30)) != 0);
			return 0;

		case WM_MOUSEMOVE:
			OnMouseMove(position);
			return 0;

		case WM_MOUSELEAVE:
			OnMouseLeave();
			return 0;

		case WM_LBUTTONDOWN:
			OnMouseDown(position);
			return 0;

		case WM_LBUTTONUP:
			OnMouseUp(position);
			return 0;

		case WM_CAPTURECHANGED:
			m_pressed.reset();
			StartAnimation();
			return 0;

		case WM_MOUSEWHEEL:
			OnWheel(GET_WHEEL_DELTA_WPARAM(wParam));
			return 0;

		case WM_SETCURSOR:
		{
			POINT cursor = {};

			if (LOWORD(lParam) == HTCLIENT && GetCursorPos(&cursor) && ScreenToClient(m_window, &cursor) && HitTest(cursor))
			{
				SetCursor(LoadCursorA(nullptr, IDC_HAND));
				return TRUE;
			}

			break;
		}

		case WM_DESTROY:
			PostQuitMessage(EXIT_SUCCESS);
			return 0;

		// the last message of a window
		case WM_NCDESTROY:
		{
			const HWND window = std::exchange(m_window, nullptr);
			return DefWindowProcW(window, message, wParam, lParam);
		}
	}

	return DefWindowProcW(m_window, message, wParam, lParam);
}

void LauncherWindow::CreateLauncherWindow()
{
	// only this window is aware of the DPI of its monitor, the samples keep the behaviour which they had
	const DPI_AWARENESS_CONTEXT previousContext = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	WNDCLASSEXW windowClass = {};
	windowClass.cbSize = sizeof(windowClass);
	windowClass.lpfnWndProc = WindowProcedure;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.hCursor = LoadCursorA(nullptr, IDC_ARROW);
	windowClass.lpszClassName = windowClassName;

	// without CS_DBLCLKS, the second click of a double click is an ordinary one
	if (RegisterClassExW(&windowClass) == 0)
	{
		THROW_LAST_ERROR;
	}

	if (CreateWindowExW(0, windowClassName, L"Teleios Engine", windowStyle, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
		nullptr, nullptr, windowClass.hInstance, this) == nullptr)
	{
		RethrowException();
		THROW_LAST_ERROR;
	}

	// not there before Windows 10 20H1, the title bar stays light then
	const BOOL useDarkMode = TRUE;

	if (FAILED(DwmSetWindowAttribute(m_window, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode))))
		OutputDebugStringA("Launcher: dark title bar is not supported\n");

	PlaceWindow();

	SetThreadDpiAwarenessContext(previousContext);
}

// size which shows all cards, centred on the monitor of the cursor, but never larger than the work area
void LauncherWindow::PlaceWindow()
{
	POINT cursor = {};
	GetCursorPos(&cursor);

	MONITORINFO monitor = {};
	monitor.cbSize = sizeof(monitor);

	if (!GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &monitor))
	{
		THROW_LAST_ERROR;
	}

	const RECT& work = monitor.rcWork;

	// moved to the monitor first, so that the DPI is the one of that monitor
	SetWindowPos(m_window, nullptr, work.left, work.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	m_dpi = GetDpiForWindow(m_window);

	RECT frame = {};
	AdjustWindowRectExForDpi(&frame, windowStyle, FALSE, 0, m_dpi);

	const int frameWidth = int(frame.right - frame.left);
	const int frameHeight = int(frame.bottom - frame.top);

	// a narrower window has fewer columns and therefore another height
	const int clientWidth = (std::min)(MulDiv(defaultWidth, int(m_dpi), 96), int(work.right - work.left) - frameWidth);
	const float fittingHeight = m_view.GetFittingHeight(float(clientWidth) * 96.0f / float(m_dpi));
	const int clientHeight = int(std::ceil(fittingHeight * float(m_dpi) / 96.0f));

	const int width = clientWidth + frameWidth;
	const int height = (std::min)(clientHeight + frameHeight, int(work.bottom - work.top));

	SetWindowPos(m_window, nullptr, work.left + (work.right - work.left - width) / 2, work.top + (work.bottom - work.top - height) / 2,
		width, height, SWP_NOZORDER | SWP_NOACTIVATE);

	// also when the size didn't change, the view needs it before the first frame
	OnResize();
}

void LauncherWindow::LimitSize(MINMAXINFO& info) const
{
	RECT rect = { 0, 0, MulDiv(minimumWidth, int(m_dpi), 96), MulDiv(minimumHeight, int(m_dpi), 96) };
	AdjustWindowRectExForDpi(&rect, windowStyle, FALSE, 0, m_dpi);

	info.ptMinTrackSize = { rect.right - rect.left, rect.bottom - rect.top };
}

void LauncherWindow::OnResize()
{
	RECT client = {};

	if (!GetClientRect(m_window, &client))
	{
		THROW_LAST_ERROR;
	}

	m_view.Resize(unsigned int(client.right), unsigned int(client.bottom), m_dpi);

	m_scrollTarget = (std::min)(m_scrollTarget, m_view.GetMaxScroll());
	m_scroll = (std::min)(m_scroll, m_view.GetMaxScroll());

	InvalidateRect(m_window, nullptr, FALSE);
}

void LauncherWindow::Paint()
{
	PAINTSTRUCT paint = {};
	BeginPaint(m_window, &paint);

	Advance();

	LauncherViewState state;
	state.hover = m_hover;
	state.press = m_press;
	state.scroll = m_scroll;
	state.status = m_status;

	if (m_selected)
		state.argument = GetLauncherSamples()[*m_selected].argument;

	const bool wasDrawn = m_view.Draw(m_window, state);

	EndPaint(m_window, &paint);

	// the device was lost, everything is created again in the next frame
	if (!wasDrawn)
		InvalidateRect(m_window, nullptr, FALSE);
}

void LauncherWindow::RethrowException()
{
	if (m_exception)
		std::rethrow_exception(std::exchange(m_exception, nullptr));
}

void LauncherWindow::OnKeyDown(WPARAM key, bool isRepeated)
{
	if (m_process.IsValid())
		return;

	const size_t count = GetLauncherSamples().size();
	const size_t columns = m_view.GetColumnCount();

	// the first of these keys only shows where the selection is
	const auto move = [&](size_t target)
		{
			SelectByKeyboard(m_selected ? target : 0);
		};

	const size_t current = m_selected.value_or(0);

	switch (key)
	{
		case VK_ESCAPE:
			PostMessageW(m_window, WM_CLOSE, 0, 0);
			break;

		case VK_LEFT:
			move(current > 0 ? current - 1 : 0);
			break;

		case VK_RIGHT:
			move((std::min)(current + 1, count - 1));
			break;

		case VK_UP:
			move(current >= columns ? current - columns : current);
			break;

		case VK_DOWN:
			// the last row may be shorter
			if (current / columns < (count - 1) / columns)
				move((std::min)(current + columns, count - 1));
			else
				move(current);
			break;

		case VK_TAB:
			move((GetKeyState(VK_SHIFT) < 0 ? current + count - 1 : current + 1) % count);
			break;

		case VK_HOME:
			SelectByKeyboard(0);
			break;

		case VK_END:
			SelectByKeyboard(count - 1);
			break;

		case VK_RETURN:
		case VK_SPACE:
			// a key which is held down must not start one sample after another
			if (isRepeated)
				break;

			if (m_selected)
				StartSample(*m_selected);
			else
				SelectByKeyboard(0);
			break;
	}
}

void LauncherWindow::OnMouseMove(POINT position)
{
	if (!m_mouse)
	{
		TRACKMOUSEEVENT track = {};
		track.cbSize = sizeof(track);
		track.dwFlags = TME_LEAVE;
		track.hwndTrack = m_window;
		TrackMouseEvent(&track);
	}
	// Windows also sends this message when the mouse didn't move
	else if (m_mouse->x == position.x && m_mouse->y == position.y)
		return;

	m_mouse = position;
	m_followsMouse = true;
	Select(HitTest(position));
}

void LauncherWindow::OnMouseLeave()
{
	m_mouse.reset();

	if (m_followsMouse)
		Select(std::nullopt);
}

void LauncherWindow::OnMouseDown(POINT position)
{
	if (m_process.IsValid())
		return;

	m_pressed = HitTest(position);

	if (!m_pressed)
		return;

	m_followsMouse = true;
	Select(m_pressed);
	SetCapture(m_window);
}

void LauncherWindow::OnMouseUp(POINT position)
{
	// releasing the capture resets the pressed card
	const std::optional<size_t> pressed = m_pressed;
	ReleaseCapture();
	m_pressed.reset();
	StartAnimation();

	if (pressed && pressed == HitTest(position))
		StartSample(*pressed);
}

void LauncherWindow::OnWheel(int delta)
{
	m_scrollTarget = std::clamp(m_scrollTarget - float(delta) / float(WHEEL_DELTA) * wheelStep, 0.0f, m_view.GetMaxScroll());
	m_followsMouse = m_mouse.has_value();
	StartAnimation();
}

std::optional<size_t> LauncherWindow::HitTest(POINT position) const
{
	const float scale = 96.0f / float(m_dpi);

	return m_view.HitTest(float(position.x) * scale, float(position.y) * scale, m_scroll);
}

void LauncherWindow::Select(std::optional<size_t> index)
{
	if (m_selected == index)
		return;

	m_selected = index;

	// the message of the last sample stays until another card is looked at
	if (index)
		m_status.clear();

	StartAnimation();
}

void LauncherWindow::SelectByKeyboard(size_t index)
{
	m_followsMouse = false;
	Select(index);

	m_scrollTarget = m_view.GetScrollToShow(index, m_scrollTarget);
	StartAnimation();
}

void LauncherWindow::StartAnimation()
{
	if (!m_isAnimating)
	{
		m_isAnimating = true;
		m_lastFrame = std::chrono::steady_clock::now();
	}

	if (m_window != nullptr)
		InvalidateRect(m_window, nullptr, FALSE);
}

void LauncherWindow::Advance()
{
	if (!m_isAnimating)
		return;

	const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
	const float deltaTime = (std::min)(std::chrono::duration<float>(now - m_lastFrame).count(), 0.05f);
	m_lastFrame = now;

	bool isMoving = false;

	if (std::abs(m_scrollTarget - m_scroll) < 0.5f)
		m_scroll = m_scrollTarget;
	else
	{
		m_scroll += (m_scrollTarget - m_scroll) * (1.0f - std::exp(-scrollSpeed * deltaTime));
		isMoving = true;
	}

	// other cards pass under a mouse which rests while the view scrolls
	if (m_followsMouse && m_mouse)
		m_selected = HitTest(*m_mouse);

	const bool isPressedUnderMouse = m_pressed && m_mouse && HitTest(*m_mouse) == m_pressed;

	for (size_t i = 0; i < m_hover.size(); i++)
	{
		const float hoverTarget = m_selected == i ? 1.0f : 0.0f;
		const float pressTarget = isPressedUnderMouse && m_pressed == i ? 1.0f : 0.0f;

		m_hover[i] = MoveTowards(m_hover[i], hoverTarget, deltaTime / hoverDuration);
		m_press[i] = MoveTowards(m_press[i], pressTarget, deltaTime / pressDuration);

		isMoving = isMoving || m_hover[i] != hoverTarget || m_press[i] != pressTarget;
	}

	m_isAnimating = isMoving;
}

void LauncherWindow::StartSample(size_t index)
{
	// clicks which were queued before the window disappeared
	if (m_process.IsValid())
		return;

	const std::wstring argument = GetLauncherSamples()[index].argument;
	const std::wstring path = GetExecutablePath();
	std::wstring commandLine = L"\"" + path + L"\" " + argument;

	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);

	PROCESS_INFORMATION information = {};

	// no inherited handles and the same working directory, as if it was started by hand
	if (!CreateProcessW(path.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &information))
	{
		m_status = std::format(L"Could not start Sandbox.exe {}: {}", argument, GetSystemMessage(GetLastError()));
		InvalidateRect(m_window, nullptr, FALSE);
		return;
	}

	CloseHandle(information.hThread);
	m_process.Attach(information.hProcess);
	m_runningArgument = argument;
	m_status.clear();

	// its window appears after the launcher is hidden, when the launcher is not in front anymore
	AllowSetForegroundWindow(information.dwProcessId);
	ShowWindow(m_window, SW_HIDE);
}

void LauncherWindow::OnSampleEnded()
{
	DWORD exitCode = 0;

	if (!GetExitCodeProcess(m_process.Get(), &exitCode))
	{
		THROW_LAST_ERROR;
	}

	m_process.Close();

	if (exitCode != 0)
	{
		// crashes end with codes which are known by their hexadecimal form
		m_status = exitCode > 0xFFFF
			? std::format(L"Sandbox.exe {} ended with exit code 0x{:08X}", m_runningArgument, exitCode)
			: std::format(L"Sandbox.exe {} ended with exit code {}", m_runningArgument, exitCode);
	}

	// nothing of before the start is pressed or under the mouse anymore
	m_pressed.reset();
	m_mouse.reset();

	if (m_followsMouse)
		m_selected.reset();

	std::fill(m_hover.begin(), m_hover.end(), 0.0f);
	std::fill(m_press.begin(), m_press.end(), 0.0f);

	ShowWindow(m_window, IsIconic(m_window) ? SW_RESTORE : SW_SHOW);

	// Windows may refuse the focus, the window still comes to the front this way
	SetWindowPos(m_window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	SetWindowPos(m_window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	SetForegroundWindow(m_window);

	StartAnimation();
}

int RunLauncher()
{
	try
	{
		return LauncherWindow().Run();
	}
	catch (ErrorHandler::Exception& except)
	{
		ErrorHandler::ThrowError("Internal Error", except.what().c_str());
	}
	catch (std::exception& except)
	{
		ErrorHandler::ThrowError("Standard Error", except.what());
	}

	return EXIT_FAILURE;
}
