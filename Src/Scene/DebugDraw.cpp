#include "DebugDraw.h"

#include <algorithm>
#include <cmath>

using DirectX::XMFLOAT3;
using DirectX::XMVECTOR;

namespace
{
	constexpr unsigned int circleSegments = 24;
	// longer ones would leave the range of the clock, and are as good as forever
	constexpr float maxDuration = 1.0e9f;

	XMVECTOR Load(const XMFLOAT3& value)
	{
		return DirectX::XMLoadFloat3(&value);
	}

	std::uint32_t PackColor(const DebugColor& color)
	{
		const auto toByte = [](float value) { return static_cast<std::uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };

		return toByte(color.r) | toByte(color.g) << 8 | toByte(color.b) << 16 | toByte(color.a) << 24;
	}

	// two unit vectors at right angles to the direction and to each other
	void GetPerpendiculars(DirectX::FXMVECTOR direction, XMVECTOR& first, XMVECTOR& second)
	{
		using namespace DirectX;

		const XMVECTOR axis = XMVector3Normalize(direction);
		const XMVECTOR helper = std::abs(XMVectorGetY(axis)) < 0.99f ? XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f) : XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);

		first = XMVector3Normalize(XMVector3Cross(helper, axis));
		second = XMVector3Cross(axis, first);
	}
}

void DebugDraw::Line(XMFLOAT3 from, XMFLOAT3 to, const DebugStyle& style)
{
	AddLine(Load(from), Load(to), style);
}

void DebugDraw::Lines(std::span<const DebugSegment> segments, const DebugStyle& style)
{
	for (const DebugSegment& segment : segments)
		AddLine(Load(segment.from), Load(segment.to), style);
}

void DebugDraw::Arrow(XMFLOAT3 from, XMFLOAT3 to, const DebugStyle& style)
{
	using namespace DirectX;

	const XMVECTOR start = Load(from);
	const XMVECTOR tip = Load(to);
	const XMVECTOR direction = tip - start;

	AddLine(start, tip, style);

	const float length = XMVectorGetX(XMVector3Length(direction));

	if (!(length > 0.0f))
		return;

	XMVECTOR side;
	XMVECTOR up;
	GetPerpendiculars(direction, side, up);

	const XMVECTOR headBase = tip - direction * 0.2f;

	for (const XMVECTOR offset : { side, -side, up, -up })
		AddLine(tip, headBase + offset * (length * 0.08f), style);
}

void DebugDraw::Ray(XMFLOAT3 origin, XMFLOAT3 direction, float length, const DebugStyle& style)
{
	using namespace DirectX;

	XMFLOAT3 end;
	XMStoreFloat3(&end, Load(origin) + XMVector3Normalize(Load(direction)) * length);

	Arrow(origin, end, style);
}

void DebugDraw::Box(XMFLOAT3 center, XMFLOAT3 halfExtents, DirectX::XMFLOAT4 rotation, const DebugStyle& style)
{
	using namespace DirectX;

	const XMVECTOR quaternion = XMLoadFloat4(&rotation);
	XMVECTOR corners[8];

	for (unsigned int i = 0; i < 8; i++)
	{
		const XMVECTOR offset = XMVectorSet(
			(i & 1) ? halfExtents.x : -halfExtents.x,
			(i & 2) ? halfExtents.y : -halfExtents.y,
			(i & 4) ? halfExtents.z : -halfExtents.z,
			0.0f);

		corners[i] = Load(center) + XMVector3Rotate(offset, quaternion);
	}

	AddBoxEdges(corners, style);
}

void DebugDraw::BoundingBox(const ::BoundingBox& box, const DebugStyle& style)
{
	if (box.min.x > box.max.x || box.min.y > box.max.y || box.min.z > box.max.z)
		return;

	XMVECTOR corners[8];

	for (unsigned int i = 0; i < 8; i++)
		corners[i] = DirectX::XMVectorSet(
			(i & 1) ? box.max.x : box.min.x,
			(i & 2) ? box.max.y : box.min.y,
			(i & 4) ? box.max.z : box.min.z,
			0.0f);

	AddBoxEdges(corners, style);
}

