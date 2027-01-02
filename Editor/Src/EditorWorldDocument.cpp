#include "EditorWorldDocument.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetList.h"
#include "Assets/DataFile.h"
#include "Error/ErrorHandler.h"
#include "Scene/SceneFile.h"

#include <cmath>
#include <format>

namespace
{
	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.generic_u8string();

		return std::string(text.begin(), text.end());
	}

	std::filesystem::path FromText(const std::string& text)
	{
		return std::filesystem::path(std::u8string(text.begin(), text.end()));
	}

	std::filesystem::path GetListPath(const std::filesystem::path& root)
	{
		return root / "Assets" / "AssetList.txt";
	}

	// from the root, empty for a file which is not below it
	std::filesystem::path GetRelative(const std::filesystem::path& root, const std::filesystem::path& file)
	{
		std::error_code error;
		std::filesystem::path relative = std::filesystem::absolute(file, error).lexically_normal().lexically_relative(root.lexically_normal());

		if (relative.empty() || *relative.begin() == "..")
			return {};

		return relative;
	}

	// what 'action' throws, empty if it did not
	template<class Action>
	std::string Try(Action action)
	{
		try
		{
			action();
		}
		catch (const ErrorHandler::Exception& exception)
		{
			return exception.what();
		}
		catch (const std::exception& exception)
		{
			return exception.what();
		}

		return {};
	}

	std::vector<std::byte> ToContent(const WorldDescription& description)
	{
		return DataFile::Write(description);
	}
}

const std::string& EditorWorldDocument::GetError() const
{
	return m_error;
}

bool EditorWorldDocument::Fail(std::string error)
{
	m_error = std::move(error);

	return false;
}

bool EditorWorldDocument::New(const std::filesystem::path& root, const std::filesystem::path& file, float regionSize, DirectX::XMFLOAT2 origin)
{
	std::error_code error;

	if (std::filesystem::exists(file, error))
		return Fail(std::format("{} is there already", ToText(file)));

	if (GetRelative(root, file).empty())
		return Fail(std::format("{} is not in the folder of the game", ToText(file)));

	WorldDescription description;
	description.regionSize = regionSize;
	description.origin = origin;

	const std::string problem = Try([&]()
		{
			CheckWorldDescription(description);
			std::filesystem::create_directories(file.parent_path());
			DataFile::Save(file, description);
		});

	if (!problem.empty())
		return Fail(problem);

	return Open(root, file) && Register(m_path, false) != 0;
}

bool EditorWorldDocument::Open(const std::filesystem::path& root, const std::filesystem::path& file)
{
	WorldDescription description;

	const std::string problem = Try([&]()
		{
			description = DataFile::ReadSource<WorldDescription>(file);
			CheckWorldDescription(description);
		});

	if (!problem.empty())
		return Fail(std::format("{} is no world: {}", ToText(file), problem));

	Close();

	std::error_code error;
	m_root = std::filesystem::absolute(root, error).lexically_normal();
	m_path = std::filesystem::absolute(file, error).lexically_normal();
	m_description = std::move(description);
	m_saved = ToContent(m_description);
	m_revision++;
	ReadAssetList();

	return true;
}

bool EditorWorldDocument::Restore(const std::filesystem::path& root, const std::filesystem::path& copy, const std::filesystem::path& file)
{
	WorldDescription description;

	const std::string problem = Try([&]()
		{
			description = DataFile::ReadSource<WorldDescription>(copy);
			CheckWorldDescription(description);
		});

	if (!problem.empty())
		return Fail(std::format("The copy of the world can't be read: {}", problem));

	if (!Open(root, file))
		return false;

	return Change(std::move(description));
}

bool EditorWorldDocument::Save()
{
	if (!IsOpen())
		return Fail("No world is open");

	const std::string problem = Try([&]() { DataFile::Save(m_path, m_description); });

	if (!problem.empty())
		return Fail(std::format("{} could not be saved: {}", ToText(m_path), problem));

	m_saved = ToContent(m_description);

	// the game loads it as an asset
	return Register(m_path, false) != 0;
}

void EditorWorldDocument::Close()
{
	m_root.clear();
	m_path.clear();
	m_description = {};
	m_scenes.clear();
	m_undo.clear();
	m_redo.clear();
	m_saved.clear();
	m_revision++;
}

bool EditorWorldDocument::IsOpen() const
{
	return !m_path.empty();
}

bool EditorWorldDocument::IsModified() const
{
	return IsOpen() && ToContent(m_description) != m_saved;
}

