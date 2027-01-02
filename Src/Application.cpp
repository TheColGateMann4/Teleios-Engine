#include "Application.h"
#include "Terrain/TerrainEditing.h"
#include "Macros/ErrorMacros.h"
#include "Scene/AudioDebugWindow.h"
#include "Graphics/Ui/UiGraphicsBackend.h"
#include "Ui/UiImeWin32.h"

#include <imgui.h>

Application::Application(unsigned int width, unsigned int height, const char* name)
	:
	m_name(name),
	window(width, height, m_name),
	graphics(window.GetHWnd(), DXGI_FORMAT_R8G8B8A8_UNORM),
	physics(PhysicsWorld::Create()),
	audio(AudioSystem::Create()),
	scene(),
	ui(std::make_unique<UiGraphicsBackend>(graphics))
{
	window.SetFunctionCallback(graphics.GetImguiManager()->HandleMessages);
	window.SetImeCallback([this](HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
		{
			return HandleImeMessage(ui, hWnd, msg, wParam, lParam);
		});
	scene.SetJobSystem(&jobs);
	ui.ConnectEndpoints(events);
	// the added folders count too
	endpoints.SetDocumentFinder([this](const std::string& document) { return ui.FindDocument(document); });
};

Application::~Application()
{

}

int Application::Run()
{
	// initialization
	{
		scene.BeginInitialization(graphics);

		InitializeScene();

		scene.FinishInitialization(graphics);
	}

	while(true)
	{
		window.input.Update();

		BOOL messageResult = window.HandleMessages();

		if (messageResult != TRUE)
			return messageResult;

		// also while minimized, so that vibration stops
		window.PollGamepads();

		// nothing to draw into, so the frame is skipped. Marking the time avoids a jump afterwards
		if (window.IsMinimized())
		{
			Sleep(16);
			time.Mark();
			continue;
		}

		Update();

		if (m_exitCode)
			return *m_exitCode;
	}
}

void Application::RequestExit(int exitCode)
{
	m_exitCode = exitCode;
}

void Application::InitializeScene()
{

}

void Application::OnFixedUpdate(float fixedDeltaTime)
{

}

void Application::OnUpdate(float deltaTime)
{

}

void Application::OnLateUpdate(float deltaTime)
{

}

void Application::SetSimulating(bool isSimulating)
{
	if (isSimulating == m_isSimulating)
		return;

	m_isSimulating = isSimulating;

	if (isSimulating)
	{
		// otherwise the next step would put back what was moved in this frame
		scene.MoveBodiesToEntities();
		audio->GetMasterBus().SetMuted(m_wasAudioMuted);
	}
	else
	{
		m_wasAudioMuted = audio->GetMasterBus().IsMuted();
		audio->GetMasterBus().SetMuted(true);
	}
}

bool Application::IsSimulating() const
{
	return m_isSimulating;
}

void Application::SetCursorLocked(bool locked)
{
	window.LockCursor(locked);
	window.ShowCursor(!locked);
	graphics.GetRenderer().GetImguiLayer().ToggleCaptureInput(!locked);
}

void Application::Update()
{
	const float deltaTime = time.Mark();

	// kept for the whole frame, whatever a hook changes
	const bool isSimulating = m_isSimulating;
	const float simulationTime = isSimulating ? deltaTime : 0.0f;

	graphics.GetProfiler().BeginFrame(deltaTime);

	CPUProfiler& cpuProfiler = graphics.GetProfiler().GetCPUProfiler();

	// before the command list of the frame is opened
	{
		unsigned int width = 0;
		unsigned int height = 0;

		if (window.ConsumeResize(width, height) && (width != graphics.GetWidth() || height != graphics.GetHeight()))
		{
			graphics.GetUpscaling().Resize(graphics, width, height);
			scene.OnResize(width, height);
		}

		graphics.GetUpscaling().Update(graphics, deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Begin frame");

		graphics.BeginFrame();
	}

	ImguiLayer& imguiLayer = graphics.GetRenderer().GetImguiLayer();

	// before the input, so that a document of a scene which was just loaded gets it
	if (builtInTools.sceneUi)
	{
		CPUProfilerScope profilerScope(cpuProfiler, "Scene UI");

		sceneUi.Update();
	}

	// the interface takes keyboard and mouse away from the input actions and the free camera
	{
		const ImGuiIO& io = ImGui::GetIO();
		const bool isInterfaceActive = imguiLayer.IsVisible() && !window.GetCursorLocked();

		window.input.SetKeyboardCaptured(isInterfaceActive && io.WantTextInput);
		window.input.SetMouseCaptured(isInterfaceActive && io.WantCaptureMouse);
	}

	// then the interface of the game, which only gets what ImGui doesn't take
	{
		CPUProfilerScope profilerScope(cpuProfiler, "Game UI input");

		const bool isMouseFree = !window.GetCursorLocked() && !window.input.IsMouseCaptured();

		ui.ProcessInput(window.input, isMouseFree, !window.input.IsKeyboardCaptured());

		// a menu needs the cursor, mouse look comes back when it closes
		if (ui.HasModalDocument() && window.GetCursorLocked())
		{
			SetCursorLocked(false);
			m_isCursorFreedByUi = true;
		}
		else if (!ui.HasModalDocument() && m_isCursorFreedByUi)
		{
			SetCursorLocked(true);
			m_isCursorFreedByUi = false;
		}
	}

	if (builtInTools.demoKey && imguiLayer.IsVisible() && !window.input.IsKeyboardCaptured())
		if (window.input.GetKeyDown(VK_OEM_3)) // VK_OEM_3 in US standard keyboard is `~ key
			imguiLayer.ToggleDemoVisibility(!imguiLayer.IsDemoVisible());

	if (builtInTools.insertKey && window.input.GetKeyDown(VK_INSERT) && !window.input.IsKeyboardCaptured())
		imguiLayer.ToggleVisibility(!imguiLayer.IsVisible());

	// Alt+Enter, also while text is typed
	if (window.input.GetKeyDown(VK_RETURN) && window.input.GetKey(VK_MENU))
		window.SetFullscreen(!window.IsFullscreen());

	if(builtInTools.escapeKey && window.input.GetKeyDown(VK_ESCAPE) && !window.input.IsKeyConsumed(VK_ESCAPE))
	{
		window.LockCursor(!window.GetCursorLocked());
		window.ShowCursor(!window.GetCursorVisibility());
		imguiLayer.ToggleCaptureInput(!window.GetCursorLocked()); // cursorLocked got negated inside lockCursorFunction
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "UI");

		// before all windows, which can be docked into it
		imguiLayer.DrawDockSpace();

		if (builtInTools.sceneInspector)
		{
			CPUProfilerScope inspectorScope(cpuProfiler, "Scene inspector");

			scene.DrawObjectInspector(graphics);
		}

		{
			CPUProfilerScope windowsScope(cpuProfiler, "Other windows");

			if (builtInTools.input)
				window.input.DrawImguiWindow(imguiLayer.IsVisible());

			if (builtInTools.renderer)
				graphics.GetRenderer().DrawImguiWindow(graphics);

			imguiLayer.DrawDemoWindow();

			if (builtInTools.profiler)
				graphics.GetProfiler().Draw(imguiLayer.IsVisible(), [this]()
					{
						bool vsync = graphics.GetVSync();

						if (ImGui::Checkbox("VSync", &vsync))
							graphics.SetVSync(vsync);

						ImGui::SameLine();

						bool fullscreen = window.IsFullscreen();

						if (ImGui::Checkbox("Fullscreen", &fullscreen))
							window.SetFullscreen(fullscreen);
					});

			if (builtInTools.audio)
				AudioDebugWindow::Draw(*audio, imguiLayer.IsVisible());
		}
	}

	if (builtInTools.freeCamera)
		scene.UpdateFreeCamera(window.input, window.GetCursorLocked(), deltaTime);

	if (isSimulating)
	{
		CPUProfilerScope profilerScope(cpuProfiler, "Physics");

		physics->Update(deltaTime, [this, &cpuProfiler](float fixedDeltaTime)
			{
				{
					CPUProfilerScope stepScope(cpuProfiler, "Store poses");

					scene.StorePhysicsPoses();
				}

				{
					CPUProfilerScope stepScope(cpuProfiler, "Fixed systems");

					scene.RunSystems(UpdateStage::Fixed, fixedDeltaTime);
				}

				{
					CPUProfilerScope stepScope(cpuProfiler, "Fixed coroutines");

					scene.UpdateFixedCoroutines(fixedDeltaTime);
				}

				{
					CPUProfilerScope stepScope(cpuProfiler, "OnFixedUpdate");

					OnFixedUpdate(fixedDeltaTime);
				}

				// changed terrain is under the bodies before they move
				TerrainEditing::ApplyChanges(scene);

				endpoints.ConnectPhysics(*physics);
			});

		{
			CPUProfilerScope posesScope(cpuProfiler, "Apply poses");

			scene.ApplyPhysicsPoses(physics->GetInterpolationAlpha());
		}
	}
	else
		// colliders of terrain which is edited meanwhile
		TerrainEditing::ApplyChanges(scene);

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Main thread jobs");

		jobs.UpdateMainThread(0.002f);
	}

	if (isSimulating)
	{
		CPUProfilerScope profilerScope(cpuProfiler, "Normal systems");

		scene.RunSystems(UpdateStage::Normal, deltaTime);
	}

	if (isSimulating)
	{
		CPUProfilerScope profilerScope(cpuProfiler, "Timers and coroutines");

		scene.UpdateTimersAndCoroutines(deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "OnUpdate");

		OnUpdate(deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Animation");

		// without time it still poses new animators and moves what is attached to them
		scene.UpdateAnimations(simulationTime);
	}

	if (isSimulating)
	{
		CPUProfilerScope profilerScope(cpuProfiler, "Late systems");

		scene.RunSystems(UpdateStage::Late, deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "OnLateUpdate");

		OnLateUpdate(deltaTime);
	}

	if (isSimulating)
	{
		CPUProfilerScope profilerScope(cpuProfiler, "End of frame coroutines");

		scene.UpdateEndOfFrameCoroutines();
	}

	// after the game has changed its documents, and before anything of the frame is drawn
	{
		CPUProfilerScope profilerScope(cpuProfiler, "Game UI");

		// also those of entities which this frame destroyed
		sceneUi.CloseGone();

		ui.SetSize(graphics.GetWidth(), graphics.GetHeight());
		ui.Update(deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Scene update");

		// after all code of the frame which may have moved entities
		if (!isSimulating)
			scene.MoveBodiesToEntities();

		scene.Update(graphics, simulationTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Audio");

		scene.UpdateAudio(*audio, deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Render");

		graphics.Render(scene);
	}

	graphics.FinishFrame();
}