void DebugDraw::Circle(XMFLOAT3 center, XMFLOAT3 normal, float radius, const DebugStyle& style)
{
	using namespace DirectX;

	XMVECTOR first;
	XMVECTOR second;
	GetPerpendiculars(Load(normal), first, second);

	AddCircleArc(Load(center), first * radius, second * radius, circleSegments, XM_2PI, style);
}

void DebugDraw::Sphere(XMFLOAT3 center, float radius, const DebugStyle& style)
{
	Circle(center, { 1.0f, 0.0f, 0.0f }, radius, style);
	Circle(center, { 0.0f, 1.0f, 0.0f }, radius, style);
	Circle(center, { 0.0f, 0.0f, 1.0f }, radius, style);
}

void DebugDraw::Capsule(XMFLOAT3 from, XMFLOAT3 to, float radius, const DebugStyle& style)
{
	using namespace DirectX;

	const XMVECTOR start = Load(from);
	const XMVECTOR end = Load(to);

	// a capsule without length is a sphere, which stands upright
	const XMVECTOR axis = XMVectorGetX(XMVector3LengthSq(end - start)) > 0.0f ? XMVector3Normalize(end - start) : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

	XMVECTOR first;
	XMVECTOR second;
	GetPerpendiculars(axis, first, second);

	first *= radius;
	second *= radius;

	AddCircleArc(start, first, second, circleSegments, XM_2PI, style);
	AddCircleArc(end, first, second, circleSegments, XM_2PI, style);

	for (const XMVECTOR offset : { first, -first, second, -second })
		AddLine(start + offset, end + offset, style);

	// the round ends
	for (const XMVECTOR side : { first, second })
	{
		AddCircleArc(end, side, axis * radius, circleSegments / 2, XM_PI, style);
		AddCircleArc(start, side, -axis * radius, circleSegments / 2, XM_PI, style);
	}
}

void DebugDraw::Cone(XMFLOAT3 apex, XMFLOAT3 baseCenter, float baseRadius, const DebugStyle& style)
{
	using namespace DirectX;

	const XMVECTOR tip = Load(apex);
	const XMVECTOR base = Load(baseCenter);

	XMVECTOR first;
	XMVECTOR second;
	GetPerpendiculars(base - tip, first, second);

	first *= baseRadius;
	second *= baseRadius;

	AddCircleArc(base, first, second, circleSegments, XM_2PI, style);

	for (const XMVECTOR offset : { first, -first, second, -second })
		AddLine(tip, base + offset, style);
}

