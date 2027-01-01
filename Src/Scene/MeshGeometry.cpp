#include "MeshGeometry.h"

#include "Physics/PhysicsShape.h"

#include "Macros/ErrorMacros.h"

#include <atomic>
#include <cmath>
#include <format>

namespace
{
	bool IsFinite(const DirectX::XMFLOAT2& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y);
	}

	bool IsFinite(const DirectX::XMFLOAT3& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	bool IsFinite(const DirectX::XMFLOAT4& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) && std::isfinite(value.w);
	}

	bool IsZero(const DirectX::XMFLOAT3& value)
	{
		return value.x == 0.0f && value.y == 0.0f && value.z == 0.0f;
	}

	void CheckDescription(const MeshGeometryDescription& description)
	{
		const std::string problem = MeshGeometry::FindProblem(description);

		THROW_INTERNAL_ERROR_IF(problem.c_str(), !problem.empty());
	}

	// a unit vector, or the fallback for one without a direction
	DirectX::XMVECTOR NormalizeOr(DirectX::XMVECTOR value, DirectX::XMVECTOR fallback)
	{
		const float length = DirectX::XMVectorGetX(DirectX::XMVector3Length(value));

		return length > 1.0e-20f && std::isfinite(length) ? DirectX::XMVectorScale(value, 1.0f / length) : fallback;
	}
}

std::string MeshGeometry::FindProblem(const MeshGeometryDescription& description)
{
	const size_t vertexCount = description.vertices.size();
	const size_t indexCount = description.indices.size();

	if (vertexCount == 0 || indexCount == 0)
		return "The mesh has no triangles";

	if (vertexCount > maxVertexCount || indexCount > maxIndexCount)
		return "The mesh is too large";

	if (indexCount % 3 != 0)
		return std::format("The mesh has {} indices, which is not a number of triangles", indexCount);

	if (!description.colors.empty() && description.colors.size() != vertexCount)
		return std::format("The mesh has {} colors for {} vertices", description.colors.size(), vertexCount);

	for (const std::uint32_t index : description.indices)
		if (index >= vertexCount)
			return std::format("The mesh uses vertex {}, but it has {} vertices", index, vertexCount);

	for (size_t i = 0; i < vertexCount; i++)
	{
		const MeshVertex& vertex = description.vertices[i];

		if (!IsFinite(vertex.position) || !IsFinite(vertex.textureCoords) || !IsFinite(vertex.normal) || !IsFinite(vertex.tangent) || !IsFinite(vertex.bitangent))
			return std::format("Vertex {} of the mesh has a value which is not finite", i);
	}

	for (size_t i = 0; i < description.colors.size(); i++)
		if (!IsFinite(description.colors[i]))
			return std::format("Color {} of the mesh is not finite", i);

	return {};
}

