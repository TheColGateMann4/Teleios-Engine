#include "NavigationMesh.h"

#include "Assets/AssetFile.h"
#include "Macros/ErrorMacros.h"
#include "Navigation/NavigationGeometry.h"
#include "Navigation/NavigationInternal.h"
#include "Navigation/NavigationTileBuilder.h"
#include "System/JobSystem.h"

#include <recastnavigation/DetourAlloc.h>
#include <recastnavigation/DetourCommon.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <unordered_map>

namespace
{
	using DirectX::XMFLOAT3;

	constexpr std::uint32_t savedMagic = 0x564E4154; // "TANV" in the data
	constexpr std::uint32_t savedVersion = 1;

	constexpr int queryNodes = 32768;
	constexpr int maxPathPolys = 4096;
	constexpr int maxCorners = 1024;
	constexpr size_t maxInstallsPerUpdate = 16;
	constexpr unsigned int maxDiscards = 4; // in a row, so that a tile which changes all the time is still swapped
	constexpr std::int64_t maxBucketsPerSource = 64;

	// z first, so that ordered containers go row by row
	using TileKey = std::pair<std::int32_t, std::int32_t>;

	TileKey MakeKey(std::int32_t x, std::int32_t z)
	{
		return { z, x };
	}

	struct TileRange
	{
		std::int32_t beginX, endX, beginZ, endZ; // ends are included

		std::int64_t GetCount() const
		{
			return (static_cast<std::int64_t>(endX) - beginX + 1) * (static_cast<std::int64_t>(endZ) - beginZ + 1);
		}

		bool Contains(const TileKey& key) const
		{
			return key.second >= beginX && key.second <= endX && key.first >= beginZ && key.first <= endZ;
		}
	};

	struct Tile
	{
		unsigned int references = 0; // of bounds
		std::uint64_t revision = 0; // of its input
		std::uint64_t jobRevision = 0;
		Job<NavigationTileBuilder::Output> job;
		dtTileRef reference = 0;
		unsigned int discards = 0;
		bool hasFailed = false;
	};

	struct Source
	{
		NavigationSource source;
		NavigationBounds bounds;
	};

	struct QueryContext
	{
		struct Deleter
		{
			void operator()(dtNavMeshQuery* query) const { dtFreeNavMeshQuery(query); }
		};

		std::unique_ptr<dtNavMeshQuery, Deleter> query;
		std::vector<dtPolyRef> polys = std::vector<dtPolyRef>(maxPathPolys);
		std::vector<float> corners = std::vector<float>(3 * maxCorners);
	};

	thread_local std::uint32_t* pRandomState = nullptr;

	float NextRandom()
	{
		std::uint32_t& state = *pRandomState;
		state = state * 747796405u + 2891336453u;

		const std::uint32_t word = ((state >> ((state >> 28) + 4u)) ^ state) * 277803737u;

		return static_cast<float>(((word >> 22) ^ word) >> 8) / 16777216.0f;
	}

	// links are made again by each mesh which takes a tile, so they are no part of the saved bytes
	void ClearLinks(std::vector<std::uint8_t>& data)
	{
		const dtMeshHeader& header = *reinterpret_cast<const dtMeshHeader*>(data.data());

		const size_t headerSize = static_cast<size_t>(dtAlign4(static_cast<int>(sizeof(dtMeshHeader))));
		const size_t vertsSize = static_cast<size_t>(dtAlign4(static_cast<int>(sizeof(float) * 3 * static_cast<size_t>(header.vertCount))));
		const size_t polysSize = static_cast<size_t>(dtAlign4(static_cast<int>(sizeof(dtPoly) * static_cast<size_t>(header.polyCount))));
		const size_t linksSize = static_cast<size_t>(dtAlign4(static_cast<int>(sizeof(dtLink) * static_cast<size_t>(header.maxLinkCount))));

		dtPoly* polys = reinterpret_cast<dtPoly*>(data.data() + headerSize + vertsSize);

		for (int i = 0; i < header.polyCount; i++)
			polys[i].firstLink = 0;

		std::memset(data.data() + headerSize + vertsSize + polysSize, 0, linksSize);
	}

