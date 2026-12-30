#include "Application.h"
#include "Macros/ErrorMacros.h"

Application::Application(unsigned int width, unsigned int height, const char* name)
	:
	m_name(name),
	window(width, height, m_name),
	graphics(window.GetHWnd(), DXGI_FORMAT_R8G8B8A8_UNORM),
	physics(PhysicsWorld::Create()),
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
	const float deltaTime = time.Mark();

	graphics.BeginFrame(deltaTime);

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

	scene.DrawObjectInspector(graphics);

	window.input.DrawImguiWindow(imguiLayer.IsVisible());
	graphics.GetRenderer().DrawImguiWindow(graphics);
	imguiLayer.DrawDemoWindow();
	graphics.GetProfiler().Draw();

	scene.UpdateFreeCamera(window.input, window.GetCursorLocked());

	physics->Update(deltaTime, [this](float fixedDeltaTime)
		{
			scene.StorePhysicsPoses();

			scene.RunSystems(UpdateStage::Fixed, fixedDeltaTime);

			OnFixedUpdate(fixedDeltaTime);
		});

	scene.ApplyPhysicsPoses(physics->GetInterpolationAlpha());

	scene.RunSystems(UpdateStage::Normal, deltaTime);

	OnUpdate(deltaTime);

	scene.RunSystems(UpdateStage::Late, deltaTime);

	OnLateUpdate(deltaTime);

	scene.Update(graphics);

	graphics.Render(scene, time.Peek());

	graphics.FinishFrame();
}