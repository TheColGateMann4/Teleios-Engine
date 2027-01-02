#include "EditorGizmo.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace
{
	using DirectX::XMFLOAT2;
	using DirectX::XMFLOAT3;
	using DirectX::XMVECTOR;
	using DirectX::XMMATRIX;

	constexpr float nearDepth = 0.05f; // nothing closer to the camera is drawn
	constexpr float hitPixels = 7.0f;
	constexpr float middlePixels = 8.0f;
	constexpr float smallestScale = 0.01f;

	// of the camera. Points are taken relative to it before anything else, so that far from the origin nothing is lost
	XMFLOAT3 GetEye(const ScreenView& view)
	{
		const auto& m = view.view.m;

		return { -(m[3][0] * m[0][0] + m[3][1] * m[0][1] + m[3][2] * m[0][2]), -(m[3][0] * m[1][0] + m[3][1] * m[1][1] + m[3][2] * m[1][2]),
			-(m[3][0] * m[2][0] + m[3][1] * m[2][1] + m[3][2] * m[2][2]) };
	}

	XMVECTOR Load(const XMFLOAT3& value)
	{
		return DirectX::XMLoadFloat3(&value);
	}

	XMFLOAT3 Store(XMVECTOR value)
	{
		XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, value);

		return result;
	}

	float Dot(XMVECTOR first, XMVECTOR second)
	{
		return DirectX::XMVectorGetX(DirectX::XMVector3Dot(first, second));
	}

	// of a position relative to the camera, into the space of the camera
	XMFLOAT3 ToView(const ScreenView& view, XMVECTOR relative)
	{
		const auto& m = view.view.m;
		const XMFLOAT3 p = Store(relative);

		return { p.x * m[0][0] + p.y * m[1][0] + p.z * m[2][0], p.x * m[0][1] + p.y * m[1][1] + p.z * m[2][1],
			p.x * m[0][2] + p.y * m[1][2] + p.z * m[2][2] };
	}

	XMFLOAT2 Project(const ScreenView& view, const XMFLOAT3& p)
	{
		const auto& m = view.projection.m;

		return { (p.x * m[0][0] / p.z + m[2][0] + 1.0f) * 0.5f * view.size.x, (1.0f - p.y * m[1][1] / p.z - m[2][1]) * 0.5f * view.size.y };
	}

	// from the camera through a point of the window
	XMVECTOR GetDirection(const ScreenView& view, XMFLOAT2 point)
	{
		const auto& m = view.projection.m;
		const auto& v = view.view.m;

		const float x = (2.0f * point.x / view.size.x - 1.0f - m[2][0]) / m[0][0];
		const float y = (1.0f - 2.0f * point.y / view.size.y - m[2][1]) / m[1][1];

		return DirectX::XMVector3Normalize(DirectX::XMVectorSet(x * v[0][0] + y * v[0][1] + v[0][2], x * v[1][0] + y * v[1][1] + v[1][2],
			x * v[2][0] + y * v[2][1] + v[2][2], 0.0f));
	}

	XMVECTOR FromPivot(const ScreenView& view, const XMFLOAT3& pivot)
	{
		return DirectX::XMVectorSubtract(Load(pivot), Load(GetEye(view)));
	}

	// the points of a line in the world, relative to the camera. Parts behind it are cut off, which can split nothing here
	// since all shapes are small against their distance
	bool AddPoints(const ScreenView& view, std::span<const XMVECTOR> points, std::vector<XMFLOAT2>& result)
	{
		for (const XMVECTOR point : points)
		{
			const XMFLOAT3 value = ToView(view, point);

			if (value.z < nearDepth)
				return false;

			result.push_back(Project(view, value));
		}

		return true;
	}

	void AddShape(const ScreenView& view, std::vector<GizmoShape>& shapes, GizmoHandle handle, std::span<const XMVECTOR> points, bool isFilled = false)
	{
		GizmoShape shape;
		shape.handle = handle;
		shape.isFilled = isFilled;

		if (AddPoints(view, points, shape.points))
			shapes.push_back(std::move(shape));
	}

	void AddSquare(std::vector<GizmoShape>& shapes, GizmoHandle handle, XMFLOAT2 center, float half)
	{
		shapes.push_back({ handle, { { center.x - half, center.y - half }, { center.x + half, center.y - half },
			{ center.x + half, center.y + half }, { center.x - half, center.y + half } }, true });
	}

	// two axes of length 1 which are square to the normal and to each other
	std::pair<XMVECTOR, XMVECTOR> GetSides(XMVECTOR normal)
	{
		const XMVECTOR other = std::fabs(DirectX::XMVectorGetY(normal)) < 0.9f ? DirectX::g_XMIdentityR1 : DirectX::g_XMIdentityR0;
		const XMVECTOR first = DirectX::XMVector3Normalize(DirectX::XMVector3Cross(other, normal));

		return { first, DirectX::XMVector3Cross(normal, first) };
	}

	float GetDistance(XMFLOAT2 point, XMFLOAT2 from, XMFLOAT2 to)
	{
		const float x = to.x - from.x;
		const float y = to.y - from.y;
		const float length = x * x + y * y;
		const float t = length > 0.0f ? std::clamp(((point.x - from.x) * x + (point.y - from.y) * y) / length, 0.0f, 1.0f) : 0.0f;

		return std::hypot(point.x - from.x - t * x, point.y - from.y - t * y);
	}

	bool IsInside(XMFLOAT2 point, std::span<const XMFLOAT2> corners)
	{
		bool isInside = false;

		for (size_t i = 0, j = corners.size() - 1; i < corners.size(); j = i++)
		{
			const XMFLOAT2 a = corners[i];
			const XMFLOAT2 b = corners[j];

			if ((a.y > point.y) != (b.y > point.y) && point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
				isInside = !isInside;
		}

		return isInside;
	}

	size_t GetAxisIndex(GizmoHandle handle)
	{
		return static_cast<size_t>(handle) - static_cast<size_t>(GizmoHandle::X);
	}

	bool IsAxis(GizmoHandle handle)
	{
		return handle == GizmoHandle::X || handle == GizmoHandle::Y || handle == GizmoHandle::Z;
	}

	bool IsPlane(GizmoHandle handle)
	{
		return handle == GizmoHandle::YZ || handle == GizmoHandle::ZX || handle == GizmoHandle::XY;
	}

	// the axis which a plane doesn't hold
	size_t GetPlaneNormal(GizmoHandle handle)
	{
		return static_cast<size_t>(handle) - static_cast<size_t>(GizmoHandle::YZ);
	}

	float Snap(float value, float step)
	{
		return step > 0.0f ? std::round(value / step) * step : value;
	}
}

