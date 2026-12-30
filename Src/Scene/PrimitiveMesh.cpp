#include "PrimitiveMesh.h"

#include "Includes/BindablesInclude.h"

#include "Graphics/Data/DynamicVertex.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Physics/PhysicsShape.h"

#include "Scene/RenderTechnique.h"

#include "Macros/ErrorMacros.h"

namespace
{
	constexpr unsigned int segmentCount = 32; // around the Y axis
	constexpr unsigned int hemisphereRingCount = 8;

	struct Vertex
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT2 textureCoords;
		DirectX::XMFLOAT3 normal;
		DirectX::XMFLOAT3 tangent; // direction in which u grows
		DirectX::XMFLOAT3 bitangent; // direction in which v grows
	};

	struct MeshData
	{
		std::vector<Vertex> vertices;
		std::vector<unsigned int> indices;
	};

	unsigned int AddVertex(MeshData& mesh, DirectX::XMVECTOR position, DirectX::XMFLOAT2 textureCoords, DirectX::XMVECTOR normal, DirectX::XMVECTOR tangent)
	{
		Vertex vertex = {};
		vertex.textureCoords = textureCoords;

		DirectX::XMStoreFloat3(&vertex.position, position);
		DirectX::XMStoreFloat3(&vertex.normal, normal);
		DirectX::XMStoreFloat3(&vertex.tangent, tangent);
		DirectX::XMStoreFloat3(&vertex.bitangent, DirectX::XMVector3Cross(normal, tangent));

		mesh.vertices.push_back(vertex);

		return static_cast<unsigned int>(mesh.vertices.size() - 1);
	}

	// orders indices so that the front side, which is clockwise, faces the same way as vertex normals
	void AddTriangle(MeshData& mesh, unsigned int a, unsigned int b, unsigned int c)
	{
		const DirectX::XMVECTOR positionA = DirectX::XMLoadFloat3(&mesh.vertices[a].position);

		const DirectX::XMVECTOR faceNormal = DirectX::XMVector3Cross(
			DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&mesh.vertices[b].position), positionA),
			DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&mesh.vertices[c].position), positionA));

		// triangles of zero area appear at poles
		if (DirectX::XMVectorGetX(DirectX::XMVector3Length(faceNormal)) < 0.000001f)
			return;

		DirectX::XMVECTOR normal = DirectX::XMLoadFloat3(&mesh.vertices[a].normal);
		normal = DirectX::XMVectorAdd(normal, DirectX::XMLoadFloat3(&mesh.vertices[b].normal));
		normal = DirectX::XMVectorAdd(normal, DirectX::XMLoadFloat3(&mesh.vertices[c].normal));

		if (DirectX::XMVectorGetX(DirectX::XMVector3Dot(faceNormal, normal)) < 0.0f)
			std::swap(b, c);

		mesh.indices.insert(mesh.indices.end(), { a, b, c });
	}

	// rectangle seen from the side of its normal, with up pointing to the top of the texture
	void AddRectangle(MeshData& mesh, DirectX::XMVECTOR center, DirectX::XMVECTOR normal, DirectX::XMVECTOR up, float halfWidth, float halfHeight)
	{
		const DirectX::XMVECTOR right = DirectX::XMVector3Cross(normal, up);

		const DirectX::XMVECTOR toRight = DirectX::XMVectorScale(right, halfWidth);
		const DirectX::XMVECTOR toTop = DirectX::XMVectorScale(up, halfHeight);
		const DirectX::XMVECTOR top = DirectX::XMVectorAdd(center, toTop);
		const DirectX::XMVECTOR bottom = DirectX::XMVectorSubtract(center, toTop);

		const unsigned int topLeft = AddVertex(mesh, DirectX::XMVectorSubtract(top, toRight), { 0.0f, 0.0f }, normal, right);
		const unsigned int topRight = AddVertex(mesh, DirectX::XMVectorAdd(top, toRight), { 1.0f, 0.0f }, normal, right);
		const unsigned int bottomRight = AddVertex(mesh, DirectX::XMVectorAdd(bottom, toRight), { 1.0f, 1.0f }, normal, right);
		const unsigned int bottomLeft = AddVertex(mesh, DirectX::XMVectorSubtract(bottom, toRight), { 0.0f, 1.0f }, normal, right);

		AddTriangle(mesh, topLeft, topRight, bottomRight);
		AddTriangle(mesh, topLeft, bottomRight, bottomLeft);
	}

	void BuildBox(MeshData& mesh, const DirectX::XMFLOAT3& halfExtents)
	{
		struct Face
		{
			DirectX::XMFLOAT3 normal;
			DirectX::XMFLOAT3 up;
		};

		static constexpr Face faces[6] =
		{
			{ { 0.0f, 0.0f, -1.0f }, { 0.0f, 1.0f, 0.0f } },
			{ { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f } },
			{ { -1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } },
			{ { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } },
			{ { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
			{ { 0.0f, -1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f } }
		};

		const DirectX::XMVECTOR extents = DirectX::XMLoadFloat3(&halfExtents);

		for (const Face& face : faces)
		{
			const DirectX::XMVECTOR normal = DirectX::XMLoadFloat3(&face.normal);
			const DirectX::XMVECTOR up = DirectX::XMLoadFloat3(&face.up);
			const DirectX::XMVECTOR right = DirectX::XMVector3Cross(normal, up);

			// half extent measured along given axis
			const auto extentAlong = [&](DirectX::XMVECTOR axis) { return DirectX::XMVectorGetX(DirectX::XMVector3Dot(DirectX::XMVectorAbs(axis), extents)); };

			AddRectangle(mesh, DirectX::XMVectorScale(normal, extentAlong(normal)), normal, up, extentAlong(right), extentAlong(up));
		}
	}

	void BuildPyramid(MeshData& mesh, const DirectX::XMFLOAT3& halfExtents)
	{
		const DirectX::XMVECTOR extents = DirectX::XMLoadFloat3(&halfExtents);
		const DirectX::XMVECTOR up = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
		const DirectX::XMVECTOR apex = DirectX::XMVectorSet(0.0f, halfExtents.y, 0.0f, 0.0f);
		const DirectX::XMVECTOR baseCenter = DirectX::XMVectorNegate(apex);

		static constexpr DirectX::XMFLOAT3 sides[4] = { { 0.0f, 0.0f, -1.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { -1.0f, 0.0f, 0.0f } };

		for (const DirectX::XMFLOAT3& side : sides)
		{
			const DirectX::XMVECTOR direction = DirectX::XMLoadFloat3(&side);
			const DirectX::XMVECTOR right = DirectX::XMVector3Cross(direction, up);

			const float depth = DirectX::XMVectorGetX(DirectX::XMVector3Dot(DirectX::XMVectorAbs(direction), extents));
			const float width = DirectX::XMVectorGetX(DirectX::XMVector3Dot(DirectX::XMVectorAbs(right), extents));

			const DirectX::XMVECTOR normal = DirectX::XMVector3Normalize(DirectX::XMVectorAdd(DirectX::XMVectorScale(direction, 2.0f * halfExtents.y), DirectX::XMVectorScale(up, depth)));

			const DirectX::XMVECTOR edgeCenter = DirectX::XMVectorAdd(baseCenter, DirectX::XMVectorScale(direction, depth));
			const DirectX::XMVECTOR toRight = DirectX::XMVectorScale(right, width);

			const unsigned int top = AddVertex(mesh, apex, { 0.5f, 0.0f }, normal, right);
			const unsigned int bottomRight = AddVertex(mesh, DirectX::XMVectorAdd(edgeCenter, toRight), { 1.0f, 1.0f }, normal, right);
			const unsigned int bottomLeft = AddVertex(mesh, DirectX::XMVectorSubtract(edgeCenter, toRight), { 0.0f, 1.0f }, normal, right);

			AddTriangle(mesh, top, bottomRight, bottomLeft);
		}

		AddRectangle(mesh, baseCenter, DirectX::XMVectorNegate(up), DirectX::XMVectorSet(0.0f, 0.0f, -1.0f, 0.0f), halfExtents.x, halfExtents.z);
	}

	// sphere cut in half at its equator, halves moved apart by halfSegment in both directions
	void BuildCapsule(MeshData& mesh, float radius, float halfSegment)
	{
		constexpr unsigned int ringCount = 2 * (hemisphereRingCount + 1);
		const float totalLength = DirectX::XM_PI * radius + 2.0f * halfSegment;

		for (unsigned int ring = 0; ring < ringCount; ring++)
		{
			const bool isUpper = ring <= hemisphereRingCount;
			const unsigned int latitude = isUpper ? ring : ring - 1;

			const float theta = DirectX::XM_PIDIV2 * float(latitude) / float(hemisphereRingCount);
			const float offset = isUpper ? halfSegment : -halfSegment;
			const float v = (theta * radius + (isUpper ? 0.0f : 2.0f * halfSegment)) / totalLength;

			for (unsigned int segment = 0; segment <= segmentCount; segment++)
			{
				// seam is at the back, u grows to the right
				const float phi = DirectX::XM_2PI * float(segment) / float(segmentCount) - DirectX::XM_PI;

				const DirectX::XMVECTOR normal = DirectX::XMVectorSet(std::sin(theta) * std::sin(phi), std::cos(theta), -std::sin(theta) * std::cos(phi), 0.0f);
				const DirectX::XMVECTOR tangent = DirectX::XMVectorSet(std::cos(phi), 0.0f, std::sin(phi), 0.0f);
				const DirectX::XMVECTOR position = DirectX::XMVectorAdd(DirectX::XMVectorScale(normal, radius), DirectX::XMVectorSet(0.0f, offset, 0.0f, 0.0f));

				AddVertex(mesh, position, { float(segment) / float(segmentCount), v }, normal, tangent);
			}
		}

		for (unsigned int ring = 0; ring + 1 < ringCount; ring++)
			for (unsigned int segment = 0; segment < segmentCount; segment++)
			{
				const unsigned int topLeft = ring * (segmentCount + 1) + segment;
				const unsigned int bottomLeft = topLeft + segmentCount + 1;

				AddTriangle(mesh, topLeft, topLeft + 1, bottomLeft + 1);
				AddTriangle(mesh, topLeft, bottomLeft + 1, bottomLeft);
			}
	}

	float GetCapsuleHalfSegment(const PrimitiveDescription& description)
	{
		return std::max(description.height * 0.5f - description.radius, 0.0f);
	}

	MeshData BuildMesh(const PrimitiveDescription& description)
	{
		MeshData mesh;

		switch (description.type)
		{
			case PrimitiveType::Box:
				BuildBox(mesh, description.halfExtents);
				break;

			case PrimitiveType::Sphere:
				BuildCapsule(mesh, description.radius, 0.0f);
				break;

			case PrimitiveType::Capsule:
				BuildCapsule(mesh, description.radius, GetCapsuleHalfSegment(description));
				break;

			case PrimitiveType::Pyramid:
				BuildPyramid(mesh, description.halfExtents);
				break;

			case PrimitiveType::Plane:
				AddRectangle(mesh, DirectX::XMVectorZero(), DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f), DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), description.halfExtents.x, description.halfExtents.z);
				break;

			default:
				THROW_INTERNAL_ERROR("Unknown primitive type");
		}

		return mesh;
	}

	// vertex and index buffers are cached by this name, so it has to describe the whole mesh
	std::string GetMeshName(const PrimitiveDescription& description)
	{
		std::string name = "Primitive#";
		name += std::to_string(static_cast<int>(description.type));

		for (float value : { description.halfExtents.x, description.halfExtents.y, description.halfExtents.z, description.radius, description.height })
			name += '@' + std::to_string(value);

		name += '@' + std::to_string(segmentCount) + '@' + std::to_string(hemisphereRingCount);

		return name;
	}

	// not built from the position buffer, since DynamicVertex counts one vertex less than was pushed
	BoundingBox GetBoundingBox(const MeshData& mesh)
	{
		BoundingBox boundingBox;

		for (const Vertex& vertex : mesh.vertices)
			boundingBox.Add(BoundingBox(vertex.position, vertex.position));

		return boundingBox;
	}
}

