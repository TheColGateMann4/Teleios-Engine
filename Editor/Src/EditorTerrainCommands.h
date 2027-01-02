#pragma once
#include "EditorHistory.h"
#include "System/GridChanges.h"
#include "Terrain/PaintedFoliage.h"
#include "Terrain/TerrainTileData.h"

#include <memory>
#include <span>

class Scene;

// what one stroke changed of a tile: the changed rectangle of each grid, as the difference of the bytes before and after
// (the same one takes a tile either way), with the runs of zeros packed
class EditorTerrainDelta
{
public:
	EditorTerrainDelta() = default;
	// of two tiles of the same size, samples and layers
	EditorTerrainDelta(const TerrainTileData& before, const TerrainTileData& after);

public:
	bool IsEmpty() const;
	size_t GetSize() const;
	// from before to after and back again
	void Apply(Scene& scene, Entity entity) const;

	static std::vector<std::uint8_t> Pack(std::span<const std::uint8_t> values);
	static std::vector<std::uint8_t> Unpack(std::span<const std::uint8_t> packed, size_t size);

private:
	struct Part
	{
		GridRect rect;
		std::vector<std::uint8_t> packed;
	};

	Part m_heights; // the low bytes of all samples, then the high ones
	Part m_weights; // layer after layer
	Part m_holes; // one byte per cell
	std::uint32_t m_layerCount = 0;
};

// one stroke of a brush, which is done already when the command is given to the history
class EditorStrokeCommand : public EditorCommand
{
public:
	struct Tile
	{
		std::uint64_t id = 0;
		EditorTerrainDelta delta;
		// the tile which the entity had before its first change, which others may share and undo gives back
		std::shared_ptr<const TerrainTileData> original;
		std::shared_ptr<const PaintedFoliage> paintBefore;
		std::shared_ptr<const PaintedFoliage> paintAfter;
	};

	// of an object which followed the ground
	struct Move
	{
		std::uint64_t id = 0;
		DirectX::XMFLOAT3 before = {};
		DirectX::XMFLOAT3 after = {};
	};

	EditorStrokeCommand(std::vector<Tile> tiles, std::vector<Move> moves);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;

private:
	void Apply(EditorContext& context, bool isUndo);

private:
	std::vector<Tile> m_tiles;
	std::vector<Move> m_moves;
	bool m_isDone = true;
};

// other tiles or other kinds of plants for entities, such as with another layer. Both are never changed while kept here
class EditorTerrainCommand : public EditorCommand
{
public:
	struct Change
	{
		std::uint64_t id = 0;
		std::shared_ptr<const TerrainTileData> tileBefore; // both null: the tile stays
		std::shared_ptr<const TerrainTileData> tileAfter;
		bool changesPaint = false;
		std::shared_ptr<const PaintedFoliage> paintBefore; // null: no painted foliage
		std::shared_ptr<const PaintedFoliage> paintAfter;
	};

	explicit EditorTerrainCommand(std::vector<Change> changes);

	virtual bool Do(EditorContext& context) override;
	virtual void Undo(EditorContext& context) override;
	virtual size_t GetSize() const override;

private:
	void Apply(EditorContext& context, bool isUndo);

private:
	std::vector<Change> m_changes;
};
