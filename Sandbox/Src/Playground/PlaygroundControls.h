#pragma once
#include "Includes/CppIncludes.h"
#include "System/InputActions.h"

class Window;
class ImguiLayer;

// input actions of the playground, their rebinding and the file they are saved to
class PlaygroundControls
{
public:
	// loads the saved bindings
	PlaygroundControls();

public:
	// every frame. True while a binding is being asked for, the actions then shouldn't be used
	bool UpdateRebinding(Window& window, ImguiLayer& imguiLayer);

	// rows of the panel
	void DrawBindings();

public:
	InputActionMap walking;
	InputActionMap driving;
	InputActionMap common;
	InputActionMap mouse; // movement of the mouse and wheel, which can't be rebound

private:
	void DrawBindings(const char* title, InputActionMap& map);
	void Save() const;

private:
	InputActionMap* m_pRebindingMap = nullptr;
	std::string m_rebindingAction;
};