float EditorGizmo::GetSize(const ScreenView& view, XMFLOAT3 pivot)
{
	const float depth = ToView(view, FromPivot(view, pivot)).z;

	if (depth < nearDepth || view.size.y <= 0.0f)
		return 0.0f;

	return pixels * depth * 2.0f / (view.projection.m[1][1] * view.size.y);
}

std::vector<GizmoShape> EditorGizmo::GetShapes(const ScreenView& view, GizmoMode mode, const GizmoFrame& frame)
{
	std::vector<GizmoShape> shapes;

	const float size = GetSize(view, frame.pivot);

	if (size <= 0.0f)
		return shapes;

	using namespace DirectX;

	const XMVECTOR pivot = FromPivot(view, frame.pivot);
	const XMVECTOR toEye = XMVector3Normalize(XMVectorNegate(pivot));
	const XMFLOAT2 center = Project(view, ToView(view, pivot));

	const auto addCircle = [&](GizmoHandle handle, XMVECTOR normal, float radius)
		{
			constexpr size_t count = 64;

			const auto [first, second] = GetSides(normal);
			std::array<XMVECTOR, count + 1> points;

			for (size_t i = 0; i <= count; i++)
			{
				const float angle = XM_2PI * static_cast<float>(i) / static_cast<float>(count);

				points[i] = pivot + radius * (std::cos(angle) * first + std::sin(angle) * second);
			}

			AddShape(view, shapes, handle, points);
		};

	if (mode == GizmoMode::Rotate)
	{
		for (size_t i = 0; i < 3; i++)
			addCircle(static_cast<GizmoHandle>(static_cast<size_t>(GizmoHandle::X) + i), XMVector3Normalize(Load(frame.axes[i])), size);

		addCircle(GizmoHandle::Middle, toEye, size * 1.25f);

		return shapes;
	}

	for (size_t i = 0; i < 3; i++)
	{
		const GizmoHandle handle = static_cast<GizmoHandle>(static_cast<size_t>(GizmoHandle::X) + i);
		const XMVECTOR axis = XMVector3Normalize(Load(frame.axes[i]));

		// one which points at the camera has no length to drag along
		if (std::fabs(Dot(axis, toEye)) > 0.99f)
			continue;

		const XMVECTOR end = pivot + size * axis;
		const XMVECTOR line[] = { pivot + size * 0.15f * axis, end };

		AddShape(view, shapes, handle, line);

		// an arrow or a box at the end
		const XMFLOAT3 tip = ToView(view, end);

		if (tip.z < nearDepth)
			continue;

		const XMFLOAT2 point = Project(view, tip);

		if (mode == GizmoMode::Scale)
			AddSquare(shapes, handle, point, 5.0f);
		else
		{
			const float length = std::hypot(point.x - center.x, point.y - center.y);

			if (length > 1.0f)
			{
				const XMFLOAT2 along = { (point.x - center.x) / length, (point.y - center.y) / length };

				shapes.push_back({ handle, { { point.x + along.x * 12.0f, point.y + along.y * 12.0f }, { point.x - along.y * 5.0f, point.y + along.x * 5.0f },
					{ point.x + along.y * 5.0f, point.y - along.x * 5.0f } }, true });
			}
		}
	}

	for (size_t i = 0; i < 3; i++)
	{
		const XMVECTOR normal = XMVector3Normalize(Load(frame.axes[i]));

		if (std::fabs(Dot(normal, toEye)) < 0.15f)
			continue;

		const XMVECTOR first = size * XMVector3Normalize(Load(frame.axes[(i + 1) % 3]));
		const XMVECTOR second = size * XMVector3Normalize(Load(frame.axes[(i + 2) % 3]));

		const XMVECTOR corners[] = { pivot + 0.28f * first + 0.28f * second, pivot + 0.55f * first + 0.28f * second,
			pivot + 0.55f * first + 0.55f * second, pivot + 0.28f * first + 0.55f * second };

		AddShape(view, shapes, static_cast<GizmoHandle>(static_cast<size_t>(GizmoHandle::YZ) + i), corners, true);
	}

	AddSquare(shapes, GizmoHandle::Middle, center, middlePixels);

	return shapes;
}

