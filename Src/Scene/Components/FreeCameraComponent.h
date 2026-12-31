#pragma once

// keyboard and mouse control, only the active camera responds
struct FreeCameraComponent
{
	// saved data
	float pitch = 0.0f;
	float yaw = 0.0f;
	float sensitivity = 0.02f;
	float speed = 8.5f; // metres per second
	float fastSpeed = 17.0f;
};
