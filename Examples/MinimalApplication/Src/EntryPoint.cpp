#include "Includes/CppIncludes.h"
#include "Application.h"
#include "Error/ErrorHandler.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "System/ContentPaths.h"

// a lit cube on a floor, the smallest application which shows something
class MinimalApplication : public Application
{
public:
	using Application::Application;

protected:
	virtual void InitializeScene() override
	{
		EntityFactory::CreateCamera(graphics, scene, { 0.0f, 2.0f, -6.0f });
		EntityFactory::CreatePointLight(graphics, scene, { -2.0f, 4.0f, -3.0f }, { 25.0f, 23.0f, 21.0f });

		scene.AddMaterial("floor", Material::CreateColored(graphics, { 0.42f, 0.44f, 0.48f }, 0.85f, 0.0f));
		scene.AddMaterial("cube", Material::CreateColored(graphics, { 0.8f, 0.1f, 0.08f }, 0.6f, 0.0f));

		EntityFactory::CreateCube(graphics, scene, "floor", { 12.0f, 0.5f, 12.0f }, { 0.0f, -0.25f, 2.0f });

		DirectX::XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(0.0f, DirectX::XMConvertToRadians(30.0f), 0.0f));

		EntityFactory::CreateCube(graphics, scene, "cube", { 1.5f, 1.5f, 1.5f }, { 0.0f, 0.75f, 0.0f }, rotation);
	}
};

int WINAPI WinMain
(
	_In_ HINSTANCE,
	_In_opt_ HINSTANCE,
	_In_ LPSTR,
	_In_ int
)
{
	// shaders are copied beside the executable by TeleiosEngine.props, and imported assets such as the skybox by
	// TeleiosEngine.Content.targets. Debug reads those from the engine folder
#ifdef _DEBUG
	ContentPaths::SetContentFolder(TELEIOS_ENGINE_DIR "Build/Content/");
#endif

	CONSOLE_HANDLE;
	INITIALIZE_CONSOLE;

	try
	{
		MinimalApplication application(1280, 720, "Teleios Engine - minimal application");

		return application.Run();
	}
	catch (ErrorHandler::Exception& except)
	{
		ErrorHandler::ThrowError("Internal Error", except.what().c_str());
	}
	catch (std::exception& except)
	{
		ErrorHandler::ThrowError("Standard Error", except.what());
	}
	catch (...)
	{
		ErrorHandler::ThrowError("Unknown Error", "No Details Available");
	}

	CLEANUP_CONSOLE;

	return EXIT_FAILURE;
}
