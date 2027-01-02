#include "EditorWorldWorkspace.h"

#include "Error/ErrorHandler.h"
#include "Scene/DebugDraw.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

namespace
{
	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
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
}

EditorWorldWorkspace::EditorWorldWorkspace(EditorDocument& document, JobSystem& jobs, Services services)
	:
	m_document(document),
	m_neighbours(document, &jobs),
	m_services(std::move(services))
{
	m_document.SetBeforeClear([this]() { m_neighbours.Clear(); });
}

EditorWorldDocument& EditorWorldWorkspace::GetWorld()
{
	return m_world;
}

const EditorWorldDocument& EditorWorldWorkspace::GetWorld() const
{
	return m_world;
}

const EditorNeighbours& EditorWorldWorkspace::GetNeighbours() const
{
	return m_neighbours;
}

void EditorWorldWorkspace::Report(const std::string& problem)
{
	m_document.Report(problem);
}

bool EditorWorldWorkspace::Open(const std::filesystem::path& root, const std::filesystem::path& file)
{
	if (!m_world.Open(root, file))
	{
		Report(m_world.GetError());
		return false;
	}

	m_isViewSet = false;
	m_isImportOutdated = true;
	showsMap = true;

	return true;
}

bool EditorWorldWorkspace::New(const std::filesystem::path& root, const std::filesystem::path& file)
{
	if (!m_world.New(root, file, WorldDescription().regionSize, {}))
	{
		Report(m_world.GetError());
		return false;
	}

	m_isViewSet = false;
	m_isImportOutdated = true;
	showsMap = true;

	return true;
}

bool EditorWorldWorkspace::Save()
{
	if (!m_world.IsOpen())
		return true;

	if (!m_world.Save())
	{
		Report(m_world.GetError());
		return false;
	}

	NotifyFilesChanged();

	return true;
}

void EditorWorldWorkspace::Close()
{
	m_world.Close();
	m_neighbours.Clear();
	m_open.reset();
	m_outside.clear();
	m_outsideIds.clear();
	m_seams.clear();
	m_unimported.clear();
	m_cell.reset();
	m_removed.reset();
}

void EditorWorldWorkspace::RequestDiscard(std::function<void()> action)
{
	if (!m_world.IsModified())
		m_services.defer(std::move(action));
	else
		m_pending = std::move(action);
}

std::optional<WorldRegionCoordinates> EditorWorldWorkspace::GetOpenRegion() const
{
	return m_open;
}

bool EditorWorldWorkspace::IsAsking() const
{
	return m_pending || m_removed || !m_moveQuestion.empty();
}

void EditorWorldWorkspace::OpenRegion(WorldRegionCoordinates region)
{
	if (m_world.IsMissing(region))
	{
		Report(std::format("The scene of the region {}, {} is missing", region.x, region.z));
		return;
	}

	const std::filesystem::path path = m_world.GetScenePath(region);
	std::error_code error;

	if (!std::filesystem::equivalent(path, m_document.GetPath(), error))
		m_services.openScene(path);
}

bool EditorWorldWorkspace::NewRegion(WorldRegionCoordinates region)
{
	if (!m_world.IsOpen() || m_world.FindRegion(region) != nullptr)
		return false;

	const std::filesystem::path path = m_world.MakeScenePath(region);

	const std::string problem = Try([&]()
		{
			SceneEnvironment environment;
			PostProcessSettings postProcess;
			EditorDocument::SetNewSceneLook(environment, postProcess);

			EditorRegions::CreateScene(path, environment, postProcess);
		});

	if (!problem.empty())
	{
		Report(std::format("The region can't be made: {}", problem));
		return false;
	}

	if (!m_world.AddRegion(region, path))
	{
		Report(m_world.GetError());
		return false;
	}

	return true;
}

bool EditorWorldWorkspace::CopyRegion(WorldRegionCoordinates from, WorldRegionCoordinates to)
{
	if (m_world.IsMissing(from) || m_world.FindRegion(to) != nullptr)
		return false;

	const std::filesystem::path path = m_world.MakeScenePath(to);
	const float size = m_world.GetDescription().regionSize;

	const std::string problem = Try([&]()
		{
			EditorRegions::CopyScene(m_world.GetScenePath(from), path,
				{ static_cast<float>(to.x - from.x) * size, 0.0f, static_cast<float>(to.z - from.z) * size }, m_document.GetContext());
		});

	if (!problem.empty())
	{
		Report(std::format("The region can't be copied: {}", problem));
		return false;
	}

	if (!m_world.AddRegion(to, path))
	{
		Report(m_world.GetError());
		return false;
	}

	return true;
}

