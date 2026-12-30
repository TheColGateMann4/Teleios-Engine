#include "AudioPathfinder.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>

using namespace DirectX;

namespace
{
	// an edge goes from a point to one of these neighbours. The opposite ones belong to the neighbour
	constexpr int edgeCount = 17;
	constexpr int edges[edgeCount][3] =
	{
		{ 1, 0, 0 }, { 0, 0, 1 }, { 1, 0, 1 }, { 1, 0, -1 }, { 2, 0, 1 }, { 1, 0, 2 }, { 2, 0, -1 }, { 1, 0, -2 },
		{ -1, 1, -1 }, { -1, 1, 0 }, { -1, 1, 1 }, { 0, 1, -1 }, { 0, 1, 0 }, { 0, 1, 1 }, { 1, 1, -1 }, { 1, 1, 0 }, { 1, 1, 1 }
	};

	// steps from the listener and to the source reach this many point spacings
	constexpr float connectReach = 2.6f;

	// ways which leave or arrive this far apart are different ones
	constexpr float differentHeading = 1.05f; // radians, 60 degrees
	constexpr float differentArrival = 0.6f; // radians, 34 degrees

	// a search is started again when the listener is this far from where it was made
	constexpr float searchAgainDistance = 0.4f;
	constexpr float jumpDistance = 4.0f; // and at once beyond this

	constexpr float unreached = 1.0e30f;
	constexpr int tighteningPasses = 3;
	constexpr int tighteningSteps = 7;
	constexpr unsigned int triangleLeafSize = 4;

	XMVECTOR Load(const XMFLOAT3& value)
	{
		return XMLoadFloat3(&value);
	}

	XMFLOAT3 Store(FXMVECTOR value)
	{
		XMFLOAT3 result;
		XMStoreFloat3(&result, value);

		return result;
	}

	float Distance(const XMFLOAT3& first, const XMFLOAT3& second)
	{
		return XMVectorGetX(XMVector3Length(Load(first) - Load(second)));
	}

	float Angle(FXMVECTOR first, FXMVECTOR second)
	{
		const float cosine = XMVectorGetX(XMVector3Dot(XMVector3Normalize(first), XMVector3Normalize(second)));

		return std::acos(std::clamp(cosine, -1.0f, 1.0f));
	}

	float HeadingDifference(float first, float second)
	{
		const float difference = std::fabs(first - second);

		return std::min(difference, XM_2PI - difference);
	}

	// segment from the origin by the given step against a box
	bool CrossesBox(const float* origin, const float* step, const XMFLOAT3& lo, const XMFLOAT3& hi)
	{
		const float low[3] = { lo.x, lo.y, lo.z };
		const float high[3] = { hi.x, hi.y, hi.z };
		float enter = 0.0f;
		float leave = 1.0f;

		for (int axis = 0; axis < 3; axis++)
		{
			if (std::fabs(step[axis]) < 1.0e-9f)
			{
				if (origin[axis] < low[axis] || origin[axis] > high[axis])
					return false;

				continue;
			}

			float first = (low[axis] - origin[axis]) / step[axis];
			float second = (high[axis] - origin[axis]) / step[axis];

			if (first > second)
				std::swap(first, second);

			enter = std::max(enter, first);
			leave = std::min(leave, second);

			if (enter > leave)
				return false;
		}

		return true;
	}

	bool CrossesTriangle(FXMVECTOR origin, FXMVECTOR step, const XMFLOAT3* corners)
	{
		const XMVECTOR first = Load(corners[0]);
		const XMVECTOR edge1 = Load(corners[1]) - first;
		const XMVECTOR edge2 = Load(corners[2]) - first;
		const XMVECTOR p = XMVector3Cross(step, edge2);
		const float determinant = XMVectorGetX(XMVector3Dot(edge1, p));

		if (std::fabs(determinant) < 1.0e-9f)
			return false;

		const float inverse = 1.0f / determinant;
		const XMVECTOR toOrigin = origin - first;
		const float u = XMVectorGetX(XMVector3Dot(toOrigin, p)) * inverse;

		if (u < 0.0f || u > 1.0f)
			return false;

		const XMVECTOR q = XMVector3Cross(toOrigin, edge1);
		const float v = XMVectorGetX(XMVector3Dot(step, q)) * inverse;

		if (v < 0.0f || u + v > 1.0f)
			return false;

		const float hit = XMVectorGetX(XMVector3Dot(edge2, q)) * inverse;

		return hit > 0.0f && hit < 1.0f;
	}

