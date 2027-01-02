#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// what EditorCheck keeps between the steps of its part for materials and assets, see EditorAssetCheck.cpp
struct EditorAssetCheckState
{
	std::uint64_t box = 0;
	std::uint64_t floor = 0;
	std::vector<std::byte> saved; // before the material
	size_t steps = 0; // of the history then
	std::filesystem::path project;
	std::string content; // of the program, while that of the project is used
	std::string prefab;
	unsigned int waited = 0; // for an import

	// where the objects are seen, as left, top, right and bottom in the pictures
	using Area = std::array<int, 4>;
	Area boxArea = {};
	Area duckArea = {};
	Area manArea = {};
	std::uint64_t duck = 0;
	std::uint64_t man = 0;
};