	// whether the bytes are a tile of the library for this place
	bool IsTileData(std::span<const std::byte> data, std::int32_t x, std::int32_t z)
	{
		if (data.size() < sizeof(dtMeshHeader))
			return false;

		dtMeshHeader header;
		std::memcpy(&header, data.data(), sizeof(header));

		if (header.magic != DT_NAVMESH_MAGIC || header.version != DT_NAVMESH_VERSION || header.x != x || header.y != z || header.layer != 0)
			return false;

		const int counts[] = { header.polyCount, header.vertCount, header.maxLinkCount, header.detailMeshCount, header.detailVertCount,
			header.detailTriCount, header.bvNodeCount, header.offMeshConCount };

		for (const int count : counts)
			if (count < 0 || count > (1 << 22))
				return false;

		const auto part = [](size_t size, int count) { return (size * static_cast<size_t>(count) + 3) & ~size_t(3); };

		const size_t size = ((sizeof(dtMeshHeader) + 3) & ~size_t(3)) + part(3 * sizeof(float), header.vertCount) + part(sizeof(dtPoly), header.polyCount)
			+ part(sizeof(dtLink), header.maxLinkCount) + part(sizeof(dtPolyDetail), header.detailMeshCount)
			+ part(3 * sizeof(float), header.detailVertCount) + part(4, header.detailTriCount) + part(sizeof(dtBVNode), header.bvNodeCount)
			+ part(sizeof(dtOffMeshConnection), header.offMeshConCount);

		return size == data.size();
	}

	// generous for any turn
	NavigationBounds GetVolumeBounds(const NavigationVolume& volume, float agentRadius)
	{
		const float reach = std::hypot(volume.halfExtents.x, volume.halfExtents.z) + agentRadius;

		return { { volume.center.x - reach, volume.center.y - volume.halfExtents.y, volume.center.z - reach },
			{ volume.center.x + reach, volume.center.y + volume.halfExtents.y, volume.center.z + reach } };
	}

	template<class T>
	void Append(std::vector<std::byte>& bytes, const T& value)
	{
		const auto* begin = reinterpret_cast<const std::byte*>(&value);
		bytes.insert(bytes.end(), begin, begin + sizeof(value));
	}
}

struct NavigationMesh::Impl
{
	NavigationSettings settings;
	JobSystem* pJobs = nullptr;

	dtNavMesh* navMesh = nullptr;
	std::uint32_t maxTiles = 0;

	// held shared by queries, and exclusive while the mesh changes
	mutable std::shared_mutex meshMutex;

	mutable std::mutex queryMutex;
	mutable std::vector<std::unique_ptr<QueryContext>> freeQueries;

	std::unordered_map<std::uint64_t, Source> sources;
	std::map<TileKey, std::vector<std::uint64_t>> buckets; // sources of each tile
	std::set<std::uint64_t> largeSources; // which touch too many tiles for the buckets
	std::map<std::uint64_t, NavigationVolume> volumes;

	std::map<TileKey, Tile> tiles;
	std::set<TileKey> dirty;
	std::set<TileKey> building;

	std::unordered_map<BoundsId, NavigationBounds> bounds;
	BoundsId nextBoundsId = 1;

	std::uint64_t revision = 0;
	NavigationStatistics statistics;
	std::string error;

	~Impl()
	{
		for (auto& [key, tile] : tiles)
			tile.job.Cancel();

		dtFreeNavMesh(navMesh);
	}

	// a query object for one thread, given back when the lease ends
	class Lease
	{
	public:
		explicit Lease(const Impl& impl)
			:
			m_impl(impl)
		{
			{
				const std::lock_guard lock(impl.queryMutex);

				if (!impl.freeQueries.empty())
				{
					context = std::move(impl.freeQueries.back());
					impl.freeQueries.pop_back();
				}
			}

			if (!context)
			{
				context = std::make_unique<QueryContext>();
				context->query.reset(dtAllocNavMeshQuery());

				THROW_INTERNAL_ERROR_IF("A query of a navigation mesh can't be made",
					!context->query || dtStatusFailed(context->query->init(impl.navMesh, queryNodes)));
			}
		}

		~Lease()
		{
			const std::lock_guard lock(m_impl.queryMutex);
			m_impl.freeQueries.push_back(std::move(context));
		}

		Lease(const Lease&) = delete;

		std::unique_ptr<QueryContext> context;

	private:
		const Impl& m_impl;
	};

	std::int32_t GetTileIndex(float value) const
	{
		return static_cast<std::int32_t>(std::floor(std::clamp(value / settings.tileSize, -1e6f, 1e6f)));
	}

	// tiles whose input a box is part of, with its border. Without it the tiles which the box covers
	TileRange GetRange(const NavigationBounds& box, float border) const
	{
		TileRange range = { GetTileIndex(box.min.x - border), GetTileIndex(box.max.x + border),
			GetTileIndex(box.min.z - border), GetTileIndex(box.max.z + border) };

		// a box which ends on a border doesn't reach into the next tile
		if (border == 0.0f)
		{
			if (range.endX > range.beginX && static_cast<float>(range.endX) * settings.tileSize == box.max.x)
				range.endX--;

			if (range.endZ > range.beginZ && static_cast<float>(range.endZ) * settings.tileSize == box.max.z)
				range.endZ--;
		}

		return range;
	}