	int FloorDivide(float value, float divisor)
	{
		return static_cast<int>(std::floor(value / divisor));
	}

	int Wrap(int value, int size)
	{
		const int rest = value % size;

		return rest < 0 ? rest + size : rest;
	}
}

float AudioPathLoss::GetGain(float bend, int band)
{
	return std::pow(10.0f, -decibelsPerRightAngle[band] * (std::min(bend, maxBend) / XM_PIDIV2) / 20.0f);
}

AudioPathfinder::AudioPathfinder(const AudioPathfinderOptions& options)
	:
	m_options(options),
	m_width(2 * options.halfWidth + 1),
	m_height(options.layersBelow + options.layersAbove + 1)
{
	THROW_INTERNAL_ERROR_IF("Audio path grid needs a positive spacing and size", options.spacing <= 0.0f || options.layerSpacing <= 0.0f
		|| options.halfWidth < 1 || options.layersBelow < 0 || options.layersAbove < 0 || options.searchBudget == 0);

	const size_t count = static_cast<size_t>(m_width) * m_width * m_height;

	m_cells.resize(count);
	m_done.points.resize(count);
	m_next.points.resize(count);
}

AudioPathfinder::MeshId AudioPathfinder::AddMesh(const AudioMeshDescription& description)
{
	THROW_INTERNAL_ERROR_IF("Audio mesh index count has to be a multiple of 3", description.indices.empty() || description.indices.size() % 3 != 0);

	Mesh mesh;
	mesh.pose = description.pose;
	mesh.isUsed = true;

	std::vector<XMFLOAT3> corners;
	corners.reserve(description.indices.size());

	for (const unsigned int index : description.indices)
	{
		THROW_INTERNAL_ERROR_IF("Audio mesh index is out of range", index >= description.vertices.size());

		corners.push_back(description.vertices[index]);
	}

	// triangles are ordered by the tree
	std::vector<unsigned int> triangles(corners.size() / 3);

	for (unsigned int i = 0; i < triangles.size(); i++)
		triangles[i] = i;

	mesh.corners = std::move(corners);
	BuildNodes(mesh, triangles, 0, static_cast<unsigned int>(triangles.size()));

	std::vector<XMFLOAT3> ordered;
	ordered.reserve(mesh.corners.size());

	for (const unsigned int triangle : triangles)
		ordered.insert(ordered.end(), mesh.corners.begin() + triangle * 3, mesh.corners.begin() + triangle * 3 + 3);

	mesh.corners = std::move(ordered);
	UpdateBounds(mesh);
	ForgetEdges(mesh.lo, mesh.hi);

	MeshId id = 0;

	while (id < m_meshes.size() && m_meshes[id].isUsed)
		id++;

	if (id == m_meshes.size())
		m_meshes.push_back(std::move(mesh));
	else
		m_meshes[id] = std::move(mesh);

	return id;
}

void AudioPathfinder::BuildNodes(Mesh& mesh, std::vector<unsigned int>& triangles, unsigned int first, unsigned int count)
{
	XMVECTOR lo = XMVectorReplicate(unreached);
	XMVECTOR hi = XMVectorReplicate(-unreached);

	for (unsigned int i = first; i < first + count; i++)
		for (unsigned int corner = 0; corner < 3; corner++)
		{
			const XMVECTOR point = Load(mesh.corners[triangles[i] * 3 + corner]);
			lo = XMVectorMin(lo, point);
			hi = XMVectorMax(hi, point);
		}

	const unsigned int node = static_cast<unsigned int>(mesh.nodes.size());
	mesh.nodes.push_back({ Store(lo), Store(hi), first, count });

	if (count <= triangleLeafSize)
		return;

	// halved along the longest side
	const XMFLOAT3 size = Store(hi - lo);
	const int axis = size.x > size.y && size.x > size.z ? 0 : size.y > size.z ? 1 : 2;

	const auto center = [&](unsigned int triangle)
		{
			float sum = 0.0f;

			for (unsigned int corner = 0; corner < 3; corner++)
				sum += (&mesh.corners[triangle * 3 + corner].x)[axis];

			return sum;
		};

	const unsigned int half = count / 2;

	std::nth_element(triangles.begin() + first, triangles.begin() + first + half, triangles.begin() + first + count,
		[&](unsigned int left, unsigned int right) { return center(left) < center(right); });

	mesh.nodes[node].count = 0;
	BuildNodes(mesh, triangles, first, half);
	mesh.nodes[node].first = static_cast<unsigned int>(mesh.nodes.size());
	BuildNodes(mesh, triangles, first + half, count - half);
}

