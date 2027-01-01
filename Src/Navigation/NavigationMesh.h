#pragma once
#include "Navigation/NavigationTypes.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

class JobSystem;

enum class NavigationPathStatus
{
	Complete,
	Partial, // the end can't be reached, the path goes as near to it as it can
	NoStart, // there is no mesh at the start
	NoEnd // there is no mesh at the end
};

struct NavigationPath
{
	NavigationPathStatus status = NavigationPathStatus::NoStart;
	size_t cornerCount = 0; // written to the buffer, the first one is the start
	float length = 0.0f; // of the whole path, also of what didn't fit into the buffer
	bool isTruncated = false; // the buffer was too small

	bool IsFound() const
	{
		return status == NavigationPathStatus::Complete || status == NavigationPathStatus::Partial;
	}
};

struct NavigationRayHit
{
	bool isBlocked = false;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f }; // where it stops, or the end of the ray
	DirectX::XMFLOAT3 normal = { 0.0f, 0.0f, 0.0f }; // of the wall which blocks, on x and z
};

struct NavigationStatistics
{
	size_t tiles = 0; // which exist
	size_t polygons = 0;
	size_t bytes = 0; // of the data of the tiles
	size_t pending = 0; // tiles which wait to be built or are being built
	size_t failed = 0; // tiles which could not be built
	std::uint64_t builds = 0;
	std::uint64_t discarded = 0; // results which were outdated
	float lastBuildMilliseconds = 0.0f;
	float longestBuildMilliseconds = 0.0f;
};

struct NavigationDebugLine
{
	static constexpr std::uint8_t tileBorder = 255;

	DirectX::XMFLOAT3 from = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 to = { 0.0f, 0.0f, 0.0f };
	std::uint8_t kind = 0; // area of the polygon, or tileBorder
};

// tiles of a navigation mesh for agents of one size, built from sources (shapes of bodies) and volumes. Needs no Graphics.
// Only tiles within added bounds exist. A change marks the tiles which it touches, Update builds them in jobs and
// swaps them in.
//
// Everything which changes the mesh belongs to one thread, the main thread. The queries may also run in jobs: they
// wait while a tile is swapped, and no reference to a polygon ever leaves the mesh, so their results stay usable.
// The mesh has to outlive jobs which query it
class NavigationMesh
{
	friend struct NavigationMeshAccess;

public:
	using BoundsId = std::uint32_t;

	static constexpr DirectX::XMFLOAT3 defaultSearch = { 2.0f, 4.0f, 2.0f }; // half extents to look for the mesh

public:
	// throws for settings which can't be used. Without jobs tiles are built on the calling thread, one for each Update
	explicit NavigationMesh(const NavigationSettings& settings = {}, JobSystem* jobs = nullptr);
	~NavigationMesh();

	NavigationMesh(const NavigationMesh&) = delete;
	NavigationMesh& operator=(const NavigationMesh&) = delete;

public: // input
	// adds or replaces the source of an id. Without 'marksChanged' tiles are not built again for it, for tiles
	// which were loaded and already have it
	void SetSource(std::uint64_t id, const NavigationSource& source, bool marksChanged = true);
	void RemoveSource(std::uint64_t id);

	void SetVolume(std::uint64_t id, const NavigationVolume& volume, bool marksChanged = true);
	void RemoveVolume(std::uint64_t id);

	// tiles which touch the box are built again, for changes which the mesh can't see, such as new samples of a
	// height field (PhysicsHeightFieldShape::SetSamples). NavigationSystem calls it for those of a scene
	void MarkChanged(const NavigationBounds& bounds);

public: // where tiles are, on x and z
	// all tiles which touch the box exist until it is removed, such as a map or a loaded region of a world
	BoundsId AddBounds(const NavigationBounds& bounds);
	void RemoveBounds(BoundsId id);

	// removes tiles which touch the box and have no bounds, which are those from LoadTiles
	void RemoveTiles(const NavigationBounds& bounds);

public: // building
	// swaps in what jobs have finished and starts jobs for changed tiles
	void Update();

	// blocks until every changed tile is built
	void BuildAll();

	// changes with every swapped or removed tile
	std::uint64_t GetRevision() const;

	NavigationStatistics GetStatistics() const;

	// why a tile could not be built, empty if all could
	const std::string& GetError() const;

	const NavigationSettings& GetSettings() const;

public: // saved tiles
	// the tiles which exist, the same bytes for the same tiles
	std::vector<std::byte> SaveTiles() const;

	// adds the tiles, replacing those at the same places. Throws for damaged data and for other settings, and then
	// changes nothing
	void LoadTiles(std::span<const std::byte> data);

public: // queries, results are on the mesh
	std::optional<DirectX::XMFLOAT3> FindNearestPoint(const DirectX::XMFLOAT3& point, const DirectX::XMFLOAT3& halfExtents = defaultSearch,
		const NavigationFilter& filter = {}) const;

	// corners of the shortest path, without allocating
	NavigationPath FindPath(const DirectX::XMFLOAT3& start, const DirectX::XMFLOAT3& end, std::span<DirectX::XMFLOAT3> corners,
		const NavigationFilter& filter = {}) const;

	// of the path, empty if the end can't be reached
	std::optional<float> GetDistance(const DirectX::XMFLOAT3& start, const DirectX::XMFLOAT3& end, const NavigationFilter& filter = {}) const;

	// straight along the ground, empty without mesh at the start
	std::optional<NavigationRayHit> Raycast(const DirectX::XMFLOAT3& start, const DirectX::XMFLOAT3& end, const NavigationFilter& filter = {}) const;

	// within 'radius' of the center on x and z, which can be walked to from there. The same randomState gives the same point
	std::optional<DirectX::XMFLOAT3> FindRandomPoint(const DirectX::XMFLOAT3& center, float radius, std::uint32_t& randomState,
		const NavigationFilter& filter = {}) const;

	// outlines of polygons and tiles within 'radius' of the center on x and z, appended to 'lines'
	void GetDebugLines(const DirectX::XMFLOAT3& center, float radius, std::vector<NavigationDebugLine>& lines) const;

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