const std::filesystem::path& EditorWorldDocument::GetPath() const
{
	return m_path;
}

const std::filesystem::path& EditorWorldDocument::GetRoot() const
{
	return m_root;
}

std::string EditorWorldDocument::GetName() const
{
	return ToText(m_path.stem());
}

const WorldDescription& EditorWorldDocument::GetDescription() const
{
	return m_description;
}

std::uint64_t EditorWorldDocument::GetRevision() const
{
	return m_revision;
}

const WorldRegionDescription* EditorWorldDocument::FindRegion(WorldRegionCoordinates region) const
{
	for (const WorldRegionDescription& description : m_description.regions)
		if (description.x == region.x && description.z == region.z)
			return &description;

	return nullptr;
}

std::filesystem::path EditorWorldDocument::GetScenePath(WorldRegionCoordinates region) const
{
	const WorldRegionDescription* description = FindRegion(region);

	if (description == nullptr)
		return {};

	const auto found = m_scenes.find(description->scene.id);

	return found != m_scenes.end() ? (m_root / FromText(found->second)).lexically_normal() : std::filesystem::path();
}

bool EditorWorldDocument::IsMissing(WorldRegionCoordinates region) const
{
	const std::filesystem::path path = GetScenePath(region);
	std::error_code error;

	return path.empty() || !std::filesystem::is_regular_file(path, error);
}

std::optional<WorldRegionCoordinates> EditorWorldDocument::FindRegionOfScene(const std::filesystem::path& scene) const
{
	if (scene.empty())
		return std::nullopt;

	std::error_code error;
	const std::string key = GetAssetPathKey(ToText(GetRelative(m_root, scene)));

	for (const WorldRegionDescription& region : m_description.regions)
		if (const auto found = m_scenes.find(region.scene.id); found != m_scenes.end() && GetAssetPathKey(found->second) == key)
			return WorldRegionCoordinates{ region.x, region.z };

	return std::nullopt;
}

std::filesystem::path EditorWorldDocument::MakeScenePath(WorldRegionCoordinates region) const
{
	const std::filesystem::path folder = m_path.parent_path() / m_path.stem();
	const std::string name = std::format("Region_{}_{}", region.x, region.z);

	std::filesystem::path path = folder / (name + ".scene");
	std::error_code error;

	// one of a region which was removed is kept
	for (int i = 2; std::filesystem::exists(path, error); i++)
		path = folder / std::format("{}_{}.scene", name, i);

	return path;
}

bool EditorWorldDocument::Change(WorldDescription description)
{
	const std::string problem = Try([&]() { CheckWorldDescription(description); });

	if (!problem.empty())
		return Fail(problem);

	m_undo.push_back(std::exchange(m_description, std::move(description)));
	m_redo.clear();
	m_revision++;

	return true;
}

bool EditorWorldDocument::SetRegionSize(float size)
{
	if (!m_description.regions.empty())
		return Fail("The size of regions can't change while there are some");

	if (size == m_description.regionSize)
		return false;

	WorldDescription description = m_description;
	description.regionSize = size;

	return Change(std::move(description));
}

bool EditorWorldDocument::SetOrigin(DirectX::XMFLOAT2 origin)
{
	if (!m_description.regions.empty())
		return Fail("The origin can't change while there are regions");

	if (origin.x == m_description.origin.x && origin.y == m_description.origin.y)
		return false;

	WorldDescription description = m_description;
	description.origin = origin;

	return Change(std::move(description));
}

bool EditorWorldDocument::AddRegion(WorldRegionCoordinates region, const std::filesystem::path& scene)
{
	if (!IsOpen())
		return Fail("No world is open");

	if (FindRegion(region) != nullptr)
		return Fail(std::format("There is a region at {}, {} already", region.x, region.z));

	const std::uint64_t id = Register(scene, true);

	if (id == 0)
		return false;

	WorldDescription description = m_description;
	description.regions.push_back({ region.x, region.z, { id } });

	return Change(std::move(description));
}

bool EditorWorldDocument::RemoveRegion(WorldRegionCoordinates region)
{
	WorldDescription description = m_description;

	if (std::erase_if(description.regions, [&](const WorldRegionDescription& found) { return found.x == region.x && found.z == region.z; }) == 0)
		return Fail(std::format("There is no region at {}, {}", region.x, region.z));

	return Change(std::move(description));
}

