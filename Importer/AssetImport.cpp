#include "AssetImport.h"
#include "ContentLock.h"
#include "ImportState.h"
#include "TypeImporter.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/TextureFile.h"
#include "Error/ErrorHandler.h"
#include "Macros/ErrorMacros.h"
#include "System/JobSystem.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <optional>
#include <system_error>
#include <unordered_map>
#include <unordered_set>

namespace
{
	constexpr const char* listHeader =
		"# Assets of the engine, one on each line: path, id, type and settings, separated by tabs.\n"
		"# To add one run \"AssetImporter add <file> [name=value ...]\", textures of models and terrain are added by themselves.\n";

	struct Outcome
	{
		bool isImported = false;
		bool isStateChanged = false;
		std::string error; // empty if it worked
		std::optional<AssetInfo> info; // nothing if there is no imported file
		std::optional<ImportState::Record> record; // nothing if it has to be imported again
	};

	struct Stamp
	{
		bool exists = false;
		std::uint64_t size = 0;
		std::int64_t writeTime = 0;
	};

	Stamp GetStamp(const std::filesystem::path& path)
	{
		std::error_code error;

		if (!std::filesystem::is_regular_file(path, error))
			return {};

		const std::uint64_t size = std::filesystem::file_size(path);
		const std::int64_t writeTime = std::filesystem::last_write_time(path).time_since_epoch().count();

		return { true, size, writeTime };
	}

	std::uint64_t HashFile(const std::filesystem::path& path)
	{
		const std::optional<std::string> content = AssetFile::ReadText(path);

		THROW_INTERNAL_ERROR_IF(("Could not read " + path.string()).c_str(), !content);

		return AssetFile::Hash(std::as_bytes(std::span(*content)));
	}

	ImportState::File DescribeFile(const std::filesystem::path& root, const std::string& path)
	{
		const Stamp stamp = GetStamp(root / path);

		return { path, stamp.exists, stamp.size, stamp.writeTime, stamp.exists ? HashFile(root / path) : 0 };
	}

	// updates the time of files which were only touched
	bool IsSameFile(const std::filesystem::path& root, ImportState::File& file, bool& isStateChanged)
	{
		const Stamp stamp = GetStamp(root / file.path);

		if (stamp.exists != file.exists || (stamp.exists && stamp.size != file.size))
			return false;

		if (!stamp.exists || stamp.writeTime == file.writeTime)
			return true;

		if (HashFile(root / file.path) != file.hash)
			return false;

		file.writeTime = stamp.writeTime;
		isStateChanged = true;

		return true;
	}

	std::vector<ImportState::Setting> ToSaved(const AssetSettings& settings)
	{
		std::vector<ImportState::Setting> result;

		for (const auto& [name, value] : settings)
			result.push_back({ name, value });

		return result;
	}

	bool IsUpToDate(const std::filesystem::path& root, const std::filesystem::path& output, const AssetListEntry& entry,
		const TypeImporter& importer, ImportState::Record& record, bool& isStateChanged)
	{
		const auto isSameSetting = [](const ImportState::Setting& left, const ImportState::Setting& right)
			{
				return left.name == right.name && left.value == right.value;
			};

		if (record.type != static_cast<std::uint32_t>(entry.type) || record.path != entry.path
			|| !std::ranges::equal(record.settings, ToSaved(entry.settings), isSameSetting)
			|| record.importerVersion != importer.importerVersion || record.typeVersion != importer.typeVersion
			|| record.containerVersion != AssetFile::containerVersion)
			return false;

		const Stamp stamp = GetStamp(output);

		if (!stamp.exists || stamp.size != record.outputSize || stamp.writeTime != record.outputTime)
			return false;

		return std::ranges::all_of(record.files, [&](ImportState::File& file) { return IsSameFile(root, file, isStateChanged); });
	}

	AssetInfo MakeInfo(const AssetListEntry& entry, const std::filesystem::path& output, std::uint64_t size)
	{
		return { entry.id, entry.type, entry.path, entry.settings, output.filename().string(), size };
	}

	// reason of the exception which is being handled, without the place in the code
	std::string GetReason()
	{
		try
		{
			throw;
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			return exception.GetErrorString();
		}
		catch (const ErrorHandler::Exception& exception)
		{
			return exception.what();
		}
		catch (const std::exception& exception)
		{
			return exception.what();
		}
		catch (...)
		{
			return "unknown error";
		}
	}

