#include "AssetList.h"
#include "Assets/AssetFile.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <format>
#include <set>
#include <tuple>
#include <unordered_set>

namespace
{
	using EntryKey = std::tuple<std::string, AssetType, AssetSettings>;

	EntryKey GetKey(const AssetListEntry& entry)
	{
		return { GetAssetPathKey(entry.path), entry.type, entry.settings };
	}

	bool IsBefore(const AssetListEntry& left, const AssetListEntry& right)
	{
		return std::tie(left.path, left.type, left.settings) < std::tie(right.path, right.type, right.settings);
	}

	bool HasSeparator(std::string_view text)
	{
		return text.find_first_of("\t\r\n") != std::string_view::npos;
	}

	// what is wrong with the path, or nullptr
	const char* CheckPath(std::string_view path)
	{
		if (path.empty())
			return "path is empty";

		if (HasSeparator(path))
			return "path contains a tab or a line break";

		if (path.front() == '#')
			return "path starts with #, which marks comments";

		if (path.front() == '/' || path.find(':') != std::string_view::npos)
			return "path is absolute";

		for (size_t begin = 0; begin <= path.size();)
		{
			const size_t end = std::min(path.find('/', begin), path.size());
			const std::string_view part = path.substr(begin, end - begin);

			if (part == "..")
				return "path contains ..";

			// they would be another spelling of the same file
			if (part.empty() || part == ".")
				return "path contains an empty part or .";

			begin = end + 1;
		}

		return nullptr;
	}

	const char* CheckEntry(const AssetListEntry& entry)
	{
		if (const char* problem = CheckPath(entry.path))
			return problem;

		if (!entry.id.IsValid())
			return "id is 0";

		if (GetAssetTypeName(entry.type).empty())
			return "type is unknown";

		for (const auto& [name, value] : entry.settings)
			if (name.empty() || name.find('=') != std::string::npos || HasSeparator(name) || HasSeparator(value))
				return "setting has a wrong name or value";

		return nullptr;
	}

	bool IsConflictMarker(std::string_view line)
	{
		return line.starts_with("<<<<<<<") || line.starts_with("=======") || line.starts_with(">>>>>>>") || line.starts_with("|||||||");
	}

	std::vector<std::string_view> Split(std::string_view line)
	{
		std::vector<std::string_view> fields;

		for (size_t begin = 0; begin <= line.size();)
		{
			const size_t end = std::min(line.find('\t', begin), line.size());
			fields.push_back(line.substr(begin, end - begin));
			begin = end + 1;
		}

		return fields;
	}
}

AssetList AssetList::Parse(std::string_view text, const std::string& name)
{
	AssetList list;

	std::unordered_set<AssetId> ids;
	std::set<EntryKey> keys;

	// which editors on Windows like to add
	if (text.starts_with("\xEF\xBB\xBF"))
		text.remove_prefix(3);

	size_t lineNumber = 0;

	const auto fail = [&](const std::string& reason)
		{
			THROW_INTERNAL_ERROR(std::format("{} line {}: {}", name, lineNumber, reason).c_str());
		};

	for (size_t begin = 0; begin < text.size();)
	{
		const size_t end = std::min(text.find('\n', begin), text.size());
		std::string_view line = text.substr(begin, end - begin);
		begin = end + 1;
		lineNumber++;

		if (line.ends_with('\r'))
			line.remove_suffix(1);

		if (IsConflictMarker(line))
			fail("conflict of git which was not resolved");

		if (line.empty() || line.front() == '#')
		{
			if (list.m_entries.empty())
				list.m_header.emplace_back(line);

			continue;
		}

		const std::vector<std::string_view> fields = Split(line);

		if (fields.size() < 3)
			fail("expected path, id and type, separated by tabs");

		AssetListEntry entry;
		entry.path = NormalizeAssetPath(fields[0]);

		const std::optional<AssetId> id = AssetId::FromString(fields[1]);

		if (!id)
			fail(std::format("wrong id {}", fields[1]));

		entry.id = *id;

		const std::optional<AssetType> type = FindAssetType(fields[2]);

		if (!type)
			fail(std::format("unknown type {}", fields[2]));

		entry.type = *type;

		for (size_t i = 3; i < fields.size(); i++)
		{
			const size_t separator = fields[i].find('=');

			if (separator == std::string_view::npos)
				fail(std::format("setting {} has no =", fields[i]));

			if (!entry.settings.emplace(fields[i].substr(0, separator), fields[i].substr(separator + 1)).second)
				fail(std::format("setting {} is there twice", fields[i].substr(0, separator)));
		}

		if (const char* problem = CheckEntry(entry))
			fail(problem);

		if (!ids.insert(entry.id).second)
			fail(std::format("id {} is used twice", fields[1]));

		if (!keys.insert(GetKey(entry)).second)
			fail(std::format("{} is there twice with the same type and settings", entry.path));

		list.m_entries.push_back(std::move(entry));
	}

	std::sort(list.m_entries.begin(), list.m_entries.end(), IsBefore);

	return list;
}