void AudioPathfinder::UpdateBounds(Mesh& mesh)
{
	const Node& root = mesh.nodes.front();
	XMVECTOR lo = XMVectorReplicate(unreached);
	XMVECTOR hi = XMVectorReplicate(-unreached);

	for (int corner = 0; corner < 8; corner++)
	{
		const XMVECTOR local = XMVectorSet((corner & 1) ? root.hi.x : root.lo.x, (corner & 2) ? root.hi.y : root.lo.y, (corner & 4) ? root.hi.z : root.lo.z, 0.0f);
		const XMVECTOR point = XMVector3Rotate(local, XMLoadFloat4(&mesh.pose.rotation)) + Load(mesh.pose.position);

		lo = XMVectorMin(lo, point);
		hi = XMVectorMax(hi, point);
	}

	mesh.lo = Store(lo);
	mesh.hi = Store(hi);
}

void AudioPathfinder::SetMeshPose(MeshId id, const AudioPose& pose)
{
	THROW_INTERNAL_ERROR_IF("Unknown audio path mesh", id >= m_meshes.size() || !m_meshes[id].isUsed);

	Mesh& mesh = m_meshes[id];

	// a scene sets the pose of movable geometry in every frame
	if (std::memcmp(&mesh.pose, &pose, sizeof(AudioPose)) == 0)
		return;

	ForgetEdges(mesh.lo, mesh.hi);
	mesh.pose = pose;
	UpdateBounds(mesh);
	ForgetEdges(mesh.lo, mesh.hi);
}

void AudioPathfinder::RemoveMesh(MeshId id) noexcept
{
	if (id >= m_meshes.size() || !m_meshes[id].isUsed)
		return;

	ForgetEdges(m_meshes[id].lo, m_meshes[id].hi);
	m_meshes[id] = Mesh{};
}

bool AudioPathfinder::IsBlocked(const Mesh& mesh, const XMFLOAT3& from, const XMFLOAT3& to) const
{
	// the segment is moved into the space of the mesh
	const XMVECTOR rotation = XMLoadFloat4(&mesh.pose.rotation);
	const XMVECTOR origin = XMVector3InverseRotate(Load(from) - Load(mesh.pose.position), rotation);
	const XMVECTOR step = XMVector3InverseRotate(Load(to) - Load(mesh.pose.position), rotation) - origin;

	const XMFLOAT3 originValue = Store(origin);
	const XMFLOAT3 stepValue = Store(step);

	unsigned int stack[64];
	unsigned int size = 0;
	stack[size++] = 0;

	while (size > 0)
	{
		const unsigned int index = stack[--size];
		const Node& node = mesh.nodes[index];

		if (!CrossesBox(&originValue.x, &stepValue.x, node.lo, node.hi))
			continue;

		if (node.count == 0)
		{
			stack[size++] = index + 1;
			stack[size++] = node.first;
			continue;
		}

		for (unsigned int triangle = node.first; triangle < node.first + node.count; triangle++)
			if (CrossesTriangle(origin, step, &mesh.corners[static_cast<size_t>(triangle) * 3]))
				return true;
	}

	return false;
}

bool AudioPathfinder::IsVisible(const XMFLOAT3& first, const XMFLOAT3& second) const
{
	const float step[3] = { second.x - first.x, second.y - first.y, second.z - first.z };

	for (const Mesh& mesh : m_meshes)
		if (mesh.isUsed && CrossesBox(&first.x, step, mesh.lo, mesh.hi) && IsBlocked(mesh, first, second))
			return false;

	return true;
}

// points are fixed in the world, a little off round numbers, where walls often are
XMFLOAT3 AudioPathfinder::GetPoint(int x, int y, int z) const
{
	return
	{
		static_cast<float>(x) * m_options.spacing + 0.087f,
		static_cast<float>(y) * m_options.layerSpacing + 0.75f,
		static_cast<float>(z) * m_options.spacing + 0.141f
	};
}

bool AudioPathfinder::IsEdgeVisible(int x, int y, int z, unsigned int direction)
{
	Cell& cell = m_cells[(static_cast<size_t>(Wrap(y, m_height)) * m_width + Wrap(x, m_width)) * m_width + Wrap(z, m_width)];

	if (!cell.isUsed || cell.x != x || cell.y != y || cell.z != z)
		cell = { x, y, z, true, 0, 0 };

	const uint32_t bit = 1u << direction;

	if ((cell.tested & bit) == 0)
	{
		cell.tested |= bit;

		if (IsVisible(GetPoint(x, y, z), GetPoint(x + edges[direction][0], y + edges[direction][1], z + edges[direction][2])))
			cell.visible |= bit;
		else
			cell.visible &= ~bit;
	}

	return (cell.visible & bit) != 0;
}