	// runs in a job, so it only reads what it is given and writes its own file
	Outcome ImportAsset(const AssetImport::Options& options, const AssetListEntry& entry, std::optional<ImportState::Record> oldRecord)
	{
		Outcome outcome;

		const TypeImporter* importer = entry.type == AssetType::Model ? &modelImporter
			: entry.type == AssetType::Texture ? &textureImporter
			: entry.type == AssetType::Audio ? &audioImporter
			: nullptr;

		for (const ObjectSource& source : GetObjectSources())
			if (source.importer.type == entry.type)
				importer = &source.importer;

		if (importer == nullptr)
		{
			outcome.error = std::format("assets of type {} can't be imported yet", GetAssetTypeName(entry.type));
			return outcome;
		}

		const std::filesystem::path output = options.contentFolder / (entry.id.ToString() + AssetImport::importedExtension);

		try
		{
			if (!options.force && oldRecord && IsUpToDate(options.root, output, entry, *importer, *oldRecord, outcome.isStateChanged))
			{
				outcome.info = MakeInfo(entry, output, oldRecord->outputSize);
				outcome.record = std::move(oldRecord);
				return outcome;
			}

			ImportState::Record record;
			record.id = entry.id.GetValue();
			record.type = static_cast<std::uint32_t>(entry.type);
			record.path = entry.path;
			record.settings = ToSaved(entry.settings);
			record.importerVersion = importer->importerVersion;
			record.typeVersion = importer->typeVersion;
			record.containerVersion = AssetFile::containerVersion;

			// looked at before the import, so that changes during it are seen next time
			record.files.push_back(DescribeFile(options.root, entry.path));

			for (const std::string& path : importer->findDependencies(options.root, entry))
				record.files.push_back(DescribeFile(options.root, path));

			const ImportOutput result = importer->import(options.root, entry);

			AssetFile::Write(output, entry.type, importer->typeVersion, result.content);

			const Stamp stamp = GetStamp(output);
			record.outputSize = stamp.size;
			record.outputTime = stamp.writeTime;

			for (const ModelTexture& texture : result.textures)
				record.textures.push_back({ texture.path, texture.isData });

			outcome.isImported = true;
			outcome.isStateChanged = true;
			outcome.info = MakeInfo(entry, output, stamp.size);
			outcome.record = std::move(record);
		}
		catch (...)
		{
			outcome.error = GetReason();
			outcome.isStateChanged = true;

			// an older import which still fits the engine stays usable
			try
			{
				(void)AssetFile::Read(output, entry.type, importer->typeVersion);
				outcome.info = MakeInfo(entry, output, GetStamp(output).size);
			}
			catch (...)
			{
			}
		}

		return outcome;
	}

	std::string GetName(const AssetListEntry& entry)
	{
		std::string name = entry.path;

		for (const auto& [setting, value] : entry.settings)
			name += " " + setting + "=" + value;

		return name;
	}

	// a name which this importer gives to files, also to the ones it writes before renaming them
	bool IsImportedName(const std::string& name, std::optional<AssetId>& id)
	{
		const std::string_view extension = AssetImport::importedExtension;

		if (name.ends_with(".tmp") && (name.starts_with(std::string(AssetIndex::fileName) + ".") || name.starts_with(std::string(ImportState::fileName) + ".")))
			return true;

		if (name.size() < AssetId::textLength + extension.size() || std::string_view(name).substr(AssetId::textLength, extension.size()) != extension)
			return false;

		const std::optional<AssetId> parsed = AssetId::FromString(std::string_view(name).substr(0, AssetId::textLength));

		if (!parsed)
			return false;

		const std::string_view rest = std::string_view(name).substr(AssetId::textLength + extension.size());

		if (rest.empty())
			id = parsed;

		return rest.empty() || rest.ends_with(".tmp");
	}

	bool IsSameIndex(std::vector<AssetInfo> left, std::vector<AssetInfo> right)
	{
		const auto sort = [](std::vector<AssetInfo>& assets) { std::ranges::sort(assets, {}, &AssetInfo::id); };

		sort(left);
		sort(right);

		return std::ranges::equal(left, right, [](const AssetInfo& a, const AssetInfo& b)
			{
				return a.id == b.id && a.type == b.type && a.path == b.path && a.settings == b.settings && a.fileName == b.fileName && a.size == b.size;
			});
	}
}

