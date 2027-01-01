#include "GeneratedMesh.h"

#include "Includes/BindablesInclude.h"

#include "Graphics/Core/ResourceList.h"
#include "Graphics/Data/DynamicVertex.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Scene/RenderTechnique.h"

#include "Macros/ErrorMacros.h"

#include <cstring>

Mesh GeneratedMesh::Build(Graphics& graphics, Entity entity, const MeshGeometry& geometry)
{
	return BuildFromVertices(graphics, entity, geometry.GetBufferName(), geometry.GetVertices(), geometry.GetColors(), geometry.GetIndices(), geometry.GetBoundingBox());
}

Mesh GeneratedMesh::BuildFromVertices(Graphics& graphics, Entity entity, const std::string& name, std::span<const MeshVertex> vertices,
	std::span<const DirectX::XMFLOAT4> colors, std::span<const std::uint32_t> indices, const BoundingBox& boundingBox)
{
	THROW_INTERNAL_ERROR_IF("A mesh has colors for only some of its vertices", !colors.empty() && colors.size() != vertices.size());

	const unsigned int vertexCount = static_cast<unsigned int>(vertices.size());

	Mesh mesh;

	RenderTechnique technique(RenderJob::JobType::GBuffer);
	RenderGraphicsGeometryStep step(entity);
	{
		// attribute buffer, elements in the same order as in models, colors last
		{
			DynamicVertex::DynamicVertexLayout vertexLayout;
			vertexLayout.AddElement<DynamicVertex::ElementType::Position>();
			vertexLayout.AddElement<DynamicVertex::ElementType::TextureCoords>();
			vertexLayout.AddElement<DynamicVertex::ElementType::Normal>();
			vertexLayout.AddElement<DynamicVertex::ElementType::Tangent>();
			vertexLayout.AddElement<DynamicVertex::ElementType::Bitangent>();

			if (!colors.empty())
				vertexLayout.AddElement<DynamicVertex::ElementType::Color4>();

			const std::string bufferName = name + "#AttributeBuffer";
			std::shared_ptr<VertexBufferEntry> entry = ResourceList::FindResourceByID<VertexBufferEntry>(bufferName);

			if (!entry)
			{
				// without colors the vertices have the layout of the buffer already
				void* data = const_cast<MeshVertex*>(vertices.data()); // only read
				std::vector<std::byte> interleaved;

				if (!colors.empty())
				{
					constexpr size_t stride = sizeof(MeshVertex) + sizeof(DirectX::XMFLOAT4);
					interleaved.resize(vertices.size() * stride);

					for (size_t i = 0; i < vertices.size(); i++)
					{
						std::memcpy(interleaved.data() + i * stride, &vertices[i], sizeof(MeshVertex));
						std::memcpy(interleaved.data() + i * stride + sizeof(MeshVertex), &colors[i], sizeof(DirectX::XMFLOAT4));
					}

					data = interleaved.data();
				}

				entry = VertexBufferEntry::GetResource(graphics, bufferName, data, vertexLayout, vertexCount);
			}

			step.SetAttributeBufferEntry(std::move(entry));
			step.AddBindable(InputLayout::GetResource(graphics, vertexLayout));
		}

		// position only buffer, used by depth technique
		{
			DynamicVertex::DynamicVertexLayout positionOnlyVertexLayout;
			positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::Position>();

			const std::string bufferName = name + "#PositionBuffer";
			std::shared_ptr<VertexBufferEntry> entry = ResourceList::FindResourceByID<VertexBufferEntry>(bufferName);

			if (!entry)
			{
				std::vector<DirectX::XMFLOAT3> positions;
				positions.reserve(vertices.size());

				for (const MeshVertex& vertex : vertices)
					positions.push_back(vertex.position);

				entry = VertexBufferEntry::GetResource(graphics, bufferName, positions.data(), positionOnlyVertexLayout, vertexCount);
			}

			step.SetPositionBufferEntry(std::move(entry));
		}

		{
			const std::string bufferName = name + "#IndexBuffer";
			std::shared_ptr<IndexBufferEntry> entry = ResourceList::FindResourceByID<IndexBufferEntry>(bufferName);

			if (!entry)
				entry = IndexBufferEntry::GetResource(graphics, bufferName, std::vector<unsigned int>(indices.begin(), indices.end()));

			step.SetIndexBufferEntry(std::move(entry));
		}

		step.SetBoundingBox(boundingBox);
		step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	}
	technique.AddStep(std::move(step));
	mesh.AddTechnique(std::move(technique));

	return mesh;
}
