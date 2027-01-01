#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Audio/AudioGeometry.h"
#include "Graphics/Core/OcclusionPrimitives.h" // BoundingBox, plain math

#include <span>

class PhysicsShape;

// a vertex of a mesh made in code. Saved in scene files as bytes, so the fields stay
struct MeshVertex
{
	DirectX::XMFLOAT3 position = {};
	DirectX::XMFLOAT2 textureCoords = {};
	DirectX::XMFLOAT3 normal = {}; // zero: computed from the triangles
	DirectX::XMFLOAT3 tangent = {}; // direction in which u grows, zero: computed
	DirectX::XMFLOAT3 bitangent = {}; // direction in which v grows, zero: computed
};

static_assert(sizeof(MeshVertex) == 14 * sizeof(float));

// what a MeshGeometry is made from
struct MeshGeometryDescription
{
	std::vector<MeshVertex> vertices;
	std::vector<std::uint32_t> indices; // triangles, whose front side is the one from which they are clockwise
	std::vector<DirectX::XMFLOAT4> colors; // empty, or one for each vertex
};

// vertices and triangles made in code, without any GPU types. Immutable, so that any number of entities can share one object:
// they share the GPU buffers and are instanced, and a scene file holds it once
class MeshGeometry
{
public:
	static constexpr size_t maxVertexCount = size_t(1) << 24;
	static constexpr size_t maxIndexCount = size_t(1) << 26;

public:
	// fills missing normals and tangents. Throws with the reason for a description which can't be used
	static std::shared_ptr<const MeshGeometry> Create(MeshGeometryDescription description);

	// why a description can't be used, empty if it can
	static std::string FindProblem(const MeshGeometryDescription& description);

	// normals which are zero get the average of their triangles, weighted by area. Vertices which share a position
	// but not an index stay apart, so that edges can be hard. Throws like Create
	static void ComputeMissingNormals(MeshGeometryDescription& description);

	// tangents and bitangents which are zero follow the texture coordinates. Needs the normals. Throws like Create
	static void ComputeMissingTangents(MeshGeometryDescription& description);

	MeshGeometry(const MeshGeometry&) = delete;
	MeshGeometry& operator=(const MeshGeometry&) = delete;

public:
	const std::vector<MeshVertex>& GetVertices() const;
	const std::vector<std::uint32_t>& GetIndices() const;
	const std::vector<DirectX::XMFLOAT4>& GetColors() const;
	bool HasColors() const;
	const BoundingBox& GetBoundingBox() const;

	// name of its GPU buffers, no other object ever has it
	const std::string& GetBufferName() const;

public:
	// a new shape at each call: keep it and give it to all bodies. A convex hull for moving bodies,
	// otherwise the triangles, which only static and kinematic bodies can have
	std::shared_ptr<const PhysicsShape> GetPhysicsShape(bool isConvex) const;

	// triangles for Scene::AddAudioGeometry
	AudioMeshDescription GetAudioMesh(const AudioMaterial& material) const;

private:
	explicit MeshGeometry(MeshGeometryDescription&& description);

private:
	std::vector<MeshVertex> m_vertices;
	std::vector<std::uint32_t> m_indices;
	std::vector<DirectX::XMFLOAT4> m_colors;
	BoundingBox m_boundingBox;
	std::string m_bufferName;
};