	// calls function(key, tile) for the tiles of the range which have a record
	template<class Function>
	void ForEachTile(const TileRange& range, const Function& function)
	{
		if (range.GetCount() < static_cast<std::int64_t>(tiles.size()))
		{
			for (std::int32_t z = range.beginZ; z <= range.endZ; z++)
				for (std::int32_t x = range.beginX; x <= range.endX; x++)
					if (const auto found = tiles.find(MakeKey(x, z)); found != tiles.end())
						function(found->first, found->second);
		}
		else
		{
			for (auto& [key, tile] : tiles)
				if (range.Contains(key))
					function(key, tile);
		}
	}

	void Mark(const NavigationBounds& box)
	{
		ForEachTile(GetRange(box, NavigationTileBuilder::GetBorder(settings)), [&](const TileKey& key, Tile& tile)
			{
				tile.revision++;
				dirty.insert(key);
			});
	}

	void Index(std::uint64_t id, const NavigationBounds& box, bool isAdded)
	{
		const TileRange range = GetRange(box, NavigationTileBuilder::GetBorder(settings));

		if (range.GetCount() > maxBucketsPerSource)
		{
			if (isAdded)
				largeSources.insert(id);
			else
				largeSources.erase(id);

			return;
		}

		for (std::int32_t z = range.beginZ; z <= range.endZ; z++)
			for (std::int32_t x = range.beginX; x <= range.endX; x++)
			{
				std::vector<std::uint64_t>& bucket = buckets[MakeKey(x, z)];

				if (isAdded)
					bucket.push_back(id);
				else
				{
					std::erase(bucket, id);

					if (bucket.empty())
						buckets.erase(MakeKey(x, z));
				}
			}
	}

	NavigationTileBuilder::Input Collect(const TileKey& key) const
	{
		NavigationTileBuilder::Input input;
		input.settings = settings;
		input.x = key.second;
		input.z = key.first;

		const NavigationBounds box = NavigationTileBuilder::GetTileBox(settings, input.x, input.z);
		const float border = NavigationTileBuilder::GetBorder(settings);

		const NavigationBounds inputBox = NavigationTileBuilder::GetInputBox(settings, input.x, input.z);

		const auto touches = [&](const NavigationBounds& other)
			{
				return other.min.x <= box.max.x + border && other.max.x >= box.min.x - border
					&& other.min.z <= box.max.z + border && other.max.z >= box.min.z - border;
			};

		std::vector<std::uint64_t> ids;

		if (const auto bucket = buckets.find(key); bucket != buckets.end())
			ids = bucket->second;

		ids.insert(ids.end(), largeSources.begin(), largeSources.end());

		// the same order each time
		std::sort(ids.begin(), ids.end());

		for (const std::uint64_t id : ids)
		{
			const Source& source = sources.at(id);

			// copies what can change, jobs don't see height fields
			if (touches(source.bounds))
				NavigationGeometry::Collect(source.source, inputBox, input.parts);
		}

		for (const auto& [id, volume] : volumes)
			if (touches(GetVolumeBounds(volume, settings.agentRadius)))
				input.volumes.push_back(volume);

		return input;
	}

	// takes the tile out of the mesh, needs the exclusive lock
	void Uninstall(Tile& tile)
	{
		if (tile.reference == 0)
			return;

		const dtMeshTile* meshTile = navMesh->getTileByRef(tile.reference);
		statistics.polygons -= static_cast<size_t>(meshTile->header->polyCount);
		statistics.bytes -= static_cast<size_t>(meshTile->dataSize);
		statistics.tiles--;

		navMesh->removeTile(tile.reference, nullptr, nullptr);
		tile.reference = 0;
		revision++;
	}

	// empty data leaves no tile
	void Install(Tile& tile, std::vector<std::uint8_t> data)
	{
		const std::unique_lock lock(meshMutex);

		Uninstall(tile);

		if (data.empty())
			return;

		auto* copy = static_cast<unsigned char*>(dtAlloc(data.size(), DT_ALLOC_PERM));
		THROW_INTERNAL_ERROR_IF("No memory for a navigation tile", copy == nullptr);
		std::memcpy(copy, data.data(), data.size());

		const dtStatus status = navMesh->addTile(copy, static_cast<int>(data.size()), DT_TILE_FREE_DATA, 0, &tile.reference);

		if (dtStatusFailed(status))
		{
			dtFree(copy);
			tile.reference = 0;
			SetFailed(tile, "The mesh has too many tiles or a tile too many polygons for its maxTiles");

			return;
		}

		statistics.polygons += static_cast<size_t>(reinterpret_cast<const dtMeshHeader*>(data.data())->polyCount);
		statistics.bytes += data.size();
		statistics.tiles++;
		revision++;
	}

