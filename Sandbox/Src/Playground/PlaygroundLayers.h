#pragma once

// physics layers of the playground
namespace PlaygroundLayers
{
	constexpr unsigned int scenery = 0; // static and kinematic, the camera is kept out of these
	constexpr unsigned int loose = 1; // everything which is simulated
	constexpr unsigned int character = 3; // only collides with triggers, it moves by casts
	constexpr unsigned int trigger = 4;
}