bool EditorWorldWorkspace::MoveRegion(WorldRegionCoordinates from, WorldRegionCoordinates to)
{
	if (m_world.IsMissing(from) || m_world.FindRegion(to) != nullptr)
		return false;

	// the open one would not be the file of the region anymore
	if (m_open == from && m_document.IsModified())
	{
		Report("Save the open region before it is moved");
		return false;
	}

	const std::filesystem::path path = m_world.MakeScenePath(to);
	const float size = m_world.GetDescription().regionSize;
	const bool wasOpen = m_open == from;

	const std::string problem = Try([&]()
		{
			EditorRegions::CopyScene(m_world.GetScenePath(from), path,
				{ static_cast<float>(to.x - from.x) * size, 0.0f, static_cast<float>(to.z - from.z) * size }, m_document.GetContext());
		});

	if (!problem.empty())
	{
		Report(std::format("The region can't be moved: {}", problem));
		return false;
	}

	if (!m_world.MoveRegion(from, to, path))
	{
		Report(m_world.GetError());
		return false;
	}

	if (wasOpen)
		m_services.openScene(path);

	return true;
}

void EditorWorldWorkspace::RemoveRegion(WorldRegionCoordinates region)
{
	if (!m_world.RemoveRegion(region))
		Report(m_world.GetError());
}

const std::vector<EditorRegions::Outside>& EditorWorldWorkspace::GetOutside() const
{
	return m_outside;
}

bool EditorWorldWorkspace::IsOutside(std::uint64_t id) const
{
	return m_outsideIds.contains(id);
}

const std::vector<EditorRegions::Seam>& EditorWorldWorkspace::GetSeams() const
{
	return m_seams;
}

void EditorWorldWorkspace::AskToMove()
{
	std::map<std::pair<int, int>, size_t> counts;
	size_t lost = 0;

	for (const EditorRegions::Outside& outside : m_outside)
		if (m_document.IsSelected(outside.id))
		{
			if (m_world.IsMissing(outside.region))
				lost++;
			else
				counts[{ outside.region.x, outside.region.z }]++;
		}

	if (counts.empty())
	{
		Report(lost != 0 ? "The objects stand where the world has no region: make one there first"
			: "None of the selected objects stands outside of the region");
		return;
	}

	m_moveQuestion.clear();

	for (const auto& [place, count] : counts)
		m_moveQuestion += std::format("{} to the region {}, {}\n", count == 1 ? std::string("1 object") : std::format("{} objects", count),
			place.first, place.second);

	if (lost != 0)
		m_moveQuestion += std::format("{} stay: there is no region where they are\n", lost);
}

bool EditorWorldWorkspace::MoveSelected()
{
	std::map<std::pair<int, int>, EditorMoveToRegionCommand::Target> targets;

	for (const EditorRegions::Outside& outside : m_outside)
		if (m_document.IsSelected(outside.id) && !m_world.IsMissing(outside.region))
		{
			EditorMoveToRegionCommand::Target& target = targets[{ outside.region.x, outside.region.z }];
			target.scene = m_world.GetScenePath(outside.region);
			target.ids.push_back(outside.id);
		}

	std::vector<EditorMoveToRegionCommand::Target> list;

	for (auto& [place, target] : targets)
		list.push_back(std::move(target));

	if (list.empty() || !m_document.Execute(std::make_unique<EditorMoveToRegionCommand>(std::move(list))))
		return false;

	m_document.ClearSelection();
	m_neighbours.CheckFiles();
	NotifyFilesChanged();

	return true;
}

void EditorWorldWorkspace::TakeSeams()
{
	// one step of undo for each edge

	for (const EditorRegions::Seam& seam : m_seams)
		if (seam.isSameGrid)
			m_document.Execute(std::make_unique<EditorTakeEdgeCommand>(m_document, seam));

	m_frames = 0;
}

void EditorWorldWorkspace::NotifyFilesChanged()
{
	m_isImportOutdated = true;
}