	void SetFailed(Tile& tile, const std::string& reason)
	{
		if (!tile.hasFailed)
			statistics.failed++;

		tile.hasFailed = true;
		error = reason;
	}

	void Finish(const TileKey& key, Tile& tile, NavigationTileBuilder::Output output)
	{
		statistics.builds++;
		statistics.lastBuildMilliseconds = output.milliseconds;
		statistics.longestBuildMilliseconds = (std::max)(statistics.longestBuildMilliseconds, output.milliseconds);

		const bool isOutdated = tile.jobRevision != tile.revision;

		if (isOutdated && ++tile.discards < maxDiscards)
		{
			statistics.discarded++;
			return;
		}

		tile.discards = 0;

		if (!isOutdated)
			dirty.erase(key);

		if (tile.hasFailed)
		{
			tile.hasFailed = false;
			statistics.failed--;
		}

		if (!output.error.empty())
			SetFailed(tile, output.error);

		Install(tile, std::move(output.data));
	}

	void FinishJobs(size_t limit)
	{
		for (auto it = building.begin(); it != building.end() && limit != 0;)
		{
			const TileKey key = *it;
			Tile& tile = tiles.at(key);

			if (!tile.job.IsDone())
			{
				++it;
				continue;
			}

			it = building.erase(it);
			limit--;

			NavigationTileBuilder::Output output;

			if (tile.job.HasFailed())
				output.error = "A job which built a navigation tile failed";
			else
				output = std::move(tile.job.Get());

			tile.job = {};
			Finish(key, tile, std::move(output));
		}
	}

	void StartJobs(size_t limit)
	{
		for (const TileKey& key : dirty)
		{
			if (building.size() >= limit)
				break;

			if (building.contains(key))
				continue;

			Tile& tile = tiles.at(key);
			tile.jobRevision = tile.revision;
			tile.job = pJobs->Run([input = Collect(key)]() { return NavigationTileBuilder::Build(input); });
			building.insert(key);
		}
	}

	// a tile without bounds goes with its record
	void Erase(std::map<TileKey, Tile>::iterator it)
	{
		{
			const std::unique_lock lock(meshMutex);
			Uninstall(it->second);
		}

		if (it->second.hasFailed)
			statistics.failed--;

		// the result of a job which runs is dropped with its handle
		it->second.job.Cancel();
		dirty.erase(it->first);
		building.erase(it->first);
		tiles.erase(it);
	}
};

dtNavMesh& NavigationMeshAccess::GetNative(NavigationMesh& mesh)
{
	return *mesh.m_impl->navMesh;
}

dtQueryFilter NavigationInternal::MakeFilter(const NavigationFilter& filter)
{
	dtQueryFilter result;

	for (std::uint32_t area = 0; area < NavigationAreas::count; area++)
	{
		THROW_INTERNAL_ERROR_IF("Costs of a navigation filter have to be at least 1", !(filter.costs[area] >= 1.0f));

		result.setAreaCost(static_cast<int>(area), filter.costs[area]);
	}

	result.setExcludeFlags(filter.excluded);

	return result;
}

dtPolyRef NavigationInternal::FindPoly(const dtNavMeshQuery& query, const XMFLOAT3& point, const XMFLOAT3& halfExtents,
	const dtQueryFilter& filter, XMFLOAT3& nearest)
{
	dtPolyRef poly = 0;
	XMFLOAT3 found = point;

	if (dtStatusFailed(query.findNearestPoly(&point.x, &halfExtents.x, &filter, &poly, &found.x)) || poly == 0)
		return 0;

	// the library looks at the boxes of polygons, whose nearest point may be outside of the extents
	if (std::fabs(found.x - point.x) > halfExtents.x + 0.001f || std::fabs(found.y - point.y) > halfExtents.y + 0.001f
		|| std::fabs(found.z - point.z) > halfExtents.z + 0.001f)
		return 0;

	nearest = found;

	return poly;
}

NavigationMesh::NavigationMesh(const NavigationSettings& settings, JobSystem* jobs)
	:
	m_impl(std::make_unique<Impl>())
{
	settings.Validate();

	m_impl->settings = settings;
	m_impl->pJobs = jobs;

	std::uint32_t tileBits = 0;

	while ((1u << tileBits) < settings.maxTiles)
		tileBits++;

	// a reference has 22 bits for the tile and the polygon
	m_impl->maxTiles = 1u << tileBits;

	dtNavMeshParams params = {};
	params.tileWidth = settings.tileSize;
	params.tileHeight = settings.tileSize;
	params.maxTiles = static_cast<int>(m_impl->maxTiles);
	params.maxPolys = 1 << (22 - tileBits);

	m_impl->navMesh = dtAllocNavMesh();

	THROW_INTERNAL_ERROR_IF("A navigation mesh can't be made", m_impl->navMesh == nullptr || dtStatusFailed(m_impl->navMesh->init(&params)));
}

