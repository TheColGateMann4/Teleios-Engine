#pragma once

// keyboard and mouse control, only the active camera responds
struct FreeCameraComponent
{
	// saved data
	float pitch = 0.0f;
	float yaw = 0.0f;
	float sensitivity = 0.02f;
	float speed = 0.06f;
	float fastSpeed = 0.12f;
};