Mesh PrimitiveMesh::Build(Graphics& graphics, Entity entity, const PrimitiveDescription& description)
{
	const MeshData meshData = BuildMesh(description);
	const std::string meshName = GetMeshName(description);

	// passed explicitly, since DynamicVertex::GetNumVertices returns one less than was pushed
	const unsigned int numVertices = static_cast<unsigned int>(meshData.vertices.size());

	Mesh mesh;

	RenderTechnique technique(RenderJob::JobType::GBuffer);
	RenderGraphicsGeometryStep step(entity);
	{
		// attribute buffer, elements in the same order as in models
		{
			DynamicVertex::DynamicVertexLayout vertexLayout;
			vertexLayout.AddElement<DynamicVertex::ElementType::Position>();
			vertexLayout.AddElement<DynamicVertex::ElementType::TextureCoords>();
			vertexLayout.AddElement<DynamicVertex::ElementType::Normal>();
			vertexLayout.AddElement<DynamicVertex::ElementType::Tangent>();
			vertexLayout.AddElement<DynamicVertex::ElementType::Bitangent>();

			DynamicVertex::DynamicVertex vertexBuffer(vertexLayout, meshData.vertices.size());

			for (const Vertex& vertex : meshData.vertices)
			{
				vertexBuffer.EmplaceBack();

				vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Position>() = vertex.position;
				vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::TextureCoords>() = vertex.textureCoords;
				vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Normal>() = vertex.normal;
				vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Tangent>() = vertex.tangent;
				vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Bitangent>() = vertex.bitangent;
			}

			step.SetAttributeBufferEntry(VertexBufferEntry::GetResource(graphics, meshName + "#AttributeBuffer", vertexBuffer.GetData(), vertexBuffer.GetLayout(), numVertices));
			step.AddBindable(InputLayout::GetResource(graphics, vertexLayout));
		}

		// position only buffer, used by depth technique
		{
			DynamicVertex::DynamicVertexLayout positionOnlyVertexLayout;
			positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::Position>();

			DynamicVertex::DynamicVertex positionOnlyVertexBuffer(positionOnlyVertexLayout, meshData.vertices.size());

			for (const Vertex& vertex : meshData.vertices)
			{
				positionOnlyVertexBuffer.EmplaceBack();
				positionOnlyVertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Position>() = vertex.position;
			}

			step.SetPositionBufferEntry(VertexBufferEntry::GetResource(graphics, meshName + "#PositionBuffer", positionOnlyVertexBuffer.GetData(), positionOnlyVertexBuffer.GetLayout(), numVertices));
		}

		std::vector<unsigned int> indices = meshData.indices;
		step.SetIndexBufferEntry(IndexBufferEntry::GetResource(graphics, meshName + "#IndexBuffer", std::move(indices)));

		step.SetBoundingBox(GetBoundingBox(meshData));
		step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	}
	technique.AddStep(std::move(step));
	mesh.AddTechnique(std::move(technique));

	return mesh;
}

