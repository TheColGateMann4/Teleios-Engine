#pragma once
#include "Assets/AssetList.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// imports the assets of the asset list into a content folder. Needs no window or GPU
namespace AssetImport
{
	constexpr const char* listPath = "Assets/AssetList.txt"; // relative to the root
	constexpr const char* importedExtension = ".asset"; // imported files are named by id

	struct Options
	{
		std::filesystem::path root; // paths of the list are relative to it
		std::filesystem::path contentFolder;
		bool force = false; // imports also what did not change
		std::function<void(const std::string&)> log; // one line for each asset, called on the calling thread
	};

	struct Result
	{
		size_t imported = 0;
		size_t unchanged = 0;
		size_t removed = 0; // entries whose source is gone
		std::vector<std::string> errors;
		double seconds = 0.0;
	};

	// imports what changed, adds the textures of models to the list and writes the index. Assets which fail are
	// listed in the errors. Throws if nothing can be done, for example without a list
	Result Import(const Options& options);

	// adds a file to the list, creating it if there is none. path is relative to the root or to the working directory,
	// or absolute. false if it is listed already, throws if it can't be imported
	bool Add(const Options& options, const std::filesystem::path& path, const AssetSettings& settings = {});
}
