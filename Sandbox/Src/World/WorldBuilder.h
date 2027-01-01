#pragma once
#include "Includes/CppIncludes.h"

#include <filesystem>

class AssetLibrary;

// makes the world of the world sample from code: a content folder of its own with one terrain tile and one scene for each
// region, the world definition and their index. About 27 MB, so it is not in the repository but made on the first start.
// The same code makes the same bytes. Textures and models are those of the engine, which have to be imported already
namespace WorldFiles
{
	// relative to the working directory, which is below Build/
	constexpr const char* folder = "World/";
	constexpr const char* definitionPath = "World/World.data";

	// builds the world unless it is there already, as made by this version of the generator. Needs no window and no GPU
	void Ensure();

	// of the world folder, opened when it is first used and kept, since jobs of a load may still read from it
	const AssetLibrary& GetLibrary();

	// builds it anew and prints what it did. Returns the hash of all files
	std::uint64_t Build();
}