GizmoHandle EditorGizmo::Hit(std::span<const GizmoShape> shapes, XMFLOAT2 point)
{
	GizmoHandle line = GizmoHandle::None;
	GizmoHandle area = GizmoHandle::None;
	float nearest = hitPixels;

	for (const GizmoShape& shape : shapes)
	{
		if (shape.isFilled)
		{
			if (!IsInside(point, shape.points))
				continue;

			// the middle lies on the ends of the axes, and the tips of the axes over the planes
			if (shape.handle == GizmoHandle::Middle)
				return GizmoHandle::Middle;

			if (area == GizmoHandle::None || IsAxis(shape.handle))
				area = shape.handle;

			continue;
		}

		for (size_t i = 1; i < shape.points.size(); i++)
			if (const float distance = GetDistance(point, shape.points[i - 1], shape.points[i]); distance < nearest)
			{
				nearest = distance;
				line = shape.handle;
			}
	}

	return IsAxis(area) || line == GizmoHandle::None ? area : line;
}

GizmoResult EditorGizmo::Apply(GizmoMode mode, const GizmoDelta& delta, const GizmoFrame& frame, const GizmoStart& start, XMFLOAT3 pivot)
{
	using namespace DirectX;

	const XMMATRIX parent = XMLoadFloat4x4(&start.parent);

	XMVECTOR determinant;
	const XMMATRIX inverse = XMMatrixInverse(&determinant, parent);

	GizmoResult result;

	// a parent without volume can't be undone, nothing below it can be placed
	if (std::fabs(XMVectorGetX(determinant)) < 1.0e-12f)
		return result;

	// where it is, relative to the pivot
	const XMVECTOR offset = XMVector3Transform(Load(start.position), parent) - Load(pivot);

	// a movement in the world as one relative to the parent, which far from the origin keeps its accuracy
	const auto move = [&](XMVECTOR movement)
		{
			result.position = Store(Load(start.position) + XMVector3TransformNormal(movement, inverse));
		};

	if (mode == GizmoMode::Move)
		move(Load(delta.translation));
	else if (mode == GizmoMode::Rotate)
	{
		const XMVECTOR axis = XMVector3Normalize(Load(delta.axis));
		const XMVECTOR rotation = XMQuaternionRotationAxis(axis, delta.angle);

		move(XMVector3Rotate(offset, rotation) - offset);

		// the axis as the parent sees it, which turns the other way round in a mirrored one
		XMVECTOR local = XMVector3Normalize(XMVector3TransformNormal(axis, inverse));

		if (XMVectorGetX(determinant) < 0.0f)
			local = XMVectorNegate(local);

		XMFLOAT4 value;
		XMStoreFloat4(&value, XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&start.rotation), XMQuaternionRotationAxis(local, delta.angle))));
		result.rotation = value;
	}
	else
	{
		result.scale = XMFLOAT3{ start.scale.x * delta.factors.x, start.scale.y * delta.factors.y, start.scale.z * delta.factors.z };

		const float factors[] = { delta.factors.x, delta.factors.y, delta.factors.z };
		XMVECTOR scaled = offset;

		for (size_t i = 0; i < 3; i++)
		{
			const XMVECTOR axis = XMVector3Normalize(Load(frame.axes[i]));

			scaled += (factors[i] - 1.0f) * Dot(offset, axis) * axis;
		}

		move(scaled - offset);
	}

	return result;
}