NavigationMesh::~NavigationMesh() = default;

void NavigationMesh::SetSource(std::uint64_t id, const NavigationSource& source, bool marksChanged)
{
	THROW_INTERNAL_ERROR_IF("A source of a navigation mesh needs a shape", source.shape == nullptr);
	THROW_INTERNAL_ERROR_IF("An area of a navigation mesh doesn't exist", source.area >= NavigationAreas::count);

	Source added = { source, NavigationGeometry::GetBounds(source) };

	const auto found = m_impl->sources.find(id);

	if (found != m_impl->sources.end())
	{
		const NavigationSource& old = found->second.source;

		if (old.shape == source.shape && old.area == source.area && old.isObstacle == source.isObstacle
			&& std::memcmp(&old.pose, &source.pose, sizeof(PhysicsPose)) == 0)
			return;

		if (marksChanged)
			m_impl->Mark(found->second.bounds);

		m_impl->Index(id, found->second.bounds, false);
	}

	m_impl->Index(id, added.bounds, true);

	if (marksChanged)
		m_impl->Mark(added.bounds);

	m_impl->sources.insert_or_assign(id, std::move(added));
}

void NavigationMesh::RemoveSource(std::uint64_t id)
{
	const auto found = m_impl->sources.find(id);

	if (found == m_impl->sources.end())
		return;

	m_impl->Mark(found->second.bounds);
	m_impl->Index(id, found->second.bounds, false);
	m_impl->sources.erase(found);
}

void NavigationMesh::SetVolume(std::uint64_t id, const NavigationVolume& volume, bool marksChanged)
{
	THROW_INTERNAL_ERROR_IF("An area of a navigation mesh doesn't exist", volume.area >= NavigationAreas::count);

	const auto found = m_impl->volumes.find(id);

	if (found != m_impl->volumes.end())
	{
		if (found->second == volume)
			return;

		if (marksChanged)
			m_impl->Mark(GetVolumeBounds(found->second, m_impl->settings.agentRadius));
	}

	if (marksChanged)
		m_impl->Mark(GetVolumeBounds(volume, m_impl->settings.agentRadius));

	m_impl->volumes.insert_or_assign(id, volume);
}

void NavigationMesh::RemoveVolume(std::uint64_t id)
{
	const auto found = m_impl->volumes.find(id);

	if (found == m_impl->volumes.end())
		return;

	m_impl->Mark(GetVolumeBounds(found->second, m_impl->settings.agentRadius));
	m_impl->volumes.erase(found);
}

void NavigationMesh::MarkChanged(const NavigationBounds& bounds)
{
	m_impl->Mark(bounds);
}

NavigationMesh::BoundsId NavigationMesh::AddBounds(const NavigationBounds& bounds)
{
	THROW_INTERNAL_ERROR_IF("Bounds of a navigation mesh are the wrong way round",
		!(bounds.min.x < bounds.max.x && bounds.min.z < bounds.max.z));

	const TileRange range = m_impl->GetRange(bounds, 0.0f);

	THROW_INTERNAL_ERROR_IF("Bounds of a navigation mesh cover more tiles than its maxTiles", range.GetCount() > m_impl->maxTiles);

	for (std::int32_t z = range.beginZ; z <= range.endZ; z++)
		for (std::int32_t x = range.beginX; x <= range.endX; x++)
		{
			const auto [it, isNew] = m_impl->tiles.try_emplace(MakeKey(x, z));
			it->second.references++;

			if (isNew)
				m_impl->dirty.insert(it->first);
		}

	const BoundsId id = m_impl->nextBoundsId++;
	m_impl->bounds.emplace(id, bounds);

	return id;
}

void NavigationMesh::RemoveBounds(BoundsId id)
{
	const auto found = m_impl->bounds.find(id);

	if (found == m_impl->bounds.end())
		return;

	const TileRange range = m_impl->GetRange(found->second, 0.0f);
	m_impl->bounds.erase(found);

	for (std::int32_t z = range.beginZ; z <= range.endZ; z++)
		for (std::int32_t x = range.beginX; x <= range.endX; x++)
			if (const auto tile = m_impl->tiles.find(MakeKey(x, z)); tile != m_impl->tiles.end() && tile->second.references > 0)
				if (--tile->second.references == 0)
					m_impl->Erase(tile);
}

