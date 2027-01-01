#include "UiImeWin32.h"
#include "UiSystem.h"

#include <imm.h>

#include <string>
#include <vector>

#pragma comment(lib, "imm32.lib")

namespace
{
	std::string ToUtf8(const std::wstring& text)
	{
		const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);

		std::string result(static_cast<size_t>(size), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);

		return result;
	}

	std::wstring GetString(HIMC context, DWORD type)
	{
		const LONG bytes = ImmGetCompositionStringW(context, type, nullptr, 0);

		if (bytes <= 0)
			return {};

		std::wstring result(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
		ImmGetCompositionStringW(context, type, result.data(), static_cast<DWORD>(bytes));

		return result;
	}

	// the cursor comes in UTF-16 units, the interface counts characters
	int CountCharacters(const std::wstring& text, size_t units)
	{
		int count = 0;

		for (size_t i = 0; i < units && i < text.size(); i++)
			if (text[i] < 0xDC00 || text[i] > 0xDFFF)
				count++;

		return count;
	}

	// the composition and candidate windows of the input method open at the caret
	void PlaceWindows(const UiSystem& ui, HIMC context)
	{
		float x = 0.0f;
		float y = 0.0f;
		float lineHeight = 0.0f;

		if (!ui.GetCaret(x, y, lineHeight))
			return;

		COMPOSITIONFORM composition = {};
		composition.dwStyle = CFS_FORCE_POSITION;
		composition.ptCurrentPos = { static_cast<LONG>(x), static_cast<LONG>(y) };
		ImmSetCompositionWindow(context, &composition);

		CANDIDATEFORM candidate = {};
		candidate.dwStyle = CFS_EXCLUDE;
		candidate.ptCurrentPos = composition.ptCurrentPos;
		candidate.rcArea = { static_cast<LONG>(x), static_cast<LONG>(y), static_cast<LONG>(x) + 1, static_cast<LONG>(y + lineHeight) };
		ImmSetCandidateWindow(context, &candidate);
	}
}

bool HandleImeMessage(UiSystem& ui, HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message != WM_IME_STARTCOMPOSITION && message != WM_IME_COMPOSITION && message != WM_IME_ENDCOMPOSITION && message != WM_IME_CHAR)
		return false;

	if (message == WM_IME_ENDCOMPOSITION)
	{
		if (ui.IsComposing())
			ui.EndComposition();

		return false; // also for ImGui and Windows
	}

	if (!ui.IsTextInputActive())
		return false;

	// the text arrives through the composition, without this it would come a second time as WM_CHAR
	if (message == WM_IME_CHAR)
		return true;

	const HIMC context = ImmGetContext(window);

	if (!context)
		return false;

	bool isUsed = false;

	if (message == WM_IME_STARTCOMPOSITION)
	{
		ui.StartComposition();
		PlaceWindows(ui, context);
		isUsed = true;
	}
	else
	{
		if (lParam & GCS_RESULTSTR)
		{
			ui.CommitComposition(ToUtf8(GetString(context, GCS_RESULTSTR)));
			isUsed = true;
		}

		// both can come at once, the next syllable starts where the committed one ends
		if (lParam & GCS_COMPSTR)
		{
			const std::wstring composition = GetString(context, GCS_COMPSTR);
			int cursor = -1;

			if (lParam & CS_INSERTCHAR)
				cursor = -1; // Korean: the syllable which is composed stays selected
			else if (const LONG position = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0); position >= 0)
				cursor = CountCharacters(composition, static_cast<size_t>(position));

			ui.SetComposition(ToUtf8(composition), cursor);
			PlaceWindows(ui, context);
			isUsed = true;
		}
		else if (!(lParam & GCS_RESULTSTR) && ui.IsComposing())
		{
			// everything was deleted
			ui.CancelComposition();
			isUsed = true;
		}
	}

	ImmReleaseContext(window, context);

	return isUsed;
}
