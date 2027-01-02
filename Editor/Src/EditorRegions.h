#pragma once
#include "EditorDocument.h"
#include "Scene/SceneEnvironment.h"
#include "Scene/PostProcessSettings.h"
#include "Scene/WorldStreaming.h"
#include "EditorCommands.h"
#include "System/GridChanges.h"
#include "Terrain/TerrainTileData.h"

#include <filesystem>

// what the editor does with the regions of a world besides showing them: their squares, files of new ones, objects
// which stand in the wrong one, and the edges of terrain between them. It draws nothing
namespace EditorRegions
{
	// the corner of the region with the smallest x and z, and the one with the largest
	struct Square
	{
		DirectX::XMFLOAT2 low = {};
		DirectX::XMFLOAT2 high = {};

		DirectX::XMFLOAT2 GetMiddle() const;
	};

	Square GetSquare(const WorldDescription& world, WorldRegionCoordinates region);
	// of the square which has the point, as WorldStreaming tells it
	WorldRegionCoordinates GetCoordinates(const WorldDescription& world, float x, float z);

	// a scene file with these settings and no entities: a region has no sun or camera of its own, since a game shows
	// many regions at once. Throws if it can't be written
	void CreateScene(const std::filesystem::path& path, const SceneEnvironment& environment, const PostProcessSettings& postProcess);

	// the scene of 'source' in a new file, with everything moved by the offset: for a copy of a region at another place.
	// The source is not changed. Throws if it can't be done without losing a part of it
	void CopyScene(const std::filesystem::path& source, const std::filesystem::path& target, DirectX::XMFLOAT3 offset,
		const SceneLoadContext& context);

	// where an entity stands: its position in the world, of terrain the middle of its tile, of foliage of its field
	DirectX::XMFLOAT3 GetPlace(const Scene& scene, Entity entity);

	struct Outside
	{
		std::uint64_t id = 0;
		WorldRegionCoordinates region; // in which it stands
	};

	// listed entities without a parent which stand outside of the region. Lights of a direction have no place
	std::vector<Outside> FindOutside(EditorDocument& document, const WorldDescription& world, WorldRegionCoordinates region);

	// an edge of terrain of the open scene which touches terrain of a neighbour
	struct Seam
	{
		std::uint64_t id = 0; // of the entity of the open scene
		Entity neighbour;
		TerrainEdge edge = TerrainEdge::LowX; // of the tile of the open scene
		float difference = 0.0f; // largest of the edge in metres
		bool isSameGrid = true; // false: sizes or samples differ, the heights can't be taken over
	};

	// those which differ by more than the tolerance. Terrain of neighbours is what has TerrainLockedComponent
	std::vector<Seam> FindSeams(const EditorDocument& document, float tolerance = 0.01f);

	// heights of the ground at a point of the world, of the first terrain which has it: listed ones first
	std::optional<float> GetGroundHeight(const EditorDocument& document, float x, float z);
}

// gives the edge of a tile of the open scene the heights of its neighbour
class EditorTakeEdgeCommand : public EditorCommand
{
public:
	// reads the heights of both now. Do returns false for a seam which can't be taken over
	EditorTakeEdgeCommand(const EditorDocument& document, const EditorRegions::Seam& seam);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;

private:
	void Set(EditorContext& context, const std::vector<float>& heights);

private:
	std::uint64_t m_id = 0;
	GridRect m_samples;
	std::vector<float> m_before;
	std::vector<float> m_after;
	bool m_isClamped = false;
};

// moves entities of the open scene with everything below them into the files of other regions. Both are written at once,
// so that a crash or changes which are given up later can't leave the objects twice or nowhere: EditorDocument saves
// the open scene after Do and after Undo. Undo puts a file back only as long as no one else has changed it since
class EditorMoveToRegionCommand : public EditorCommand
{
public:
	struct Target
	{
		std::filesystem::path scene;
		std::vector<std::uint64_t> ids;
	};

	explicit EditorMoveToRegionCommand(std::vector<Target> targets);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;
	virtual bool ChangesTree() const override { return true; }
	virtual bool SavesAtOnce() const override { return true; }

private:
	struct Written
	{
		Target target;
		std::vector<std::byte> before;
		std::vector<std::byte> after;
		std::optional<SceneFragment> fragment;
	};

private:
	std::vector<Written> m_files;
};