void NavigationMesh::RemoveTiles(const NavigationBounds& bounds)
{
	const TileRange range = m_impl->GetRange(bounds, 0.0f);
	std::vector<TileKey> keys;

	m_impl->ForEachTile(range, [&](const TileKey& key, Tile& tile)
		{
			if (tile.references == 0)
				keys.push_back(key);
		});

	for (const TileKey& key : keys)
		m_impl->Erase(m_impl->tiles.find(key));
}

void NavigationMesh::Update()
{
	Impl& impl = *m_impl;

	if (impl.pJobs == nullptr)
	{
		if (!impl.dirty.empty())
		{
			const TileKey key = *impl.dirty.begin();
			Tile& tile = impl.tiles.at(key);
			tile.jobRevision = tile.revision;
			impl.Finish(key, tile, NavigationTileBuilder::Build(impl.Collect(key)));
		}

		return;
	}

	impl.FinishJobs(maxInstallsPerUpdate);

	// two for each worker: they stay busy, and little is thrown away when the input changes again
	impl.StartJobs(2 * static_cast<size_t>(impl.pJobs->GetWorkerCount()));
}

void NavigationMesh::BuildAll()
{
	Impl& impl = *m_impl;

	while (!impl.dirty.empty() || !impl.building.empty())
	{
		if (impl.pJobs == nullptr)
		{
			Update();
			continue;
		}

		impl.StartJobs(SIZE_MAX);

		for (const TileKey& key : impl.building)
			impl.tiles.at(key).job.Wait();

		impl.FinishJobs(SIZE_MAX);
	}
}

std::uint64_t NavigationMesh::GetRevision() const
{
	return m_impl->revision;
}

NavigationStatistics NavigationMesh::GetStatistics() const
{
	NavigationStatistics statistics = m_impl->statistics;
	statistics.pending = m_impl->dirty.size();

	return statistics;
}

const std::string& NavigationMesh::GetError() const
{
	return m_impl->error;
}

const NavigationSettings& NavigationMesh::GetSettings() const
{
	return m_impl->settings;
}

std::vector<std::byte> NavigationMesh::SaveTiles() const
{
	std::vector<std::byte> bytes;

	Append(bytes, savedMagic);
	Append(bytes, savedVersion);
	Append(bytes, m_impl->settings.GetChecksum());
	Append(bytes, static_cast<std::uint32_t>(m_impl->statistics.tiles));

	for (const auto& [key, tile] : m_impl->tiles)
	{
		if (tile.reference == 0)
			continue;

		const dtMeshTile& meshTile = *static_cast<const dtNavMesh&>(*m_impl->navMesh).getTileByRef(tile.reference);

		std::vector<std::uint8_t> copy(meshTile.data, meshTile.data + meshTile.dataSize);
		ClearLinks(copy);

		Append(bytes, key.second);
		Append(bytes, key.first);
		Append(bytes, static_cast<std::uint32_t>(copy.size()));

		const auto* begin = reinterpret_cast<const std::byte*>(copy.data());
		bytes.insert(bytes.end(), begin, begin + copy.size());
	}

	Append(bytes, AssetFile::Hash(bytes));

	return bytes;
}

