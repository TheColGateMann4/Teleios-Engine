#pragma once
#include "EditorTerrain.h"
#include "EditorTerrainTool.h"
#include "Assets/AssetIndex.h"

#include <optional>
#include <span>

class DebugDraw;

// the window of terrain: the brushes, layers, kinds of plants and tiles, the dialog which makes terrain, and the ring of
// the brush
class EditorTerrainPanel
{
public:
	static constexpr const char* name = "Terrain";

	EditorTerrainTool tool;

public:
	void Draw(EditorDocument& document, std::span<const AssetInfo> assets);
	// of the dialog which asks how new terrain around the point is made
	void AskForTerrain(DirectX::XMFLOAT3 point);
	// the dialog, also while the window is hidden
	void DrawDialog(EditorDocument& document);
	bool IsAsking() const; // while the dialog is open

	// the keys 1 to 6 and Escape, true if one was used
	bool HandleKey(EditorDocument& document, unsigned int key);
	// with Ctrl the radius, with Shift the strength, with both the softness
	void ChangeByWheel(float notches, bool isControl, bool isShift);

	void DrawRing(const EditorDocument& document, DebugDraw& debugDraw) const;

	// after another scene was loaded
	void Reset();
	// comes to the front, such as when a brush is chosen by its key
	void Show();

private:
	Entity GetTile(const EditorDocument& document) const;
	void DrawBrush(EditorDocument& document);
	void DrawLayers(EditorDocument& document, std::span<const AssetInfo> assets);
	void DrawKinds(EditorDocument& document, std::span<const AssetInfo> assets);
	void DrawTiles(EditorDocument& document);
	// a button with the chosen asset and its list, true once another one was chosen. Empty for none
	bool ChooseAsset(const char* label, std::string& path, std::span<const AssetInfo> assets, AssetType type);

private:
	std::optional<DirectX::XMFLOAT3> m_ask; // the dialog, around this point
	bool m_isAskNew = false;
	bool m_isFocusWanted = false;
	EditorTerrainOptions m_options;

	// what is typed or dragged is kept until it is let go, then it is one step
	std::optional<TerrainLayer> m_layer;
	std::uint32_t m_layerIndex = 0;
	std::optional<FoliagePaintKind> m_kind;
	std::string m_kindName;
	EditorFillRule m_rule;
	std::string m_search;
	mutable std::uint64_t m_lastTile = 0; // which the brush was on
};
