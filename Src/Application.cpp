#include "Application.h"
#include "Macros/ErrorMacros.h"
#include "Scene/AudioDebugWindow.h"

Application::Application(unsigned int width, unsigned int height, const char* name)
	:
	m_name(name),
	window(width, height, m_name),
	graphics(window.GetHWnd(), DXGI_FORMAT_R8G8B8A8_UNORM),
	physics(PhysicsWorld::Create()),
	audio(AudioSystem::Create()),
	scene()
{
	window.SetFunctionCallback(graphics.GetImguiManager()->HandleMessages);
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

		if (window.IsMinimized())
		{
			Sleep(16);
			time.Mark();
			continue;
		}

		Update();
	}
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

void Application::Update()
{
	if (window.IsMinimized())
		return;

	unsigned int newWidth = 0;
	unsigned int newHeight = 0;
	if (window.ConsumeResize(newWidth, newHeight))
	{
		if (newWidth != graphics.GetWidth() || newHeight != graphics.GetHeight())
		{
			graphics.Resize(newWidth, newHeight);
			scene.OnResize(newWidth, newHeight);
		}
	}

	const float deltaTime = time.Mark();

	graphics.GetProfiler().BeginFrame(deltaTime);

	CPUProfiler& cpuProfiler = graphics.GetProfiler().GetCPUProfiler();

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Begin frame");

		graphics.BeginFrame();
	}

	ImguiLayer& imguiLayer = graphics.GetRenderer().GetImguiLayer();


	if (imguiLayer.IsVisible())
		if (window.input.GetKeyDown(VK_OEM_3)) // VK_OEM_3 in US standard keyboard is `~ key
			imguiLayer.ToggleDemoVisibility(!imguiLayer.IsDemoVisible());

	if (window.input.GetKeyDown(VK_INSERT))
		imguiLayer.ToggleVisibility(!imguiLayer.IsVisible());

	if(window.input.GetKeyDown(VK_ESCAPE))
	{
		window.LockCursor(!window.GetCursorLocked());
		window.ShowCursor(!window.GetCursorVisibility());
		imguiLayer.ToggleCaptureInput(!window.GetCursorLocked()); // cursorLocked got negated inside lockCursorFunction
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "UI");

		{
			CPUProfilerScope inspectorScope(cpuProfiler, "Scene inspector");

			scene.DrawObjectInspector(graphics);
		}

		{
			CPUProfilerScope windowsScope(cpuProfiler, "Other windows");

			window.input.DrawImguiWindow(imguiLayer.IsVisible());
			graphics.GetRenderer().DrawImguiWindow(graphics);
			imguiLayer.DrawDemoWindow();
			graphics.GetProfiler().Draw(imguiLayer.IsVisible());
			AudioDebugWindow::Draw(*audio, imguiLayer.IsVisible());
		}
	}

	scene.UpdateFreeCamera(window.input, window.GetCursorLocked());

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
			});

		{
			CPUProfilerScope posesScope(cpuProfiler, "Apply poses");

			scene.ApplyPhysicsPoses(physics->GetInterpolationAlpha());
		}
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Normal systems");

		scene.RunSystems(UpdateStage::Normal, deltaTime);
	}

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

		scene.UpdateAnimations(deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Late systems");

		scene.RunSystems(UpdateStage::Late, deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "OnLateUpdate");

		OnLateUpdate(deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "End of frame coroutines");

		scene.UpdateEndOfFrameCoroutines();
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Scene update");

		scene.Update(graphics);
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