GizmoDrag::GizmoDrag(const ScreenView& view, GizmoMode mode, GizmoHandle handle, const GizmoFrame& frame, XMFLOAT2 point)
	:
	m_mode(mode),
	m_handle(handle),
	m_frame(frame),
	m_point(point),
	m_size(EditorGizmo::GetSize(view, frame.pivot))
{
	using namespace DirectX;

	const XMVECTOR toEye = XMVector3Normalize(XMVectorNegate(FromPivot(view, frame.pivot)));
	XMVECTOR normal = toEye;

	if (mode == GizmoMode::Rotate && IsAxis(handle))
		normal = XMVector3Normalize(Load(frame.axes[GetAxisIndex(handle)]));
	else if (IsPlane(handle))
		normal = XMVector3Normalize(Load(frame.axes[GetPlaneNormal(handle)]));

	m_normal = Store(normal);
	m_startAlong = GetAlongAxis(view, point);
	m_startOnPlane = GetOnPlane(view, point);

	// a ring which is seen edge on is dragged along the window: which way the grabbed side of it goes there
	if (mode == GizmoMode::Rotate && std::fabs(Dot(normal, toEye)) < 0.25f)
	{
		const auto [first, second] = GetSides(normal);
		const XMVECTOR pivot = FromPivot(view, frame.pivot);

		float nearest = FLT_MAX;
		XMFLOAT2 tangent = { 1.0f, 0.0f };

		for (int i = 0; i < 64; i++)
		{
			const float angle = XM_2PI * static_cast<float>(i) / 64.0f;
			const XMVECTOR spoke = m_size * (std::cos(angle) * first + std::sin(angle) * second);

			// the near side, where both sides of the ring lie on each other
			if (Dot(spoke, toEye) < 0.0f)
				continue;

			const XMFLOAT2 at = Project(view, ToView(view, pivot + spoke));
			const XMFLOAT2 next = Project(view, ToView(view, pivot + spoke + 0.05f * XMVector3Cross(normal, spoke)));

			const float distance = std::hypot(at.x - point.x, at.y - point.y);
			const float length = std::hypot(next.x - at.x, next.y - at.y);

			if (distance < nearest && length > 0.01f)
			{
				nearest = distance;
				tangent = { (next.x - at.x) / length, (next.y - at.y) / length };
			}
		}

		m_tangent = tangent;
	}
}

std::optional<float> GizmoDrag::GetAlongAxis(const ScreenView& view, XMFLOAT2 point) const
{
	if (!IsAxis(m_handle))
		return std::nullopt;

	using namespace DirectX;

	const XMVECTOR axis = XMVector3Normalize(Load(m_frame.axes[GetAxisIndex(m_handle)]));
	const XMVECTOR direction = GetDirection(view, point);
	const XMVECTOR start = XMVectorNegate(FromPivot(view, m_frame.pivot)); // the camera, seen from the pivot

	const float dot = Dot(axis, direction);
	const float denominator = 1.0f - dot * dot;

	// along the axis every point of it is as near as the next
	if (denominator < 0.002f)
		return std::nullopt;

	const float along = (Dot(axis, start) - dot * Dot(direction, start)) / denominator;

	// behind the camera
	if (dot * along - Dot(direction, start) <= 0.0f)
		return std::nullopt;

	return along;
}

