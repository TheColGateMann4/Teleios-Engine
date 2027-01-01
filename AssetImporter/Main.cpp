// command line tool which imports the assets of the asset list
#include "Importer/AssetImport.h"
#include "Importer/TerrainImport.h"

#include "Error/ErrorHandler.h"
#include "Includes/CppIncludes.h"

#include <cstdio>
#include <format>

namespace
{
	constexpr const char* usage =
		"usage: AssetImporter [import] [options]\n"
		"       AssetImporter add <file> [name=value ...] [options]\n"
		"       AssetImporter list [options]\n"
		"       AssetImporter terrain <picture> <output folder> [name=value ...] [options]\n"
		"options: --root <folder>     paths of the asset list are relative to it, two folders above the program by default\n"
		"         --content <folder>  for the imported files, Build/Content in the root by default\n"
		"         --force             imports also what did not change\n"
		"settings of textures: usage=data, mips=no, compression=no\n"
		"settings of terrain:  size, samples, lowest, range, tilesx, tilesz, weights, width and height of RAW files\n";

	void Print(const std::string& line)
	{
		std::puts(line.c_str());
		std::fflush(stdout);
	}

	// the program is in Build/<Configuration>/
	std::filesystem::path GetDefaultRoot()
	{
		std::wstring path(32768, L'\0');
		path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));

		return std::filesystem::path(path).parent_path().parent_path().parent_path();
	}

	// words from 'first' on as name=value, false for one which isn't or comes twice
	bool ReadSettings(const std::vector<std::string>& words, size_t first, AssetSettings& settings)
	{
		for (size_t i = first; i < words.size(); i++)
		{
			const size_t separator = words[i].find('=');

			if (separator == std::string::npos || !settings.emplace(words[i].substr(0, separator), words[i].substr(separator + 1)).second)
			{
				Print("wrong setting " + words[i]);
				return false;
			}
		}

		return true;
	}

	// tiles of a picture, added to the asset list
	int MakeTerrain(const AssetImport::Options& options, const std::vector<std::string>& words)
	{
		AssetSettings settings;

		if (!ReadSettings(words, 3, settings))
			return 1;

		// the folder is meant from the root, like the paths of the list. Checked first, nothing is written otherwise
		const std::filesystem::path root = std::filesystem::weakly_canonical(options.root);
		const std::filesystem::path folder = std::filesystem::weakly_canonical(root / words[2]);
		const std::filesystem::path relative = folder.lexically_relative(root);

		if (relative.empty() || *relative.begin() == "..")
		{
			Print("error: the output folder is not inside of the root: " + words[2]);
			return 1;
		}

		std::filesystem::path picture = words[1];

		if (!std::filesystem::exists(picture) && std::filesystem::exists(root / picture))
			picture = root / picture;

		const TerrainImport::Options terrain = TerrainImport::GetOptions(settings);
		const std::vector<std::filesystem::path> files = TerrainImport::WriteTiles(picture, folder, terrain);

		for (size_t i = 0; i < files.size(); i++)
		{
			(void)AssetImport::Add(options, files[i]);

			Print(std::format("{}  corner at x={} z={}", files[i].lexically_relative(root).generic_string(),
				static_cast<float>(i % terrain.tilesX) * terrain.size, static_cast<float>(i / terrain.tilesX) * terrain.size));
		}

		return 0;
	}

	int Run(const std::vector<std::string>& arguments)
	{
		AssetImport::Options options;
		options.log = Print;

		std::vector<std::string> words;

		for (size_t i = 0; i < arguments.size(); i++)
		{
			const std::string& argument = arguments[i];

			if (argument == "--force")
				options.force = true;
			else if ((argument == "--root" || argument == "--content") && i + 1 < arguments.size())
				(argument == "--root" ? options.root : options.contentFolder) = arguments[++i];
			else if (argument.starts_with("--"))
			{
				std::fputs(usage, stdout);
				return argument == "--help" ? 0 : 1;
			}
			else
				words.push_back(argument);
		}

		if (options.root.empty())
			options.root = GetDefaultRoot();

		if (options.contentFolder.empty())
			options.contentFolder = options.root / "Build" / "Content";

		const std::string command = words.empty() ? "import" : words.front();

		if (command == "import" && words.size() <= 1)
		{
			const AssetImport::Result result = AssetImport::Import(options);

			Print(std::format("{} imported, {} unchanged, {} removed, {} errors in {:.2f} s",
				result.imported, result.unchanged, result.removed, result.errors.size(), result.seconds));

			if (result.errors.empty())
				return 0;

			Print("errors:");

			for (const std::string& error : result.errors)
				Print("  " + error);

			return 1;
		}

		if (command == "add" && words.size() >= 2)
		{
			AssetSettings settings;

			if (!ReadSettings(words, 2, settings))
				return 1;

			Print((AssetImport::Add(options, words[1], settings) ? "added " : "listed already: ") + words[1]);
			return 0;
		}

		if (command == "terrain" && words.size() >= 3)
			return MakeTerrain(options, words);

		if (command == "list" && words.size() == 1)
		{
			for (const AssetListEntry& entry : AssetList::Load(options.root / AssetImport::listPath).GetEntries())
			{
				std::string line = std::format("{}  {:<8}  {}", entry.id.ToString(), GetAssetTypeName(entry.type), entry.path);

				for (const auto& [name, value] : entry.settings)
					line += "  " + name + "=" + value;

				Print(line);
			}

			return 0;
		}

		std::fputs(usage, stdout);
		return 1;
	}
}

int main(int argumentCount, char** arguments)
{
	try
	{
		return Run({ arguments + 1, arguments + argumentCount });
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		Print("error: " + exception.GetErrorString());
	}
	catch (const ErrorHandler::Exception& exception)
	{
		Print("error: " + exception.what());
	}
	catch (const std::exception& exception)
	{
		Print(std::string("error: ") + exception.what());
	}

	return 1;
}