void EditorWorldWorkspace::Update()
{
	if (!m_world.IsOpen())
		return;

	// the scene can be of another region now, or one of none
	const std::optional<WorldRegionCoordinates> open = m_world.FindRegionOfScene(m_document.GetPath());
	const bool isNewScene = m_document.GetLoadCount() != m_loadCount;

	if (open && (isNewScene || open != m_open))
	{
		if (isNewScene)
			LookAtRegion(*open);

		m_view = { static_cast<float>(open->x) + 0.5f, static_cast<float>(open->z) + 0.5f };
		m_isViewSet = true;
	}

	const int shownRings = showsNeighbours ? rings : 0;
	const bool isOtherRegion = open != m_open || isNewScene || m_revision != m_world.GetRevision() || shownRings != m_ringsShown;

	m_ringsShown = shownRings;

	m_open = open;
	m_loadCount = m_document.GetLoadCount();
	m_revision = m_world.GetRevision();

	// the nearest first
	std::vector<EditorNeighbours::Region> around;

	if (open)
		for (int ring = 1; ring <= shownRings; ring++)
			for (int z = -ring; z <= ring; z++)
				for (int x = -ring; x <= ring; x++)
				{
					if ((std::max)(std::abs(x), std::abs(z)) != ring)
						continue;

					const WorldRegionCoordinates place = { open->x + x, open->z + z };

					if (!m_world.IsMissing(place))
						around.push_back({ place, m_world.GetScenePath(place) });
				}

	// those of the open region are in the middle of the list anyway, the others stay as they are
	if (isOtherRegion || m_frames % 30 == 0)
		m_neighbours.SetRegions(std::move(around));

	m_neighbours.SetSun(open.has_value());
	m_neighbours.Update();

	if (isOtherRegion || m_documentRevision != m_document.GetRevision() || m_frames % 15 == 0)
		Refresh();

	m_documentRevision = m_document.GetRevision();
	m_frames++;

	// what has to be imported
	const bool isImporting = m_services.isImporting();

	if (m_wasImporting && !isImporting)
		m_isImportOutdated = true;

	m_wasImporting = isImporting;

	if (m_wasModified && !m_document.IsModified())
		m_isImportOutdated = true;

	m_wasModified = m_document.IsModified();

	if (m_isImportOutdated && !isImporting)
	{
		m_unimported = m_world.FindUnimported(m_services.getContentFolder());
		m_isImportOutdated = false;
	}
}

void EditorWorldWorkspace::Refresh()
{
	m_outside.clear();
	m_outsideIds.clear();
	m_seams.clear();

	if (!m_open)
		return;

	m_outside = EditorRegions::FindOutside(m_document, m_world.GetDescription(), *m_open);

	for (const EditorRegions::Outside& outside : m_outside)
		m_outsideIds.insert(outside.id);

	m_seams = EditorRegions::FindSeams(m_document);
}

void EditorWorldWorkspace::LookAtRegion(WorldRegionCoordinates region)
{
	const EditorRegions::Square square = EditorRegions::GetSquare(m_world.GetDescription(), region);
	const DirectX::XMFLOAT2 middle = square.GetMiddle();
	const float size = m_world.GetDescription().regionSize;
	const float ground = EditorRegions::GetGroundHeight(m_document, middle.x, middle.y).value_or(0.0f);

	// from the south, so that the whole region is ahead
	m_services.setCamera({ middle.x, ground + size * 0.45f, middle.y - size * 0.7f }, std::atan2(0.45f, 0.7f));
}

void EditorWorldWorkspace::DrawBorder()
{
	if (!m_open)
		return;

	DebugDraw& debugDraw = m_document.GetScene().GetDebugDraw();
	const EditorRegions::Square square = EditorRegions::GetSquare(m_world.GetDescription(), *m_open);
	constexpr int steps = 64;

	const DirectX::XMFLOAT2 corners[] = { square.low, { square.high.x, square.low.y }, square.high, { square.low.x, square.high.y }, square.low };

	for (int side = 0; side < 4; side++)
	{
		DirectX::XMFLOAT3 last = {};

		for (int i = 0; i <= steps; i++)
		{
			const float part = static_cast<float>(i) / steps;
			const float x = corners[side].x + (corners[side + 1].x - corners[side].x) * part;
			const float z = corners[side].y + (corners[side + 1].y - corners[side].y) * part;
			const DirectX::XMFLOAT3 point = { x, EditorRegions::GetGroundHeight(m_document, x, z).value_or(0.0f) + 0.3f, z };

			if (i > 0)
				debugDraw.Line(last, point, { { 1.0f, 0.85f, 0.1f }, 0.0f, DebugDepth::Tested });

			last = point;
		}
	}

	// edges which don't fit, also where they are behind the ground
	for (const EditorRegions::Seam& seam : m_seams)
	{
		const bool isAlongZ = seam.edge == TerrainEdge::LowX || seam.edge == TerrainEdge::HighX;
		const float x = seam.edge == TerrainEdge::HighX ? square.high.x : square.low.x;
		const float z = seam.edge == TerrainEdge::HighZ ? square.high.y : square.low.y;
		DirectX::XMFLOAT3 last = {};

		for (int i = 0; i <= steps; i++)
		{
			const float along = m_world.GetDescription().regionSize * static_cast<float>(i) / steps;
			const DirectX::XMFLOAT2 place = { isAlongZ ? x : square.low.x + along, isAlongZ ? square.low.y + along : z };
			const DirectX::XMFLOAT3 point = { place.x, EditorRegions::GetGroundHeight(m_document, place.x, place.y).value_or(0.0f) + 0.6f, place.y };

			if (i > 0)
				debugDraw.Line(last, point, { { 1.0f, 0.1f, 0.05f }, 0.0f, DebugDepth::AlwaysVisible });

			last = point;
		}
	}
}
