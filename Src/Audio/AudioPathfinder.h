#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioGeometry.h"

#include <array>

// finds how sound gets around walls and through openings when the straight line is blocked. A grid of points
// around the listener is searched, neighbours are connected where nothing is between them, and the ways found
// are pulled tight around the corners

// how much a way loses by bending, for low, middle and high frequencies. Its length is handled by the distance
// curve of the source. These are meant to be tuned by ear
namespace AudioPathLoss
{
	constexpr float decibelsPerRightAngle[3] = { 3.0f, 7.0f, 12.0f }; // low frequencies bend best
	constexpr float maxBend = 1.5f * DirectX::XM_PI; // more does not lose more

	// linear gain of a band for the sum of all bends of a way, in radians
	float GetGain(float bend, int band);
}

struct AudioPathWay
{
	DirectX::XMFLOAT3 direction{}; // from the listener, in the world
	float length = 0.0f; // of the whole way
	float bend = 0.0f; // sum of all bends, in radians
};

// the best way, and another one which arrives from a clearly different direction
struct AudioPathResult
{
	unsigned int count = 0;
	AudioPathWay ways[2];
};

struct AudioPathDebug
{
	std::vector<DirectX::XMFLOAT3> waypoints[2];
};

struct AudioPathfinderOptions
{
	float spacing = 1.5f; // between points, openings much narrower than this may be missed
	float layerSpacing = 1.5f;
	int halfWidth = 16; // points to each side of the listener, ways leaving this area are not found
	int layersBelow = 2;
	int layersAbove = 2;
	unsigned int searchBudget = 800; // points expanded per update, a full search takes several of them
};

// everything is called from one thread
class AudioPathfinder
{
public:
	using MeshId = unsigned int;

public:
	AudioPathfinder(const AudioPathfinderOptions& options = {});

public: // geometry
	MeshId AddMesh(const AudioMeshDescription& description);
	void SetMeshPose(MeshId id, const AudioPose& pose);
	void RemoveMesh(MeshId id) noexcept;

	// nothing is between the two points
	bool IsVisible(const DirectX::XMFLOAT3& first, const DirectX::XMFLOAT3& second) const;

public:
	// continues the search around the listener. It is done at once if there is nothing to use yet
	void Update(const DirectX::XMFLOAT3& listener);

	// ways from the listener to a source, out of the last finished search. A free straight line is one way.
	// They are pulled tight from where the listener is now, and checked against the geometry as it is now
	AudioPathResult Find(const DirectX::XMFLOAT3& listener, const DirectX::XMFLOAT3& source, AudioPathDebug* pDebug = nullptr) const;

private:
	struct Node
	{
		DirectX::XMFLOAT3 lo, hi;
		unsigned int first; // triangle, or the second child
		unsigned int count; // zero for a node with children, the first child follows its parent
	};

	struct Mesh
	{
		std::vector<DirectX::XMFLOAT3> corners; // three for each triangle, in the space of the mesh
		std::vector<Node> nodes;
		AudioPose pose;
		DirectX::XMFLOAT3 lo, hi; // in the world
		bool isUsed = false;
	};

	// visibility of the edges which start at a point of the world, kept while the point is in the area
	struct Cell
	{
		int x = 0, y = 0, z = 0;
		bool isUsed = false;
		uint32_t tested = 0;
		uint32_t visible = 0;
	};

	// two ways to each point, which leave the listener in clearly different directions
	struct Reached
	{
		float distance[2];
		float heading[2]; // azimuth of the first step, in radians
		int previous[2]; // point of the step before, -1 at the listener
	};

	struct Tree
	{
		int x = 0, y = 0, z = 0; // lowest corner of the area
		std::vector<Reached> points;
		DirectX::XMFLOAT3 listener{};
		bool isValid = false;
	};

private:
	void BuildNodes(Mesh& mesh, std::vector<unsigned int>& triangles, unsigned int first, unsigned int count);
	void UpdateBounds(Mesh& mesh);
	bool IsBlocked(const Mesh& mesh, const DirectX::XMFLOAT3& from, const DirectX::XMFLOAT3& to) const;

	DirectX::XMFLOAT3 GetPoint(int x, int y, int z) const;
	bool IsEdgeVisible(int x, int y, int z, unsigned int direction);
	void ForgetEdges(const DirectX::XMFLOAT3& lo, const DirectX::XMFLOAT3& hi);

	void StartSearch(const DirectX::XMFLOAT3& listener);
	bool ContinueSearch(unsigned int budget); // true when it is finished
	void Offer(int point, float distance, float heading, int previous);

	// removes the points of a way which are not needed, then pulls the rest towards straight lines
	bool Tighten(std::vector<DirectX::XMFLOAT3>& way) const;

private:
	const AudioPathfinderOptions m_options;
	const int m_width;
	const int m_height;

	std::vector<Mesh> m_meshes;
	std::vector<Cell> m_cells;

	Tree m_done; // what ways are read from
	Tree m_next; // being searched
	std::vector<std::pair<float, int>> m_queue; // distance, point * 2 + which of its ways. A heap
	bool m_isSearching = false;
	bool m_isGeometryChanged = false;
};
