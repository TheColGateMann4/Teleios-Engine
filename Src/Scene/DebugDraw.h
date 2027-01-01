#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h" // BoundingBox

#include <chrono>
#include <span>
#include <vector>

// whether the scene hides the parts of lines which are behind it
enum class DebugDepth : std::uint8_t
{
	Tested,
	AlwaysVisible
};

// as it appears on screen: post processing doesn't change it
struct DebugColor
{
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
	float a = 1.0f;
};

struct DebugStyle
{
	DebugColor color;
	float duration = 0.0f; // seconds of real time, 0 draws in this frame only
	DebugDepth depth = DebugDepth::Tested;
};

struct DebugSegment
{
	DirectX::XMFLOAT3 from;
	DirectX::XMFLOAT3 to;
};

// has to match VS_DebugLine.hlsl
struct DebugVertex
{
	DirectX::XMFLOAT3 position;
	std::uint32_t color; // red in the lowest byte
};

// lines and shapes in world space to look into a running game, reached with Scene::GetDebugDraw. Main thread only.
// Calls made in the fixed stage without a duration stay until the next fixed step, so that they don't flicker in frames
// without one. Only data: without Graphics nothing is drawn, and each update of the scene throws out what ran out
class DebugDraw
{
public:
	using TimePoint = std::chrono::steady_clock::time_point;

	// of all lines which are kept at once, further ones are dropped and counted. 8 MB of vertices
	static constexpr size_t maxLines = 250000;

public: // lines and shapes
	void Line(DirectX::XMFLOAT3 from, DirectX::XMFLOAT3 to, const DebugStyle& style = {});
	void Lines(std::span<const DebugSegment> segments, const DebugStyle& style = {});

	// the head takes a fifth of the length
	void Arrow(DirectX::XMFLOAT3 from, DirectX::XMFLOAT3 to, const DebugStyle& style = {});
	// an arrow, the direction doesn't have to be normalized
	void Ray(DirectX::XMFLOAT3 origin, DirectX::XMFLOAT3 direction, float length, const DebugStyle& style = {});

	// rotation is a quaternion
	void Box(DirectX::XMFLOAT3 center, DirectX::XMFLOAT3 halfExtents, DirectX::XMFLOAT4 rotation, const DebugStyle& style = {});
	// an empty box draws nothing
	void BoundingBox(const ::BoundingBox& box, const DebugStyle& style = {});

	void Circle(DirectX::XMFLOAT3 center, DirectX::XMFLOAT3 normal, float radius, const DebugStyle& style = {});
	void Sphere(DirectX::XMFLOAT3 center, float radius, const DebugStyle& style = {});
	// between the centers of its two round ends
	void Capsule(DirectX::XMFLOAT3 from, DirectX::XMFLOAT3 to, float radius, const DebugStyle& style = {});
	void Cone(DirectX::XMFLOAT3 apex, DirectX::XMFLOAT3 baseCenter, float baseRadius, const DebugStyle& style = {});

	// of a view projection with depth from 0 to 1, such as view * projection of a camera
	void Frustum(const DirectX::XMMATRIX& viewProjection, const DebugStyle& style = {});

	// X red, Y green, Z blue, each of the given length whatever the scale of the matrix is. The color of the style is ignored
	void Axes(const DirectX::XMMATRIX& transform, float size = 1.0f, const DebugStyle& style = {});

	// marks a point
	void Cross(DirectX::XMFLOAT3 position, float size = 0.25f, const DebugStyle& style = {});

	// in the XZ plane
	void Grid(DirectX::XMFLOAT3 center, float cellSize, unsigned int cellsPerSide, const DebugStyle& style = {});

public:
	// while disabled everything is gone and calls do nothing
	void SetEnabled(bool enabled);
	bool IsEnabled() const;

	// also lines which have time left
	void Clear();

	// dropped because of maxLines, since the start
	std::uint64_t GetDroppedLineCount() const;

public: // the engine
	// from here to EndFixedSteps lines without duration stay until the next call of this
	void BeginFixedStep();
	void EndFixedSteps();

	// collects what is drawn in this frame and forgets what was only for it or ran out
	void EndFrame(TimePoint now = std::chrono::steady_clock::now());

	// of the last EndFrame, two for each line
	std::span<const DebugVertex> GetVertices(DebugDepth depth) const;

private:
	struct TimedLine
	{
		DebugVertex from;
		DebugVertex to;
		float duration;
		TimePoint end; // set when it is drawn first
		bool isStarted = false;
	};

	struct Batch // of one depth mode
	{
		std::vector<DebugVertex> frame;
		std::vector<DebugVertex> fixed;
		std::vector<TimedLine> timed;
		std::vector<DebugVertex> drawn;
	};

private:
	void AddCircleArc(DirectX::FXMVECTOR center, DirectX::FXMVECTOR axisA, DirectX::FXMVECTOR axisB, unsigned int segments, float angle, const DebugStyle& style);
	void AddLine(DirectX::FXMVECTOR from, DirectX::FXMVECTOR to, const DebugStyle& style);
	// twelve edges between corners whose bits are their side of x, y and z
	void AddBoxEdges(const DirectX::XMVECTOR (&corners)[8], const DebugStyle& style);

	size_t GetKeptLineCount() const;

private:
	Batch m_batches[2]; // by DebugDepth
	std::uint64_t m_droppedLines = 0;
	bool m_enabled = true;
	bool m_isInFixedStep = false;
};
