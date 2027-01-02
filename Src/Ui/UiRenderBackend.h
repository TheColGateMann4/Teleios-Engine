#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

class IndexedTexture;

// what the user interface needs from whoever draws it. UiGraphicsBackend draws with Direct3D 12, tests only count

// position in pixels, color with premultiplied alpha as 0xAABBGGRR
struct UiVertex
{
	float x = 0.0f;
	float y = 0.0f;
	std::uint32_t color = 0;
	float u = 0.0f;
	float v = 0.0f;
};

// 0 is none
using UiGeometryHandle = std::uint32_t;
using UiTextureHandle = std::uint32_t;

struct UiRect
{
	int left = 0;
	int top = 0;
	int right = 0;
	int bottom = 0;
};

enum class UiDrawType : std::uint8_t
{
	Draw,
	// writes the clip mask, the following draws with a reference are only visible where the mask has this value
	ClipSet, // inside of the geometry
	ClipSetInverse, // outside of it
	ClipIntersect // inside of the geometry and of the mask before
};

struct UiDrawCommand
{
	UiDrawType type = UiDrawType::Draw;
	bool hasClip = false; // only for draws
	std::uint8_t clipReference = 0; // the value of the mask which is visible, for clip commands the one which they leave behind
	bool hasScissor = false;
	int transform = -1; // index into UiDrawList::transforms, -1 without one
	UiGeometryHandle geometry = 0;
	UiTextureHandle texture = 0;
	float x = 0.0f;
	float y = 0.0f;
	UiRect scissor = {};
};

// column major, as a position is multiplied from the right
struct UiTransform
{
	float values[16] = {};
};

// everything which is drawn in one frame, in order
struct UiDrawList
{
	std::vector<UiDrawCommand> commands;
	std::vector<UiTransform> transforms;
	unsigned int width = 0;
	unsigned int height = 0;
	// the part of the output which shows the layout of width and height, scaled. Empty for all of it, unscaled
	UiRect area = {};

	void Clear()
	{
		area = {};
		commands.clear();
		transforms.clear();
	}
};

class UiRenderBackend
{
public:
	virtual ~UiRenderBackend() = default;

public:
	// the data stays as it is until it is released
	virtual UiGeometryHandle CreateGeometry(std::span<const UiVertex> vertices, std::span<const int> indices) = 0;
	virtual void ReleaseGeometry(UiGeometryHandle geometry) = 0;

	// RGBA with 8 bits and premultiplied alpha, such as a page of glyphs
	virtual UiTextureHandle CreateTexture(std::span<const std::byte> pixels, unsigned int width, unsigned int height) = 0;

	// an imported texture. 0 if it can't be loaded, with the reason in 'error'
	virtual UiTextureHandle LoadImageFile(const std::string& path, unsigned int& width, unsigned int& height, std::string& error) = 0;

	// a texture of the engine, such as a render texture which a camera draws into
	virtual UiTextureHandle CreateEngineTexture(std::shared_ptr<IndexedTexture> texture) = 0;

	virtual void ReleaseTexture(UiTextureHandle texture) = 0;

	// what the next frame shows. The list stays where it is until the next call or until it is given as nullptr
	virtual void SetDrawList(const UiDrawList* drawList) = 0;
};