std::optional<XMFLOAT3> GizmoDrag::GetOnPlane(const ScreenView& view, XMFLOAT2 point) const
{
	using namespace DirectX;

	const XMVECTOR normal = Load(m_normal);
	const XMVECTOR direction = GetDirection(view, point);
	const XMVECTOR pivot = FromPivot(view, m_frame.pivot);

	const float dot = Dot(direction, normal);

	if (std::fabs(dot) < 0.02f)
		return std::nullopt;

	const float distance = Dot(pivot, normal) / dot;

	if (distance <= 0.0f)
		return std::nullopt;

	return Store(distance * direction - pivot);
}

std::optional<GizmoDelta> GizmoDrag::Update(const ScreenView& view, XMFLOAT2 point, float step) const
{
	using namespace DirectX;

	GizmoDelta delta;

	if (m_size <= 0.0f)
		return std::nullopt;

	const float onScreen = ((point.x - m_point.x) - (point.y - m_point.y)) / 100.0f; // to the right and up

	if (m_mode == GizmoMode::Rotate)
	{
		delta.axis = m_normal;

		if (m_tangent)
			delta.angle = ((point.x - m_point.x) * m_tangent->x + (point.y - m_point.y) * m_tangent->y) / EditorGizmo::pixels;
		else
		{
			const std::optional<XMFLOAT3> current = GetOnPlane(view, point);

			if (!current || !m_startOnPlane)
				return std::nullopt;

			const XMVECTOR from = Load(*m_startOnPlane);
			const XMVECTOR to = Load(*current);

			delta.angle = std::atan2(Dot(Load(m_normal), XMVector3Cross(from, to)), Dot(from, to));
		}

		delta.angle = XMConvertToRadians(Snap(XMConvertToDegrees(delta.angle), step));

		return delta;
	}

	const bool isScale = m_mode == GizmoMode::Scale;
	float factors[] = { 1.0f, 1.0f, 1.0f };

	const auto factor = [step](float change)
		{
			float value = Snap(1.0f + change, step);

			// not through nothing and out the other side
			return (std::max)(value, step > 0.0f ? step : smallestScale);
		};

	if (IsAxis(m_handle))
	{
		const std::optional<float> along = GetAlongAxis(view, point);

		if (!along || !m_startAlong)
			return std::nullopt;

		const size_t index = GetAxisIndex(m_handle);

		if (isScale)
			factors[index] = factor((*along - *m_startAlong) / m_size);
		else
			delta.translation = Store(Snap(*along - *m_startAlong, step) * XMVector3Normalize(Load(m_frame.axes[index])));
	}
	else if (isScale && m_handle == GizmoHandle::Middle)
		factors[0] = factors[1] = factors[2] = factor(onScreen);
	else
	{
		const std::optional<XMFLOAT3> current = GetOnPlane(view, point);

		if (!current || !m_startOnPlane)
			return std::nullopt;

		const XMVECTOR movement = Load(*current) - Load(*m_startOnPlane);

		if (isScale)
		{
			const size_t first = (GetPlaneNormal(m_handle) + 1) % 3;
			const size_t second = (GetPlaneNormal(m_handle) + 2) % 3;
			const XMVECTOR outwards = XMVector3Normalize(XMVector3Normalize(Load(m_frame.axes[first])) + XMVector3Normalize(Load(m_frame.axes[second])));

			factors[first] = factors[second] = factor(Dot(movement, outwards) / m_size);
		}
		else
		{
			XMVECTOR translation = XMVectorZero();

			// each axis by itself, so that steps are those of the axes
			for (size_t i = 0; i < 3; i++)
			{
				const XMVECTOR axis = XMVector3Normalize(Load(m_frame.axes[i]));

				if (m_handle == GizmoHandle::Middle || i != GetPlaneNormal(m_handle))
					translation += Snap(Dot(movement, axis), step) * axis;
			}

			delta.translation = Store(translation);
		}
	}

	delta.factors = { factors[0], factors[1], factors[2] };

	return delta;
}