bool EditorWorldDocument::MoveRegion(WorldRegionCoordinates from, WorldRegionCoordinates to, const std::filesystem::path& scene)
{
	if (FindRegion(from) == nullptr || FindRegion(to) != nullptr)
		return Fail("A region can only be moved to a free place");

	const std::uint64_t id = Register(scene, true);

	if (id == 0)
		return false;

	WorldDescription description = m_description;

	for (WorldRegionDescription& region : description.regions)
		if (region.x == from.x && region.z == from.z)
			region = { to.x, to.z, { id } };

	return Change(std::move(description));
}

bool EditorWorldDocument::CanUndo() const
{
	return !m_undo.empty();
}

bool EditorWorldDocument::CanRedo() const
{
	return !m_redo.empty();
}

bool EditorWorldDocument::Undo()
{
	if (m_undo.empty())
		return false;

	m_redo.push_back(std::exchange(m_description, std::move(m_undo.back())));
	m_undo.pop_back();
	m_revision++;

	return true;
}

bool EditorWorldDocument::Redo()
{
	if (m_redo.empty())
		return false;

	m_undo.push_back(std::exchange(m_description, std::move(m_redo.back())));
	m_redo.pop_back();
	m_revision++;

	return true;
}

std::uint64_t EditorWorldDocument::Register(const std::filesystem::path& file, bool isScene)
{
	const std::filesystem::path relative = GetRelative(m_root, file);

	if (relative.empty())
	{
		Fail(std::format("{} is not in the folder of the game", ToText(file)));

		return 0;
	}

	const AssetType type = isScene ? AssetType::Scene : AssetType::Data;
	std::uint64_t id = 0;

	const std::string problem = Try([&]()
		{
			const std::filesystem::path listPath = GetListPath(m_root);

			// read each time: imports write it too
			AssetList list = std::filesystem::exists(listPath) ? AssetList::Load(listPath) : AssetList();

			if (const AssetListEntry* entry = list.Find(ToText(relative), type))
				id = entry->id.GetValue();
			else
			{
				id = list.Add(ToText(relative), type).GetValue();
				std::filesystem::create_directories(listPath.parent_path());
				list.Save(listPath);
			}
		});

	if (!problem.empty())
	{
		Fail(std::format("The asset list can't be changed: {}", problem));

		return 0;
	}

	ReadAssetList();

	return id;
}

void EditorWorldDocument::ReadAssetList()
{
	m_scenes.clear();

	const std::string problem = Try([&]()
		{
			const std::filesystem::path listPath = GetListPath(m_root);

			if (!std::filesystem::exists(listPath))
				return;

			const AssetList list = AssetList::Load(listPath);

			for (const AssetListEntry& entry : list.GetEntries())
				if (entry.type == AssetType::Scene)
					m_scenes.emplace(entry.id.GetValue(), entry.path);
		});

	if (!problem.empty())
		m_error = problem;
}

std::vector<std::string> EditorWorldDocument::FindUnimported(const std::filesystem::path& contentFolder) const
{
	if (!IsOpen())
		return {};

	std::map<std::uint64_t, AssetInfo> imported;

	// without an index nothing is
	static_cast<void>(Try([&]()
		{
			for (AssetInfo& asset : AssetIndex::Load(contentFolder))
				imported.emplace(asset.id.GetValue(), std::move(asset));
		}));

	std::vector<std::string> result;

	const auto check = [&](std::uint64_t id, const std::filesystem::path& source, AssetType type, std::uint32_t version)
		{
			std::error_code error;

			if (source.empty() || !std::filesystem::is_regular_file(source, error))
				return;

			const auto found = imported.find(id);
			bool isSame = false;

			if (found != imported.end())
				static_cast<void>(Try([&]()
					{
						isSame = AssetFile::Read(contentFolder / FromText(found->second.fileName), type, version)
							== AssetFile::Read(source, type, version);
					}));

			if (!isSame)
				result.push_back(ToText(GetRelative(m_root, source)));
		};

	// the world itself, by its path
	static_cast<void>(Try([&]()
		{
			const AssetList list = AssetList::Load(GetListPath(m_root));
			const AssetListEntry* entry = list.Find(ToText(GetRelative(m_root, m_path)), AssetType::Data);

			check(entry != nullptr ? entry->id.GetValue() : 0, m_path, AssetType::Data, DataFile::version);
		}));

	for (const WorldRegionDescription& region : m_description.regions)
		check(region.scene.id, GetScenePath({ region.x, region.z }), AssetType::Scene, SceneFile::version);

	return result;
}