AudioMeshDescription PrimitiveMesh::GetAudioMesh(const PrimitiveDescription& description, const AudioMaterial& material)
{
	MeshData meshData = BuildMesh(description);

	AudioMeshDescription audioMesh;
	audioMesh.material = material;
	audioMesh.indices = std::move(meshData.indices);
	audioMesh.vertices.reserve(meshData.vertices.size());

	for (const Vertex& vertex : meshData.vertices)
		audioMesh.vertices.push_back(vertex.position);

	return audioMesh;
}

std::shared_ptr<const PhysicsShape> PrimitiveMesh::GetPhysicsShape(const PrimitiveDescription& description)
{
	switch (description.type)
	{
		case PrimitiveType::Box:
			return std::make_shared<PhysicsBoxShape>(description.halfExtents);

		case PrimitiveType::Sphere:
			return std::make_shared<PhysicsSphereShape>(description.radius);

		case PrimitiveType::Capsule:
			return std::make_shared<PhysicsCapsuleShape>(description.radius, description.height);

		case PrimitiveType::Pyramid:
			return std::make_shared<PhysicsPyramidShape>(description.halfExtents);

		case PrimitiveType::Plane:
			THROW_INTERNAL_ERROR("A plane has no collision shape, use a thin box instead");

		default:
			THROW_INTERNAL_ERROR("This primitive has no collision shape");
	}
}