AssetImport::Result AssetImport::Import(const Options& options)
{
	const auto start = std::chrono::steady_clock::now();

	const auto log = [&options](const std::string& line)
		{
			if (options.log)
				options.log(line);
		};

	Options resolved = options;
	resolved.root = std::filesystem::absolute(options.root).lexically_normal();

	const std::filesystem::path listFile = resolved.root / listPath;

	THROW_INTERNAL_ERROR_IF(("There is no asset list " + listFile.string()).c_str(), !std::filesystem::exists(listFile));

	const ContentLock lock(resolved.contentFolder, options.log);

	AssetList list = AssetList::Load(listFile);
	Result result;

	std::optional<std::vector<AssetInfo>> oldIndex;
	std::unordered_map<std::uint64_t, ImportState::Record> oldRecords;

	try
	{
		oldIndex = AssetIndex::Load(resolved.contentFolder);

		for (ImportState::Record& record : ImportState::Load(resolved.contentFolder))
			oldRecords.emplace(record.id, std::move(record));
	}
	catch (const ErrorHandler::Exception&)
	{
		// without an index everything is imported again
	}

	// entries whose source is gone
	{
		std::vector<AssetListEntry> gone;

		for (const AssetListEntry& entry : list.GetEntries())
		{
			std::error_code error;

			if (!std::filesystem::exists(resolved.root / entry.path, error) && !error)
				gone.push_back(entry);
		}

		// then rather the root is wrong or the assets are missing, and the list must keep its ids
		THROW_INTERNAL_ERROR_IF(("None of the files of the asset list exist in " + resolved.root.string() + ", the list was not changed").c_str(),
			!gone.empty() && gone.size() == list.GetEntries().size());

		for (const AssetListEntry& entry : gone)
		{
			list.Remove(entry.id);
			result.removed++;
			log("removed  " + GetName(entry) + " (the file is gone)");
		}
	}

	std::vector<AssetInfo> index;
	std::vector<ImportState::Record> records;
	bool isStateChanged = result.removed != 0;

	const auto addError = [&](const std::string& error)
		{
			result.errors.push_back(error);
			log("failed   " + error);
		};

	JobSystem jobs;

	// models and terrain come first, since they add textures to the list
	const auto importAll = [&](const std::vector<AssetListEntry>& entries)
		{
			std::vector<Job<Outcome>> running;

			for (const AssetListEntry& entry : entries)
			{
				std::optional<ImportState::Record> oldRecord;

				if (const auto found = oldRecords.find(entry.id.GetValue()); found != oldRecords.end())
					oldRecord = found->second;

				running.push_back(jobs.Run([&resolved, &entry, oldRecord = std::move(oldRecord)]() mutable
					{
						return ImportAsset(resolved, entry, std::move(oldRecord));
					}));
			}

			std::vector<std::vector<ImportState::Texture>> textures;

			for (size_t i = 0; i < running.size(); i++)
			{
				Outcome& outcome = running[i].Get();

				if (!outcome.error.empty())
					addError(GetName(entries[i]) + ": " + outcome.error);
				else if (outcome.isImported)
				{
					result.imported++;
					log("imported " + GetName(entries[i]));
				}
				else
					result.unchanged++;

				isStateChanged |= outcome.isStateChanged;

				textures.push_back(outcome.record ? outcome.record->textures : std::vector<ImportState::Texture>());

				if (outcome.info)
					index.push_back(std::move(*outcome.info));

				if (outcome.record)
					records.push_back(std::move(*outcome.record));
			}

			return textures;
		};

	const auto getEntries = [&list](bool withTextures)
		{
			std::vector<AssetListEntry> entries;

			for (const AssetListEntry& entry : list.GetEntries())
				if ((entry.type == AssetType::Model || entry.type == AssetType::Terrain) == withTextures)
					entries.push_back(entry);

			return entries;
		};

	const std::vector<AssetListEntry> users = getEntries(true);
	const std::vector<std::vector<ImportState::Texture>> usedTextures = importAll(users);

	for (size_t i = 0; i < users.size(); i++)
		for (const ImportState::Texture& texture : usedTextures[i])
		{
			const std::string subject = users[i].path + ": texture " + texture.path;
			std::error_code error;

			if (texture.path.starts_with('*'))
				addError(subject + " is embedded in the model, which is not supported");
			else if (!std::filesystem::is_regular_file(resolved.root / texture.path, error))
				addError(subject + " is missing");
			else
			{
				const AssetSettings settings = texture.isData ? AssetSettings{ { "usage", "data" } } : AssetSettings{};

				if (list.Find(texture.path, AssetType::Texture, settings) != nullptr)
					continue;

				try
				{
					list.Add(texture.path, AssetType::Texture, settings);
				}
				catch (...)
				{
					addError(subject + ": " + GetReason());
				}
			}
		}

	list.Save(listFile);

	const std::vector<AssetListEntry> others = getEntries(false);
	(void)importAll(others);

	// imported files of no entry
	{
		std::vector<std::filesystem::path> unused;

		for (const std::filesystem::directory_entry& file : std::filesystem::directory_iterator(resolved.contentFolder))
		{
			std::optional<AssetId> id;

			if (file.is_regular_file() && IsImportedName(file.path().filename().string(), id) && (!id || list.Find(*id) == nullptr))
				unused.push_back(file.path());
		}

		for (const std::filesystem::path& file : unused)
		{
			std::error_code error;
			std::filesystem::remove(file, error);
		}
	}

	if (!oldIndex || !IsSameIndex(*oldIndex, index))
		AssetIndex::Save(resolved.contentFolder, index);

	if (isStateChanged || records.size() != oldRecords.size())
		ImportState::Save(resolved.contentFolder, std::move(records));

	result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

	return result;
}

