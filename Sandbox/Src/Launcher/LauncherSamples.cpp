#include "LauncherSamples.h"

#include "LauncherResources.h"

namespace
{
	constexpr LauncherSample samples[] =
	{
		{ L"Outdoor", L"A street by day and night: cascaded sun shadows, fog, lamps, glass", L"-outdoor", IDR_LAUNCHER_OUTDOOR, 0x4F8FD8 },
		{ L"Grass, Water & Decals", L"Grass, trees with levels of detail, decals and a lake on uneven ground", L"-world-gfx", IDR_LAUNCHER_WORLD_GFX, 0x4FA86A },
		{ L"Terrain", L"Hills and a path with levels of detail, a hole in the ground. F drops a ball", L"-terrain", IDR_LAUNCHER_TERRAIN, 0x7C9A5A },
		{ L"Large World", L"A map of 2 x 2 km which loads around you. V drives the car, T teleports", L"-world", IDR_LAUNCHER_WORLD, 0x5B8F6E },
		{ L"Navigation", L"A crowd finds its way. B drops a wall in front of it, click sends it somewhere", L"-navigation", IDR_LAUNCHER_NAVIGATION, 0x5C9ACD },
		{ L"Renderer", L"Materials with shaders of their own and passes added by the application. Keys 1 to 7", L"-renderer", IDR_LAUNCHER_RENDERER, 0xD9597A },
		{ L"Models", L"A detailed glTF chess set. Press P to add a damaged helmet", L"-models", IDR_LAUNCHER_MODELS, 0xA88BD8 },
		{ L"Physics", L"Stacks, ramps, capsules and triggers on PhysX. Press F to shoot", L"-physics", IDR_LAUNCHER_PHYSICS, 0xD86A4F },
		{ L"Playground", L"Walk, open a door, drive a car and swing a chain. Keys can be rebound", L"-playground", IDR_LAUNCHER_PLAYGROUND, 0x2E9C8A },
		{ L"Level", L"A level and its prefabs loaded from a file. F spawns a crate, L saves and loads", L"-level", IDR_LAUNCHER_LEVEL, 0xC9A23C },
		{ L"Particles", L"A campfire, explosions, sparks and rain at night", L"-particles", IDR_LAUNCHER_PARTICLES, 0xE09A3A },
		{ L"Game UI", L"A menu with settings, a HUD and an inventory with drag and drop. M, I and L", L"-ui", IDR_LAUNCHER_UI, 0x5C8BD6 },
		{ L"Endpoints", L"A level and a menu which only name what happens. The game listens to the names", L"-endpoints", IDR_LAUNCHER_ENDPOINTS, 0x4AA3B8 },
		{ L"Animation", L"Skinned characters, blending, attachments and a crowd of up to 1000", L"-animation", IDR_LAUNCHER_ANIMATION, 0x3FAFB0 },
		{ L"Animation Layers", L"Layers and aiming on a walker, and a weapon with a working scope", L"-anim-layers", IDR_LAUNCHER_ANIM_LAYERS, 0xC45C8E },
		{ L"Ragdolls", L"Walking characters which fall and get up. Click pushes one, G gets them up", L"-ragdoll", IDR_LAUNCHER_RAGDOLL, 0xB0703F },
		{ L"Picking", L"What an editor needs: paused, click to pick, dock the tools. Right button looks", L"-picking", IDR_LAUNCHER_PICKING, 0x7A8FB0 },
		{ L"Entities", L"Parents and children, spawning and removal, checked while it runs", L"-ecs", IDR_LAUNCHER_ECS, 0x8A9A4A },
		{ L"Audio", L"Positional sound, walls which block and echo. Best with headphones", L"-audio", IDR_LAUNCHER_AUDIO, 0x6A78D8 },
		{ L"Networking", L"Server, client and peer to peer, with replicated entities", L"-networking", 0, 0xFF7A2F }
	};
}

std::span<const LauncherSample> GetLauncherSamples()
{
	return samples;
}
