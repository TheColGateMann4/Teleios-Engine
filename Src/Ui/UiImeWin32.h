#pragma once
#include "Includes/CppIncludes.h"

class UiSystem;

// hands the messages of the input method of Windows to the text field which has the focus in the interface.
// Returns true for the ones it used up, all go on as before while no text field is focused
bool HandleImeMessage(UiSystem& ui, HWND window, UINT message, WPARAM wParam, LPARAM lParam);