void DebugDraw::Frustum(const DirectX::XMMATRIX& viewProjection, const DebugStyle& style)
{
	using namespace DirectX;

	const XMMATRIX inverse = XMMatrixInverse(nullptr, viewProjection);
	XMVECTOR corners[8];

	for (unsigned int i = 0; i < 8; i++)
		corners[i] = XMVector3TransformCoord(XMVectorSet((i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : 0.0f, 1.0f), inverse);

	AddBoxEdges(corners, style);
}

void DebugDraw::Axes(const DirectX::XMMATRIX& transform, float size, const DebugStyle& style)
{
	using namespace DirectX;

	const DebugColor colors[3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };

	for (unsigned int i = 0; i < 3; i++)
	{
		DebugStyle axisStyle = style;
		axisStyle.color = colors[i];

		AddLine(transform.r[3], transform.r[3] + XMVector3Normalize(transform.r[i]) * size, axisStyle);
	}
}

void DebugDraw::Cross(XMFLOAT3 position, float size, const DebugStyle& style)
{
	const float half = size * 0.5f;

	Line({ position.x - half, position.y, position.z }, { position.x + half, position.y, position.z }, style);
	Line({ position.x, position.y - half, position.z }, { position.x, position.y + half, position.z }, style);
	Line({ position.x, position.y, position.z - half }, { position.x, position.y, position.z + half }, style);
}

void DebugDraw::Grid(XMFLOAT3 center, float cellSize, unsigned int cellsPerSide, const DebugStyle& style)
{
	if (!m_enabled || cellsPerSide == 0)
		return;

	const float half = cellSize * static_cast<float>(cellsPerSide) * 0.5f;

	// no more than fit, however many were asked for
	const unsigned int lines = (std::min)(cellsPerSide, static_cast<unsigned int>(maxLines)) + 1;

	for (unsigned int i = 0; i < lines; i++)
	{
		const float offset = -half + cellSize * static_cast<float>(i);

		Line({ center.x + offset, center.y, center.z - half }, { center.x + offset, center.y, center.z + half }, style);
		Line({ center.x - half, center.y, center.z + offset }, { center.x + half, center.y, center.z + offset }, style);
	}
}

void DebugDraw::SetEnabled(bool enabled)
{
	m_enabled = enabled;

	if (!enabled)
		Clear();
}

bool DebugDraw::IsEnabled() const
{
	return m_enabled;
}

void DebugDraw::Clear()
{
	for (Batch& batch : m_batches)
	{
		batch.frame.clear();
		batch.fixed.clear();
		batch.timed.clear();
		batch.drawn.clear();
	}
}

std::uint64_t DebugDraw::GetDroppedLineCount() const
{
	return m_droppedLines;
}

void DebugDraw::BeginFixedStep()
{
	m_isInFixedStep = true;

	for (Batch& batch : m_batches)
		batch.fixed.clear();
}

void DebugDraw::EndFixedSteps()
{
	m_isInFixedStep = false;
}

void DebugDraw::EndFrame(TimePoint now)
{
	for (Batch& batch : m_batches)
	{
		batch.drawn.clear();

		// swapped, so that lines of one frame are not copied
		batch.drawn.swap(batch.frame);
		batch.drawn.insert(batch.drawn.end(), batch.fixed.begin(), batch.fixed.end());

		std::erase_if(batch.timed, [now](const TimedLine& line) { return line.isStarted && now >= line.end; });

		for (TimedLine& line : batch.timed)
		{
			if (!line.isStarted)
			{
				line.end = now + std::chrono::duration_cast<TimePoint::duration>(std::chrono::duration<float>(line.duration));
				line.isStarted = true;
			}

			batch.drawn.push_back(line.from);
			batch.drawn.push_back(line.to);
		}
	}
}

std::span<const DebugVertex> DebugDraw::GetVertices(DebugDepth depth) const
{
	return m_batches[static_cast<size_t>(depth)].drawn;
}

void DebugDraw::AddCircleArc(DirectX::FXMVECTOR center, DirectX::FXMVECTOR axisA, DirectX::FXMVECTOR axisB, unsigned int segments, float angle, const DebugStyle& style)
{
	using namespace DirectX;

	XMVECTOR previous = center + axisA;

	for (unsigned int i = 1; i <= segments; i++)
	{
		float sine;
		float cosine;
		XMScalarSinCos(&sine, &cosine, angle * static_cast<float>(i) / static_cast<float>(segments));

		const XMVECTOR next = center + axisA * cosine + axisB * sine;

		AddLine(previous, next, style);

		previous = next;
	}
}

void DebugDraw::AddLine(DirectX::FXMVECTOR from, DirectX::FXMVECTOR to, const DebugStyle& style)
{
	if (!m_enabled)
		return;

	if (GetKeptLineCount() >= maxLines)
	{
		m_droppedLines++;
		return;
	}

	const std::uint32_t color = PackColor(style.color);

	DebugVertex start = { {}, color };
	DebugVertex end = { {}, color };
	DirectX::XMStoreFloat3(&start.position, from);
	DirectX::XMStoreFloat3(&end.position, to);

	Batch& batch = m_batches[static_cast<size_t>(style.depth)];

	if (style.duration > 0.0f)
		batch.timed.push_back({ start, end, (std::min)(style.duration, maxDuration) });
	else
	{
		std::vector<DebugVertex>& vertices = m_isInFixedStep ? batch.fixed : batch.frame;

		vertices.push_back(start);
		vertices.push_back(end);
	}
}

void DebugDraw::AddBoxEdges(const DirectX::XMVECTOR (&corners)[8], const DebugStyle& style)
{
	// each edge goes from a corner to the one which differs in a single bit
	for (unsigned int i = 0; i < 8; i++)
		for (const unsigned int bit : { 1u, 2u, 4u })
			if ((i & bit) == 0)
				AddLine(corners[i], corners[i | bit], style);
}

size_t DebugDraw::GetKeptLineCount() const
{
	size_t count = 0;

	for (const Batch& batch : m_batches)
		count += (batch.frame.size() + batch.fixed.size()) / 2 + batch.timed.size();

	return count;
}
