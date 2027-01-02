#pragma once
#include "EditorDocument.h"
#include "EditorTerrainCommands.h"
#include "Scene/ScenePicking.h"
#include "Terrain/TerrainEditing.h"

#include <map>

enum class TerrainTool
{
	None,
	Raise, // lowers while inverted
	Smooth,
	Flatten,
	Hole, // closes holes while inverted
	Paint, // the first layer while inverted
	Foliage // erases while inverted
};

struct EditorBrushSettings
{
	static constexpr float minRadius = 0.5f;
	static constexpr float maxRadius = 100.0f;

	float radius = 8.0f; // metres
	float strength = 0.5f; // 0 to 1
	float softness = 0.6f; // 0 to 1
	bool usesFixedHeight = false; // for flatten, else the height where the stroke starts
	float fixedHeight = 0.0f; // of the world
	std::uint32_t layer = 1; // which paint brushes paint
	std::string kind; // of plants
	bool movesObjects = false; // what stands on the ground goes with it
};

// the mouse as the brushes see it
struct BrushInput
{
	DirectX::XMFLOAT2 point = {}; // of the window
	bool isPressed = false; // in this frame
	bool isDown = false;
	bool isInverted = false; // Shift
	bool isCancelled = false; // Escape or the right button
	bool isFree = true; // false while the interface has the mouse
	float deltaTime = 0.0f;
};

// the brushes on terrain. A stroke goes from a press to the release and is one step of undo. Its dabs follow at fixed
// times, so that the result doesn't depend on the frame rate
class EditorTerrainTool
{
public:
	static constexpr double dabInterval = 1.0 / 60.0; // seconds

	TerrainTool tool = TerrainTool::None;
	EditorBrushSettings brush;

public:
	bool IsActive() const;
	bool IsStroking() const;

	// the key or button of a tool: chooses it, or ends it if it is the chosen one
	void Toggle(EditorDocument& document, TerrainTool next);

	void Update(EditorDocument& document, const ScreenView& view, const BrushInput& input);

	// ends the stroke as a step of the history
	void Finish(EditorDocument& document);
	// takes the stroke back
	void Cancel(EditorDocument& document);
	// after another scene was loaded, what was going on is gone
	void Reset();

	// where the brush is on the ground, nothing if the mouse is not over terrain
	std::optional<DirectX::XMFLOAT3> GetHit() const;

	// where the ray meets the ground of the tiles, also of their holes. In a stroke the ground as it was before it, so
	// that a brush which raises doesn't creep towards the camera
	std::optional<DirectX::XMFLOAT3> FindGround(const EditorDocument& document, const PickRay& ray) const;

private:
	struct Before
	{
		std::shared_ptr<const TerrainTileData> tile;
		std::shared_ptr<const PaintedFoliage> paint;
		std::shared_ptr<const TerrainTileData> original; // if others may share it
	};

	struct Object
	{
		DirectX::XMFLOAT3 before = {};
		float offset = 0.0f; // of the position above the ground
		bool stands = false;
	};

	void Start(EditorDocument& document, DirectX::XMFLOAT3 point, bool isInverted);
	void Dab(EditorDocument& document, DirectX::XMFLOAT3 point, bool isInverted);
	// keeps what the tiles under the brush are before it changes them
	void Keep(EditorDocument& document, const TerrainBrush& area);
	void FindObjects(EditorDocument& document, const TerrainBrush& area);
	void MoveObjects(EditorDocument& document);
	std::optional<float> GetGroundHeight(const EditorDocument& document, float x, float z) const;

private:
	std::optional<DirectX::XMFLOAT3> m_hit;

	bool m_isStroking = false;
	bool m_isInverted = false;
	double m_elapsed = 0.0;
	std::uint64_t m_dabs = 0;
	DirectX::XMFLOAT3 m_point = {}; // of the last frame on the ground
	float m_flattenHeight = 0.0f;
	std::map<std::uint64_t, Before> m_before; // by id of the tile
	std::map<std::uint64_t, Object> m_objects;
};