void MeshGeometry::ComputeMissingNormals(MeshGeometryDescription& description)
{
	CheckDescription(description);

	std::vector<MeshVertex>& vertices = description.vertices;

	if (std::ranges::none_of(vertices, [](const MeshVertex& vertex) { return IsZero(vertex.normal); }))
		return;

	std::vector<DirectX::XMFLOAT3> sums(vertices.size(), { 0.0f, 0.0f, 0.0f });

	for (size_t i = 0; i < description.indices.size(); i += 3)
	{
		const std::uint32_t* corners = &description.indices[i];
		const DirectX::XMVECTOR first = DirectX::XMLoadFloat3(&vertices[corners[0]].position);

		// its length is twice the area of the triangle
		const DirectX::XMVECTOR faceNormal = DirectX::XMVector3Cross(
			DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&vertices[corners[1]].position), first),
			DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&vertices[corners[2]].position), first));

		for (int corner = 0; corner < 3; corner++)
			DirectX::XMStoreFloat3(&sums[corners[corner]], DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&sums[corners[corner]]), faceNormal));
	}

	for (size_t i = 0; i < vertices.size(); i++)
		if (IsZero(vertices[i].normal))
			DirectX::XMStoreFloat3(&vertices[i].normal, NormalizeOr(DirectX::XMLoadFloat3(&sums[i]), DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
}

void MeshGeometry::ComputeMissingTangents(MeshGeometryDescription& description)
{
	CheckDescription(description);

	std::vector<MeshVertex>& vertices = description.vertices;

	if (std::ranges::none_of(vertices, [](const MeshVertex& vertex) { return IsZero(vertex.tangent) || IsZero(vertex.bitangent); }))
		return;

	struct Directions
	{
		DirectX::XMFLOAT3 u = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 v = { 0.0f, 0.0f, 0.0f };
	};

	std::vector<Directions> sums(vertices.size());

	for (size_t i = 0; i < description.indices.size(); i += 3)
	{
		const std::uint32_t* corners = &description.indices[i];
		const MeshVertex& a = vertices[corners[0]];
		const MeshVertex& b = vertices[corners[1]];
		const MeshVertex& c = vertices[corners[2]];

		const float u1 = b.textureCoords.x - a.textureCoords.x;
		const float v1 = b.textureCoords.y - a.textureCoords.y;
		const float u2 = c.textureCoords.x - a.textureCoords.x;
		const float v2 = c.textureCoords.y - a.textureCoords.y;

		const float determinant = u1 * v2 - u2 * v1;

		// the texture has no directions on this triangle
		if (!(std::abs(determinant) > 1.0e-20f))
			continue;

		const DirectX::XMVECTOR first = DirectX::XMLoadFloat3(&a.position);
		const DirectX::XMVECTOR edge1 = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&b.position), first);
		const DirectX::XMVECTOR edge2 = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&c.position), first);

		const DirectX::XMVECTOR alongU = DirectX::XMVectorScale(DirectX::XMVectorSubtract(DirectX::XMVectorScale(edge1, v2), DirectX::XMVectorScale(edge2, v1)), 1.0f / determinant);
		const DirectX::XMVECTOR alongV = DirectX::XMVectorScale(DirectX::XMVectorSubtract(DirectX::XMVectorScale(edge2, u1), DirectX::XMVectorScale(edge1, u2)), 1.0f / determinant);

		for (int corner = 0; corner < 3; corner++)
		{
			Directions& sum = sums[corners[corner]];

			DirectX::XMStoreFloat3(&sum.u, DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&sum.u), alongU));
			DirectX::XMStoreFloat3(&sum.v, DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&sum.v), alongV));
		}
	}

	for (size_t i = 0; i < vertices.size(); i++)
	{
		MeshVertex& vertex = vertices[i];
		const DirectX::XMVECTOR normal = NormalizeOr(DirectX::XMLoadFloat3(&vertex.normal), DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));

		if (IsZero(vertex.tangent))
		{
			const DirectX::XMVECTOR sum = DirectX::XMLoadFloat3(&sums[i].u);

			// any direction of the surface, if the texture gives none
			const DirectX::XMVECTOR axis = std::abs(DirectX::XMVectorGetX(normal)) < 0.9f ? DirectX::XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f) : DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
			const DirectX::XMVECTOR fallback = NormalizeOr(DirectX::XMVectorSubtract(axis, DirectX::XMVectorMultiply(normal, DirectX::XMVector3Dot(normal, axis))), axis);

			DirectX::XMStoreFloat3(&vertex.tangent, NormalizeOr(DirectX::XMVectorSubtract(sum, DirectX::XMVectorMultiply(normal, DirectX::XMVector3Dot(normal, sum))), fallback));
		}

		if (IsZero(vertex.bitangent))
		{
			DirectX::XMVECTOR bitangent = NormalizeOr(DirectX::XMVector3Cross(normal, DirectX::XMLoadFloat3(&vertex.tangent)), DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f));

			// mirrored texture coordinates turn it around
			if (DirectX::XMVectorGetX(DirectX::XMVector3Dot(bitangent, DirectX::XMLoadFloat3(&sums[i].v))) < 0.0f)
				bitangent = DirectX::XMVectorNegate(bitangent);

			DirectX::XMStoreFloat3(&vertex.bitangent, bitangent);
		}
	}
}

std::shared_ptr<const MeshGeometry> MeshGeometry::Create(MeshGeometryDescription description)
{
	// both check the description
	ComputeMissingNormals(description);
	ComputeMissingTangents(description);

	return std::shared_ptr<const MeshGeometry>(new MeshGeometry(std::move(description)));
}

MeshGeometry::MeshGeometry(MeshGeometryDescription&& description)
	:
	m_vertices(std::move(description.vertices)),
	m_indices(std::move(description.indices)),
	m_colors(std::move(description.colors))
{
	// buffers are cached by name, and an old entry can outlive its geometry
	static std::atomic<std::uint64_t> nextId = 0;
	m_bufferName = "Generated#" + std::to_string(nextId++);

	for (const MeshVertex& vertex : m_vertices)
		m_boundingBox.Add(BoundingBox(vertex.position, vertex.position));
}

const std::vector<MeshVertex>& MeshGeometry::GetVertices() const
{
	return m_vertices;
}

const std::vector<std::uint32_t>& MeshGeometry::GetIndices() const
{
	return m_indices;
}

const std::vector<DirectX::XMFLOAT4>& MeshGeometry::GetColors() const
{
	return m_colors;
}

bool MeshGeometry::HasColors() const
{
	return !m_colors.empty();
}

const BoundingBox& MeshGeometry::GetBoundingBox() const
{
	return m_boundingBox;
}

const std::string& MeshGeometry::GetBufferName() const
{
	return m_bufferName;
}

std::shared_ptr<const PhysicsShape> MeshGeometry::GetPhysicsShape(bool isConvex) const
{
	std::vector<DirectX::XMFLOAT3> positions;
	positions.reserve(m_vertices.size());

	for (const MeshVertex& vertex : m_vertices)
		positions.push_back(vertex.position);

	if (isConvex)
		return std::make_shared<PhysicsConvexShape>(positions);

	return std::make_shared<PhysicsMeshShape>(positions, m_indices);
}

AudioMeshDescription MeshGeometry::GetAudioMesh(const AudioMaterial& material) const
{
	AudioMeshDescription audioMesh;
	audioMesh.material = material;
	audioMesh.indices.assign(m_indices.begin(), m_indices.end());
	audioMesh.vertices.reserve(m_vertices.size());

	for (const MeshVertex& vertex : m_vertices)
		audioMesh.vertices.push_back(vertex.position);

	return audioMesh;
}
