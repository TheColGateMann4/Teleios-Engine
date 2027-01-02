#include "EditorProject.h"

#include "Assets/AssetTypes.h"
#include "Error/ErrorHandler.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <unordered_set>

namespace
{
	constexpr const char* assetListName = "AssetList.txt";
	constexpr const char* settingsName = "recent.txt";

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	std::filesystem::path FromText(const std::string& text)
	{
		return std::filesystem::path(std::u8string(text.begin(), text.end()));
	}

	std::wstring ToLower(std::wstring text)
	{
		for (wchar_t& character : text)
			if (character >= L'A' && character <= L'Z')
				character += L'a' - L'A';

		return text;
	}

	bool IsSkipped(const std::filesystem::path& folder)
	{
		const std::wstring name = ToLower(folder.filename().wstring());

		return name == L"build" || name == L"vcpkg_installed" || name == L"thirdparty" || name.starts_with(L".");
	}

	bool HasTypes(const std::filesystem::path& folder)
	{
		std::error_code error;

		for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error))
			if (ToLower(entry->path().extension().wstring()) == L".types")
				return true;

		return false;
	}

	// what the structs and enums of an appended schema refer to moves by what was there before
	void Append(TypeSchema& schema, TypeSchema added, std::unordered_set<std::string>& names, std::vector<std::string>& issues)
	{
		const std::uint32_t structOffset = static_cast<std::uint32_t>(schema.structs.size());
		const std::uint32_t enumOffset = static_cast<std::uint32_t>(schema.enums.size());

		for (SchemaStruct& type : added.structs)
		{
			for (SchemaField& field : type.fields)
				if (field.value.kind == ValueKind::Struct)
					field.value.index += structOffset;
				else if (field.value.kind == ValueKind::Enum)
					field.value.index += enumOffset;

			schema.structs.push_back(std::move(type));
		}

		for (SchemaEnum& enumeration : added.enums)
			schema.enums.push_back(std::move(enumeration));

		for (const std::uint32_t index : added.types)
		{
			const std::string& name = schema.structs[index + structOffset].name;

			if (names.insert(name).second)
				schema.types.push_back(index + structOffset);
			else
				issues.push_back(std::format("The type {} is in two .types files, the first one counts", name));
		}
	}
}

std::filesystem::path EditorProjects::FindRoot(const std::filesystem::path& fileOrFolder)
{
	std::error_code error;
	const std::filesystem::path path = std::filesystem::absolute(fileOrFolder, error).lexically_normal();

	if (std::filesystem::is_directory(path, error))
		return path;

	for (std::filesystem::path folder = path.parent_path(); folder.has_relative_path(); folder = folder.parent_path())
	{
		// the list is in the Assets folder of the project
		if (std::filesystem::exists(folder / assetListName, error))
			return ToLower(folder.filename().wstring()) == L"assets" ? folder.parent_path() : folder;

		if (std::filesystem::exists(folder / "Assets" / assetListName, error) || HasTypes(folder))
			return folder;
	}

	return path.parent_path();
}

EditorProject EditorProjects::Scan(const std::filesystem::path& root)
{
	EditorProject project;
	project.root = root;

	std::error_code error;

	for (std::filesystem::recursive_directory_iterator entry(root, std::filesystem::directory_options::skip_permission_denied, error), end;
		!error && entry != end; entry.increment(error))
	{
		if (entry->is_directory(error))
		{
			if (IsSkipped(entry->path()))
				entry.disable_recursion_pending();

			continue;
		}

		const std::wstring extension = ToLower(entry->path().extension().wstring());

		if (extension == L".scene")
			project.scenes.push_back(entry->path());
		else if (extension == L".types")
			project.types.push_back(entry->path());
		else if (extension == L".rml")
			project.documents.push_back(entry->path());
	}

	std::ranges::sort(project.scenes);
	std::ranges::sort(project.types);
	std::ranges::sort(project.documents);

	for (const std::filesystem::path& folder : { root / "Build" / "Content", root / "Content" })
		if (std::filesystem::exists(folder / AssetIndex::fileName, error))
		{
			project.contentFolder = folder;
			break;
		}

	return project;
}

TypeSchema EditorProjects::LoadTypes(const EditorProject& project, std::vector<std::string>& issues)
{
	TypeSchema schema;
	std::unordered_set<std::string> names;

	for (const std::filesystem::path& file : project.types)
	{
		try
		{
			Append(schema, TypeSchema::LoadFromFile(file), names, issues);
		}
		catch (const ErrorHandler::Exception& exception)
		{
			issues.push_back(std::format("{} can't be read: {}", ToText(file.filename()), exception.what()));
		}
		catch (const std::exception& exception)
		{
			issues.push_back(std::format("{} can't be read: {}", ToText(file.filename()), exception.what()));
		}
	}

	return schema;
}

std::string EditorProjects::CheckContent(const std::filesystem::path& contentFolder)
{
	const std::string sky = GetAssetPathKey("Assets/Images/wooden_studio_09_4k.hdr");

	try
	{
		for (const AssetInfo& asset : AssetIndex::Load(contentFolder))
			if (asset.type == AssetType::Texture && GetAssetPathKey(asset.path) == sky)
				return {};
	}
	catch (const ErrorHandler::Exception& exception)
	{
		return std::format("The assets in {} can't be read: {}", ToText(contentFolder), exception.what());
	}
	catch (const std::exception& exception)
	{
		return std::format("The assets in {} can't be read: {}", ToText(contentFolder), exception.what());
	}

	return std::format("The assets in {} lack the sky picture of the engine, Assets/Images/wooden_studio_09_4k.hdr", ToText(contentFolder));
}

std::filesystem::path EditorSettings::GetDefaultFolder()
{
	std::wstring folder(32768, L'\0');
	folder.resize(GetEnvironmentVariableW(L"LOCALAPPDATA", folder.data(), static_cast<DWORD>(folder.size())));

	return std::filesystem::path(folder) / "Teleios Editor";
}

EditorSettings::EditorSettings(std::filesystem::path folder)
	:
	m_folder(std::move(folder))
{
	std::ifstream file(m_folder / settingsName);

	for (std::string line; std::getline(file, line) && m_recent.size() < maxRecent;)
		if (!line.empty())
			m_recent.push_back(FromText(line));
}

const std::filesystem::path& EditorSettings::GetFolder() const
{
	return m_folder;
}

const std::vector<std::filesystem::path>& EditorSettings::GetRecent() const
{
	return m_recent;
}

void EditorSettings::AddRecent(const std::filesystem::path& path)
{
	std::error_code error;
	const std::filesystem::path added = std::filesystem::absolute(path, error).lexically_normal();

	std::erase_if(m_recent, [&](const std::filesystem::path& other) { return ToLower(other.wstring()) == ToLower(added.wstring()); });
	m_recent.insert(m_recent.begin(), added);
	m_recent.resize((std::min)(m_recent.size(), maxRecent));

	std::filesystem::create_directories(m_folder, error);

	std::ofstream file(m_folder / settingsName, std::ios::trunc);

	for (const std::filesystem::path& entry : m_recent)
		file << ToText(entry) << '\n';
}
