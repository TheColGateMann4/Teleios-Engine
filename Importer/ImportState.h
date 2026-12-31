#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// what the last import into a content folder was made from
namespace ImportState
{
	constexpr const char* fileName = "ImportState.bin";

	struct Setting
	{
		std::string name;
		std::string value;
	};

	// a file which an asset was made from
	struct File
	{
		std::string path; // relative to the root
		bool exists = false;
		std::uint64_t size = 0;
		std::int64_t writeTime = 0;
		std::uint64_t hash = 0;
	};

	struct Texture
	{
		std::string path;
		bool isData = false;
	};

	struct Record
	{
		std::uint64_t id = 0;
		std::uint32_t type = 0;
		std::string path;
		std::vector<Setting> settings;
		std::uint32_t importerVersion = 0;
		std::uint32_t typeVersion = 0;
		std::uint32_t containerVersion = 0;
		std::vector<File> files; // the source first
		std::uint64_t outputSize = 0;
		std::int64_t outputTime = 0;
		std::vector<Texture> textures; // of a model
	};

	// empty if the file is missing or damaged, which means that everything is imported again
	std::vector<Record> Load(const std::filesystem::path& contentFolder);

	void Save(const std::filesystem::path& contentFolder, std::vector<Record> records);
}
