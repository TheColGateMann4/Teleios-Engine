#include "DataFile.h"

#include "Assets/AssetFile.h"
#include "Macros/ErrorMacros.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

#include <format>
#include <map>
#include <utility>

namespace
{
	void Check(bool isRight, const std::string& reason)
	{
		if (!isRight)
		{
			THROW_INTERNAL_ERROR(("Data content: " + reason).c_str());
		}
	}

	std::string ReadName(ObjectReader& reader)
	{
		std::string name = reader.GetValues().ReadString();

		Check(reader.IsValid() && !name.empty(), "it is damaged");

		return name;
	}

	// adds the file to the errors of the content
	template<class Function>
	auto ReadFrom(const std::filesystem::path& path, Function read)
	{
		const std::vector<std::byte> content = AssetFile::Read(path, AssetType::Data, DataFile::version);

		try
		{
			return read(content);
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			THROW_INTERNAL_ERROR(std::format("{}: {}", path.string(), exception.GetErrorString()).c_str());
		}
	}
}

std::vector<std::byte> DataFile::Write(const TypeDescription& type, const void* object)
{
	ObjectWriter writer;
	writer.GetValues().WriteString(type.GetName());
	writer.Write(type, object);

	return writer.Finish();
}

std::string DataFile::ReadTypeName(std::span<const std::byte> content)
{
	ObjectReader reader(content);
	std::string name = ReadName(reader);

	reader.Skip();
	Check(reader.IsValid() && reader.GetValues().IsAtEnd(), "it is damaged");

	return name;
}

void DataFile::ReadInto(std::span<const std::byte> content, const TypeDescription& type, void* object, std::vector<std::string>* issues)
{
	ObjectReader reader(content);
	const std::string name = ReadName(reader);

	Check(name == type.GetName(), std::format("it holds a {}, not a {}", name, type.GetName()));
	Check(reader.Read(type, object) && reader.GetValues().IsAtEnd(), "it is damaged");

	if (issues != nullptr)
		issues->insert(issues->end(), reader.GetIssues().begin(), reader.GetIssues().end());
	else if (!reader.GetIssues().empty())
	{
		std::string text = "parts of it can't be used";

		for (const std::string& issue : reader.GetIssues())
			text += "\n" + issue;

		Check(false, text);
	}
}

DataFile::Object DataFile::ReadAny(std::span<const std::byte> content, std::vector<std::string>* issues)
{
	const std::string name = ReadTypeName(content);
	const DataTypes::Type* type = DataTypes::Find(name);

	Check(type != nullptr, std::format("there is no type of definitions named {}", name));

	Object object = { type, type->create() };
	ReadInto(content, *type->description, object.value.get(), issues);

	return object;
}

void DataFile::Save(const std::filesystem::path& path, const TypeDescription& type, const void* object)
{
	AssetFile::Write(path, AssetType::Data, version, Write(type, object));
}

void DataFile::ReadSourceInto(const std::filesystem::path& path, const TypeDescription& type, void* object, std::vector<std::string>* issues)
{
	ReadFrom(path, [&](std::span<const std::byte> content) { ReadInto(content, type, object, issues); });
}

DataFile::Object DataFile::ReadAnySource(const std::filesystem::path& path, std::vector<std::string>* issues)
{
	return ReadFrom(path, [&](std::span<const std::byte> content) { return ReadAny(content, issues); });
}

std::shared_ptr<const void> DataFile::Share(const AssetLibrary& library, AssetId id, const TypeDescription& type, std::shared_ptr<void> (*create)())
{
	// by the imported file, as ids may repeat between libraries
	static std::map<std::pair<std::filesystem::path, const TypeDescription*>, std::weak_ptr<const void>> cache;

	const std::filesystem::path file = library.GetFilePath(id, AssetType::Data);

	std::erase_if(cache, [](const auto& entry) { return entry.second.expired(); });

	const auto found = cache.find({ file, &type });

	if (found != cache.end())
		return found->second.lock();

	std::shared_ptr<void> object = create();
	ReadSourceInto(file, type, object.get());

	cache.emplace(std::pair(file, &type), object);

	return object;
}