void NavigationMesh::LoadTiles(std::span<const std::byte> data)
{
	constexpr size_t headerSize = 20;
	constexpr size_t hashSize = sizeof(std::uint64_t);

	size_t position = 0;

	const auto read = [&]<class T>(T& value)
		{
			THROW_INTERNAL_ERROR_IF("Saved navigation tiles are cut off", data.size() - position < sizeof(T));

			std::memcpy(&value, data.data() + position, sizeof(T));
			position += sizeof(T);
		};

	THROW_INTERNAL_ERROR_IF("Saved navigation tiles are cut off", data.size() < headerSize + hashSize);

	std::uint64_t hash = 0;
	std::memcpy(&hash, data.data() + data.size() - hashSize, hashSize);

	data = data.first(data.size() - hashSize);

	std::uint32_t magic = 0;
	std::uint32_t version = 0;
	std::uint64_t checksum = 0;
	std::uint32_t count = 0;

	read(magic);
	read(version);
	read(checksum);
	read(count);

	THROW_INTERNAL_ERROR_IF("These are no saved navigation tiles", magic != savedMagic || version != savedVersion);
	THROW_INTERNAL_ERROR_IF("Saved navigation tiles are damaged", AssetFile::Hash(data) != hash);
	THROW_INTERNAL_ERROR_IF("Saved navigation tiles were built with other settings", checksum != m_impl->settings.GetChecksum());
	THROW_INTERNAL_ERROR_IF("Saved navigation tiles are damaged", count > m_impl->maxTiles);

	struct Loaded
	{
		TileKey key;
		std::span<const std::byte> bytes;
	};

	// everything is checked before the first change
	std::vector<Loaded> loaded;
	std::set<TileKey> keys;
	size_t newCount = 0;

	for (std::uint32_t i = 0; i < count; i++)
	{
		std::int32_t x = 0;
		std::int32_t z = 0;
		std::uint32_t size = 0;

		read(x);
		read(z);
		read(size);

		THROW_INTERNAL_ERROR_IF("Saved navigation tiles are cut off", data.size() - position < size);

		const std::span<const std::byte> bytes = data.subspan(position, size);
		position += size;

		THROW_INTERNAL_ERROR_IF("A saved navigation tile is damaged", !IsTileData(bytes, x, z) || !keys.insert(MakeKey(x, z)).second);

		loaded.push_back({ MakeKey(x, z), bytes });

		const auto found = m_impl->tiles.find(MakeKey(x, z));
		newCount += found == m_impl->tiles.end() || found->second.reference == 0;
	}

	THROW_INTERNAL_ERROR_IF("Saved navigation tiles are damaged", position != data.size());
	THROW_INTERNAL_ERROR_IF("Saved navigation tiles don't fit into the maxTiles of the mesh", m_impl->statistics.tiles + newCount > m_impl->maxTiles);

	for (const Loaded& entry : loaded)
	{
		Tile& tile = m_impl->tiles[entry.key];

		const auto* begin = reinterpret_cast<const std::uint8_t*>(entry.bytes.data());
		m_impl->Install(tile, { begin, begin + entry.bytes.size() });

		// it is up to date, a job which runs for it is not needed
		tile.job.Cancel();
		tile.job = {};
		tile.revision++;
		m_impl->dirty.erase(entry.key);
		m_impl->building.erase(entry.key);
	}
}

std::optional<XMFLOAT3> NavigationMesh::FindNearestPoint(const XMFLOAT3& point, const XMFLOAT3& halfExtents, const NavigationFilter& filter) const
{
	const std::shared_lock lock(m_impl->meshMutex);
	const Impl::Lease lease(*m_impl);
	const dtQueryFilter native = NavigationInternal::MakeFilter(filter);

	XMFLOAT3 nearest;

	if (NavigationInternal::FindPoly(*lease.context->query, point, halfExtents, native, nearest) == 0)
		return std::nullopt;

	return nearest;
}

NavigationPath NavigationMesh::FindPath(const XMFLOAT3& start, const XMFLOAT3& end, std::span<XMFLOAT3> corners, const NavigationFilter& filter) const
{
	const std::shared_lock lock(m_impl->meshMutex);
	const Impl::Lease lease(*m_impl);
	const dtQueryFilter native = NavigationInternal::MakeFilter(filter);

	QueryContext& context = *lease.context;
	dtNavMeshQuery& query = *context.query;

	NavigationPath path;
	XMFLOAT3 from;
	XMFLOAT3 to;

	const dtPolyRef startPoly = NavigationInternal::FindPoly(query, start, defaultSearch, native, from);

	if (startPoly == 0)
		return path;

	const dtPolyRef endPoly = NavigationInternal::FindPoly(query, end, defaultSearch, native, to);

	if (endPoly == 0)
	{
		path.status = NavigationPathStatus::NoEnd;
		return path;
	}

	int polyCount = 0;
	query.findPath(startPoly, endPoly, &from.x, &to.x, &native, context.polys.data(), &polyCount, maxPathPolys);

	if (polyCount == 0)
		return path;

	path.status = context.polys[static_cast<size_t>(polyCount - 1)] == endPoly ? NavigationPathStatus::Complete : NavigationPathStatus::Partial;

	if (path.status == NavigationPathStatus::Partial)
		query.closestPointOnPoly(context.polys[static_cast<size_t>(polyCount - 1)], &end.x, &to.x, nullptr);

	int cornerCount = 0;
	const dtStatus status = query.findStraightPath(&from.x, &to.x, context.polys.data(), polyCount, context.corners.data(), nullptr, nullptr,
		&cornerCount, maxCorners);

	for (int i = 0; i < cornerCount; i++)
	{
		const float* corner = &context.corners[3 * static_cast<size_t>(i)];

		if (i > 0)
			path.length += dtVdist(corner - 3, corner);

		if (static_cast<size_t>(i) < corners.size())
		{
			corners[static_cast<size_t>(i)] = { corner[0], corner[1], corner[2] };
			path.cornerCount++;
		}
	}

	path.isTruncated = path.cornerCount < static_cast<size_t>(cornerCount) || dtStatusDetail(status, DT_BUFFER_TOO_SMALL);

	return path;
}

