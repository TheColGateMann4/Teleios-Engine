#include "ImportState.h"
#include "Assets/AssetFile.h"
#include "Error/ErrorHandler.h"
#include "Serialization/ObjectReader.h"

#include <algorithm>

namespace
{
	// type of the state in its container, no asset type
	constexpr AssetType containerType = static_cast<AssetType>(1001);
	constexpr std::uint32_t version = 1;

	struct SavedState
	{
		std::vector<ImportState::Record> records;
	};
}

namespace ImportState
{
	static void Describe(TypeBuilder<Setting>& type)
	{
		type.SetName("ImportSetting");
		type.Field("name", &Setting::name);
		type.Field("value", &Setting::value);
	}

	static void Describe(TypeBuilder<File>& type)
	{
		type.SetName("ImportFile");
		type.Field("path", &File::path);
		type.Field("exists", &File::exists);
		type.Field("size", &File::size);
		type.Field("writeTime", &File::writeTime);
		type.Field("hash", &File::hash);
	}

	static void Describe(TypeBuilder<Texture>& type)
	{
		type.SetName("ImportTexture");
		type.Field("path", &Texture::path);
		type.Field("isData", &Texture::isData);
	}

	static void Describe(TypeBuilder<Record>& type)
	{
		type.SetName("ImportRecord");
		type.Field("id", &Record::id);
		type.Field("type", &Record::type);
		type.Field("path", &Record::path);
		type.Field("settings", &Record::settings);
		type.Field("importerVersion", &Record::importerVersion);
		type.Field("typeVersion", &Record::typeVersion);
		type.Field("containerVersion", &Record::containerVersion);
		type.Field("files", &Record::files);
		type.Field("outputSize", &Record::outputSize);
		type.Field("outputTime", &Record::outputTime);
		type.Field("textures", &Record::textures);
	}
}

namespace
{
	void Describe(TypeBuilder<SavedState>& type)
	{
		type.SetName("ImportState");
		type.Field("records", &SavedState::records);
	}
}

std::vector<ImportState::Record> ImportState::Load(const std::filesystem::path& contentFolder)
{
	try
	{
		const std::vector<std::byte> content = AssetFile::Read(contentFolder / fileName, containerType, version);

		ObjectReader reader(content);
		SavedState state;

		if (!reader.Read(state) || !reader.GetIssues().empty())
			return {};

		return std::move(state.records);
	}
	catch (const ErrorHandler::Exception&)
	{
		return {};
	}
}

void ImportState::Save(const std::filesystem::path& contentFolder, std::vector<Record> records)
{
	// so that the same state always gives the same file
	std::sort(records.begin(), records.end(), [](const Record& left, const Record& right) { return left.id < right.id; });

	ObjectWriter writer;
	writer.Write(SavedState{ std::move(records) });

	AssetFile::Write(contentFolder / fileName, containerType, version, writer.Finish());
}