void AudioPathfinder::ForgetEdges(const XMFLOAT3& lo, const XMFLOAT3& hi)
{
	m_isGeometryChanged = true;

	const float reach = 3.0f * std::max(m_options.spacing, m_options.layerSpacing);

	for (Cell& cell : m_cells)
	{
		if (!cell.isUsed || cell.tested == 0)
			continue;

		const XMFLOAT3 from = GetPoint(cell.x, cell.y, cell.z);

		if (from.x < lo.x - reach || from.x > hi.x + reach || from.y < lo.y - reach || from.y > hi.y + reach || from.z < lo.z - reach || from.z > hi.z + reach)
			continue;

		for (unsigned int direction = 0; direction < edgeCount; direction++)
		{
			if ((cell.tested & (1u << direction)) == 0)
				continue;

			const XMFLOAT3 to = GetPoint(cell.x + edges[direction][0], cell.y + edges[direction][1], cell.z + edges[direction][2]);
			const float step[3] = { to.x - from.x, to.y - from.y, to.z - from.z };

			if (CrossesBox(&from.x, step, lo, hi))
				cell.tested &= ~(1u << direction);
		}
	}
}

void AudioPathfinder::Offer(int point, float distance, float heading, int previous)
{
	Reached& reached = m_next.points[point];
	int way = 0;

	if (reached.distance[0] >= unreached || HeadingDifference(heading, reached.heading[0]) < differentHeading)
	{
		if (distance >= reached.distance[0])
			return;
	}
	else if (distance < reached.distance[0])
	{
		// the former best one is kept as the other way
		reached.distance[1] = reached.distance[0];
		reached.heading[1] = reached.heading[0];
		reached.previous[1] = reached.previous[0];
		m_queue.emplace_back(reached.distance[1], point * 2 + 1);
		std::push_heap(m_queue.begin(), m_queue.end(), std::greater<>());
	}
	else
	{
		if (distance >= reached.distance[1])
			return;

		way = 1;
	}

	reached.distance[way] = distance;
	reached.heading[way] = heading;
	reached.previous[way] = previous;

	m_queue.emplace_back(distance, point * 2 + way);
	std::push_heap(m_queue.begin(), m_queue.end(), std::greater<>());
}

void AudioPathfinder::StartSearch(const XMFLOAT3& listener)
{
	m_next.x = FloorDivide(listener.x, m_options.spacing) - m_options.halfWidth;
	m_next.y = static_cast<int>(std::lround((listener.y - 0.75f) / m_options.layerSpacing)) - m_options.layersBelow;
	m_next.z = FloorDivide(listener.z, m_options.spacing) - m_options.halfWidth;
	m_next.listener = listener;
	m_next.isValid = false;

	std::fill(m_next.points.begin(), m_next.points.end(), Reached{ { unreached, unreached }, { 0.0f, 0.0f }, { -1, -1 } });
	m_queue.clear();
	m_isSearching = true;
	m_isGeometryChanged = false;

	// first steps, to every point near the listener which it sees
	const float reach = connectReach * m_options.spacing;

	for (int y = 0; y < m_height; y++)
		for (int x = 0; x < m_width; x++)
			for (int z = 0; z < m_width; z++)
			{
				const XMFLOAT3 point = GetPoint(m_next.x + x, m_next.y + y, m_next.z + z);
				const float distance = Distance(point, listener);

				if (distance < reach && IsVisible(listener, point))
					Offer((y * m_width + x) * m_width + z, distance, std::atan2(point.x - listener.x, point.z - listener.z), -1);
			}
}