std::optional<float> NavigationMesh::GetDistance(const XMFLOAT3& start, const XMFLOAT3& end, const NavigationFilter& filter) const
{
	const NavigationPath path = FindPath(start, end, {}, filter);

	if (path.status != NavigationPathStatus::Complete)
		return std::nullopt;

	return path.length;
}

std::optional<NavigationRayHit> NavigationMesh::Raycast(const XMFLOAT3& start, const XMFLOAT3& end, const NavigationFilter& filter) const
{
	const std::shared_lock lock(m_impl->meshMutex);
	const Impl::Lease lease(*m_impl);
	const dtQueryFilter native = NavigationInternal::MakeFilter(filter);

	QueryContext& context = *lease.context;

	XMFLOAT3 from;
	const dtPolyRef startPoly = NavigationInternal::FindPoly(*context.query, start, defaultSearch, native, from);

	if (startPoly == 0)
		return std::nullopt;

	float t = 0.0f;
	XMFLOAT3 normal = {};
	int polyCount = 0;

	if (dtStatusFailed(context.query->raycast(startPoly, &from.x, &end.x, &native, &t, &normal.x, context.polys.data(), &polyCount, maxPathPolys)))
		return std::nullopt;

	NavigationRayHit hit;
	hit.isBlocked = t <= 1.0f;

	const float part = hit.isBlocked ? t : 1.0f;
	hit.position = { from.x + (end.x - from.x) * part, from.y + (end.y - from.y) * part, from.z + (end.z - from.z) * part };

	if (hit.isBlocked)
		hit.normal = normal;

	// the height of the ground there
	if (polyCount > 0)
		context.query->getPolyHeight(context.polys[static_cast<size_t>(polyCount - 1)], &hit.position.x, &hit.position.y);

	return hit;
}

std::optional<XMFLOAT3> NavigationMesh::FindRandomPoint(const XMFLOAT3& center, float radius, std::uint32_t& randomState,
	const NavigationFilter& filter) const
{
	const std::shared_lock lock(m_impl->meshMutex);
	const Impl::Lease lease(*m_impl);
	const dtQueryFilter native = NavigationInternal::MakeFilter(filter);

	dtNavMeshQuery& query = *lease.context->query;

	XMFLOAT3 from;
	const dtPolyRef startPoly = NavigationInternal::FindPoly(query, center, defaultSearch, native, from);

	if (startPoly == 0)
		return std::nullopt;

	pRandomState = &randomState;

	// the library takes a polygon which touches the circle, so the point may be outside of it
	for (unsigned int i = 0; i < 16; i++)
	{
		dtPolyRef poly = 0;
		XMFLOAT3 point;

		if (dtStatusFailed(query.findRandomPointAroundCircle(startPoly, &from.x, radius, &native, &NextRandom, &poly, &point.x)))
			break;

		if (std::hypot(point.x - center.x, point.z - center.z) <= radius)
			return point;
	}

	return std::nullopt;
}

void NavigationMesh::GetDebugLines(const XMFLOAT3& center, float radius, std::vector<NavigationDebugLine>& lines) const
{
	const NavigationBounds box = { { center.x - radius, 0.0f, center.z - radius }, { center.x + radius, 0.0f, center.z + radius } };
	const dtNavMesh& navMesh = *m_impl->navMesh;

	m_impl->ForEachTile(m_impl->GetRange(box, 0.0f), [&](const TileKey&, Tile& tile)
		{
			if (tile.reference == 0)
				return;

			const dtMeshTile& meshTile = *navMesh.getTileByRef(tile.reference);
			const dtMeshHeader& header = *meshTile.header;

			for (int i = 0; i < header.polyCount; i++)
			{
				const dtPoly& poly = meshTile.polys[i];

				for (unsigned int corner = 0; corner < poly.vertCount; corner++)
				{
					const float* from = &meshTile.verts[3 * poly.verts[corner]];
					const float* to = &meshTile.verts[3 * poly.verts[(corner + 1) % poly.vertCount]];

					lines.push_back({ { from[0], from[1], from[2] }, { to[0], to[1], to[2] }, poly.getArea() });
				}
			}

			const float y = (header.bmin[1] + header.bmax[1]) * 0.5f;
			const XMFLOAT3 corners[4] = { { header.bmin[0], y, header.bmin[2] }, { header.bmin[0], y, header.bmax[2] },
				{ header.bmax[0], y, header.bmax[2] }, { header.bmax[0], y, header.bmin[2] } };

			for (unsigned int i = 0; i < 4; i++)
				lines.push_back({ corners[i], corners[(i + 1) % 4], NavigationDebugLine::tileBorder });
		});
}
