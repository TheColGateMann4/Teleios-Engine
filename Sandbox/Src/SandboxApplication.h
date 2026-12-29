#pragma once
#include "Application.h"

class SandboxApplication : public Application
{
public:
	using Application::Application;

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;
};