bool AudioPathfinder::ContinueSearch(unsigned int budget)
{
	while (!m_queue.empty())
	{
		if (budget == 0)
			return false;

		std::pop_heap(m_queue.begin(), m_queue.end(), std::greater<>());
		const auto [distance, entry] = m_queue.back();
		m_queue.pop_back();

		const int point = entry / 2;
		const int way = entry % 2;

		// a shorter one came after this was queued
		if (distance > m_next.points[point].distance[way])
			continue;

		budget--;

		const float heading = m_next.points[point].heading[way];
		const int z = point % m_width;
		const int x = (point / m_width) % m_width;
		const int y = point / (m_width * m_width);

		for (unsigned int direction = 0; direction < edgeCount * 2; direction++)
		{
			const int sign = direction < edgeCount ? 1 : -1;
			const unsigned int edge = direction % edgeCount;

			const int otherX = x + sign * edges[edge][0];
			const int otherY = y + sign * edges[edge][1];
			const int otherZ = z + sign * edges[edge][2];

			if (otherX < 0 || otherX >= m_width || otherY < 0 || otherY >= m_height || otherZ < 0 || otherZ >= m_width)
				continue;

			const int other = (otherY * m_width + otherX) * m_width + otherZ;
			const float length = m_options.spacing * std::sqrt(static_cast<float>(edges[edge][0] * edges[edge][0] + edges[edge][2] * edges[edge][2]));
			const float vertical = m_options.layerSpacing * static_cast<float>(edges[edge][1]);
			const float total = distance + std::sqrt(length * length + vertical * vertical);

			// nothing to gain, so the edge is not tested
			const Reached& reached = m_next.points[other];

			if (total >= reached.distance[1] || (total >= reached.distance[0] && HeadingDifference(heading, reached.heading[0]) < differentHeading))
				continue;

			const bool isVisible = sign > 0
				? IsEdgeVisible(m_next.x + x, m_next.y + y, m_next.z + z, edge)
				: IsEdgeVisible(m_next.x + otherX, m_next.y + otherY, m_next.z + otherZ, edge);

			if (isVisible)
				Offer(other, total, heading, point);
		}
	}

	return true;
}

void AudioPathfinder::Update(const XMFLOAT3& listener)
{
	const float moved = Distance(listener, m_done.listener);

	// nothing to use yet, or the listener is somewhere else
	const bool isNeededNow = !m_done.isValid || moved > jumpDistance;

	if (isNeededNow || (!m_isSearching && (m_isGeometryChanged || moved > searchAgainDistance)))
		StartSearch(listener);

	if (m_isSearching && ContinueSearch(isNeededNow ? std::numeric_limits<unsigned int>::max() : m_options.searchBudget))
	{
		m_next.isValid = true;
		std::swap(m_done, m_next);
		m_isSearching = false;
	}
}

bool AudioPathfinder::Tighten(std::vector<XMFLOAT3>& way) const
{
	// from each corner straight to the furthest point which can be reached that way
	size_t at = 0;
	size_t size = 1;

	while (at + 1 < way.size())
	{
		size_t next = at + 1;

		// the grid may be older than the geometry
		if (!IsVisible(way[at], way[next]))
			return false;

		while (next + 1 < way.size() && IsVisible(way[at], way[next + 1]))
			next++;

		way[size++] = way[next];
		at = next;
	}

	way.resize(size);

	for (int pass = 0; pass < tighteningPasses; pass++)
		for (size_t i = 1; i + 1 < way.size(); i++)
		{
			const XMVECTOR before = Load(way[i - 1]);
			const XMVECTOR line = Load(way[i + 1]) - before;
			const XMVECTOR corner = Load(way[i]);
			const float length = XMVectorGetX(XMVector3LengthSq(line));
			const float along = length > 0.0f ? std::clamp(XMVectorGetX(XMVector3Dot(corner - before, line)) / length, 0.0f, 1.0f) : 0.0f;
			const XMVECTOR target = before + line * along;

			float low = 0.0f;
			float high = 1.0f;

			for (int step = 0; step < tighteningSteps; step++)
			{
				const float middle = 0.5f * (low + high);
				const XMFLOAT3 point = Store(XMVectorLerp(corner, target, middle));

				if (IsVisible(way[i - 1], point) && IsVisible(point, way[i + 1]))
					low = middle;
				else
					high = middle;
			}

			way[i] = Store(XMVectorLerp(corner, target, low));
		}

	return true;
}