AssetList AssetList::Load(const std::filesystem::path& path)
{
	const std::optional<std::string> text = AssetFile::ReadText(path);

	THROW_INTERNAL_ERROR_IF(("Could not read " + path.string()).c_str(), !text);

	return Parse(*text, path.string());
}

std::string AssetList::ToText() const
{
	std::string text;

	for (const std::string& line : m_header)
		text += line + '\n';

	for (const AssetListEntry& entry : m_entries)
	{
		text += entry.path + '\t' + entry.id.ToString() + '\t';
		text += GetAssetTypeName(entry.type);

		for (const auto& [name, value] : entry.settings)
			text += '\t' + name + '=' + value;

		text += '\n';
	}

	return text;
}

bool AssetList::Save(const std::filesystem::path& path) const
{
	const std::string text = ToText();

	// git may have checked the file out with CRLF, which is no change
	if (std::optional<std::string> oldText = AssetFile::ReadText(path))
	{
		std::erase(*oldText, '\r');

		if (*oldText == text)
			return false;
	}

	AssetFile::WriteAtomically(path, std::as_bytes(std::span(text)));

	return true;
}

AssetId AssetList::Add(std::string_view path, AssetType type, AssetSettings settings)
{
	AssetId id = AssetId::Create();

	while (Find(id) != nullptr)
		id = AssetId::Create();

	Add({ std::string(path), id, type, std::move(settings) });

	return id;
}

void AssetList::Add(AssetListEntry entry)
{
	entry.path = NormalizeAssetPath(entry.path);

	if (const char* problem = CheckEntry(entry))
	{
		THROW_INTERNAL_ERROR(std::format("Asset {} can't be added: {}", entry.path, problem).c_str());
	}

	THROW_INTERNAL_ERROR_IF(("Id of an asset is used already: " + entry.id.ToString()).c_str(), Find(entry.id) != nullptr);
	THROW_INTERNAL_ERROR_IF(("Asset is listed already: " + entry.path).c_str(), Find(entry.path, entry.type, entry.settings) != nullptr);

	const auto position = std::upper_bound(m_entries.begin(), m_entries.end(), entry, IsBefore);
	m_entries.insert(position, std::move(entry));
}

bool AssetList::Remove(AssetId id)
{
	return std::erase_if(m_entries, [id](const AssetListEntry& entry) { return entry.id == id; }) != 0;
}

const AssetListEntry* AssetList::Find(std::string_view path, AssetType type, const AssetSettings& settings) const
{
	const std::string key = GetAssetPathKey(path);

	for (const AssetListEntry& entry : m_entries)
		if (entry.type == type && entry.settings == settings && GetAssetPathKey(entry.path) == key)
			return &entry;

	return nullptr;
}

const AssetListEntry* AssetList::Find(AssetId id) const
{
	for (const AssetListEntry& entry : m_entries)
		if (entry.id == id)
			return &entry;

	return nullptr;
}

const std::vector<AssetListEntry>& AssetList::GetEntries() const
{
	return m_entries;
}