bool AssetImport::Add(const Options& options, const std::filesystem::path& path, const AssetSettings& settings)
{
	const std::filesystem::path root = std::filesystem::weakly_canonical(options.root);

	std::filesystem::path file = path;

	// a path which isn't one from the root may be one from here
	if (file.is_relative() && !std::filesystem::is_regular_file(root / file) && std::filesystem::is_regular_file(file))
		file = std::filesystem::absolute(file);

	if (file.has_root_path())
		file = std::filesystem::weakly_canonical(file).lexically_relative(root);

	file = file.lexically_normal();

	THROW_INTERNAL_ERROR_IF(("The file is not inside of the root: " + path.string()).c_str(), file.empty() || *file.begin() == "..");
	THROW_INTERNAL_ERROR_IF(("There is no file " + path.string()).c_str(), !std::filesystem::is_regular_file(root / file));

	const std::string extension = GetAssetPathKey(file.extension().string());
	const auto isOneOf = [&extension](std::initializer_list<std::string_view> extensions)
		{
			return std::ranges::find(extensions, std::string_view(extension)) != extensions.end();
		};

	AssetType type = AssetType::Model;

	if (isOneOf({ ".gltf", ".obj", ".fbx" }))
	{
		THROW_INTERNAL_ERROR_IF("Models have no settings", !settings.empty());
	}
	else if (isOneOf({ ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tif", ".tiff", ".tga", ".hdr", ".dds" }))
	{
		type = AssetType::Texture;
		(void)TextureFile::GetSettings(settings); // throws for unknown ones
	}
	else if (isOneOf({ ".wav", ".flac", ".mp3", ".ogg" }))
	{
		type = AssetType::Audio;
		THROW_INTERNAL_ERROR_IF("Audio files have no settings", !settings.empty());
	}
	else
	{
		const std::span<const ObjectSource> sources = GetObjectSources();
		const auto source = std::ranges::find(sources, std::string_view(extension), &ObjectSource::extension);

		THROW_INTERNAL_ERROR_IF(("Files of this kind can't be imported yet: " + path.string()).c_str(), source == sources.end());

		type = source->importer.type;
		THROW_INTERNAL_ERROR_IF(std::format("Files of type {} have no settings", GetAssetTypeName(type)).c_str(), !settings.empty());
	}

	const ContentLock lock(options.contentFolder, options.log);

	const std::filesystem::path listFile = root / listPath;

	AssetList list = std::filesystem::exists(listFile) ? AssetList::Load(listFile) : AssetList::Parse(listHeader);

	if (list.Find(file.generic_string(), type, settings) != nullptr)
		return false;

	list.Add(file.generic_string(), type, settings);
	list.Save(listFile);

	return true;
}