AudioPathResult AudioPathfinder::Find(const XMFLOAT3& listener, const XMFLOAT3& source, AudioPathDebug* pDebug) const
{
	AudioPathResult result;

	if (pDebug != nullptr)
	{
		pDebug->waypoints[0].clear();
		pDebug->waypoints[1].clear();
	}

	if (!m_done.isValid)
		return result;

	if (IsVisible(listener, source))
	{
		result.count = 1;
		result.ways[0] = { Store(XMVector3Normalize(Load(source) - Load(listener))), Distance(source, listener), 0.0f };

		if (pDebug != nullptr)
			pDebug->waypoints[0] = { listener, source };

		return result;
	}

	struct End
	{
		float total;
		int point;
		int way;
	};

	std::vector<End> ends;
	const float reach = connectReach * m_options.spacing;

	{
		const int firstX = std::max(FloorDivide(source.x - reach, m_options.spacing) - m_done.x, 0);
		const int lastX = std::min(FloorDivide(source.x + reach, m_options.spacing) - m_done.x + 1, m_width - 1);
		const int firstZ = std::max(FloorDivide(source.z - reach, m_options.spacing) - m_done.z, 0);
		const int lastZ = std::min(FloorDivide(source.z + reach, m_options.spacing) - m_done.z + 1, m_width - 1);

		for (int y = 0; y < m_height; y++)
			for (int x = firstX; x <= lastX; x++)
				for (int z = firstZ; z <= lastZ; z++)
				{
					const int point = (y * m_width + x) * m_width + z;
					const Reached& reached = m_done.points[point];

					if (reached.distance[0] >= unreached)
						continue;

					const float distance = Distance(GetPoint(m_done.x + x, m_done.y + y, m_done.z + z), source);

					if (distance >= reach)
						continue;

					for (int way = 0; way < 2; way++)
						if (reached.distance[way] < unreached)
							ends.push_back({ reached.distance[way] + distance, point, way });
				}
	}

	std::sort(ends.begin(), ends.end(), [](const End& first, const End& second) { return first.total < second.total; });

	const auto position = [this](int point)
		{
			return GetPoint(m_done.x + (point / m_width) % m_width, m_done.y + point / (m_width * m_width), m_done.z + point % m_width);
		};

	struct Candidate
	{
		AudioPathWay way;
		std::vector<XMFLOAT3> waypoints;
	};

	// the shortest candidate of each first direction is pulled tight
	std::vector<float> headings;
	std::vector<Candidate> ways;
	std::vector<XMFLOAT3> line;

	for (const End& end : ends)
	{
		const float heading = m_done.points[end.point].heading[end.way];

		if (std::any_of(headings.begin(), headings.end(), [heading](float other) { return HeadingDifference(heading, other) < differentHeading; }))
			continue;

		if (!IsVisible(position(end.point), source))
			continue;

		line.clear();
		line.push_back(source);

		int point = end.point;
		float distance = m_done.points[point].distance[end.way];
		int previous = m_done.points[point].previous[end.way];

		while (line.size() < 256)
		{
			line.push_back(position(point));

			if (previous < 0)
				break;

			// the way of the step before which goes in the same first direction
			const Reached& reached = m_done.points[previous];
			const int way = reached.distance[1] < distance
				&& (reached.distance[0] >= distance || HeadingDifference(heading, reached.heading[1]) < HeadingDifference(heading, reached.heading[0])) ? 1 : 0;

			if (reached.distance[way] >= distance)
				break;

			point = previous;
			distance = reached.distance[way];
			previous = reached.previous[way];
		}

		// the search may have been made a little way from here
		line.push_back(m_done.listener);
		line.push_back(listener);
		std::reverse(line.begin(), line.end());

		if (!Tighten(line))
			continue;

		AudioPathWay found;
		found.direction = Store(XMVector3Normalize(Load(line[1]) - Load(line[0])));

		for (size_t i = 1; i < line.size(); i++)
			found.length += Distance(line[i], line[i - 1]);

		for (size_t i = 1; i + 1 < line.size(); i++)
			found.bend += Angle(Load(line[i]) - Load(line[i - 1]), Load(line[i + 1]) - Load(line[i]));

		headings.push_back(heading);

		if (pDebug != nullptr)
			ways.push_back({ found, line });
		else
			ways.push_back({ found, {} });

		if (ways.size() == 4)
			break;
	}

	const auto level = [](const Candidate& candidate) { return AudioPathLoss::GetGain(candidate.way.bend, 1) / std::max(candidate.way.length, 1.0f); };

	std::stable_sort(ways.begin(), ways.end(), [&level](const Candidate& first, const Candidate& second) { return level(first) > level(second); });

	for (Candidate& candidate : ways)
	{
		if (result.count == 1 && Angle(Load(candidate.way.direction), Load(result.ways[0].direction)) < differentArrival)
			continue;

		const unsigned int index = result.count++;
		result.ways[index] = candidate.way;

		if (pDebug != nullptr)
			pDebug->waypoints[index] = std::move(candidate.waypoints);

		if (result.count == 2)
			break;
	}

	return result;
}
