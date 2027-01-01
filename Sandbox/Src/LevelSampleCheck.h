#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/ComponentTypes.h"

#include <cstddef>

class Scene;

namespace LevelSample
{
	// files of the level, relative to the root of the repository
	constexpr const char* scenePath = "Assets/Scenes/Level.scene";
	constexpr const char* cratePath = "Assets/Prefabs/Crate.prefab";
	constexpr const char* lampPath = "Assets/Prefabs/Lamp.prefab";
}

// what a client and a server have to agree on after loading the level
struct LevelCheck
{
	size_t entities = 0;
	size_t bodies = 0;
	std::uint64_t entityHash = 0; // ids and names
	std::uint64_t bodyHash = 0; // settings, shapes with their dimensions, points and triangles, and poses

	bool operator==(const LevelCheck&) const = default;

	std::string ToText() const;
};

LevelCheck CheckLevel(const Scene& scene);

// true if saving the scene gives the bytes of the imported level file
bool IsSavedAsLevelFile(const Scene& scene);

// loads the level as a dedicated server does, without window, GPU and audio system, steps it and checks it.
// Prints what it did, false if something is wrong
bool RunLevelServer(LevelCheck& check);
