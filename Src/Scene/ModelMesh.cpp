#include "ModelMesh.h"

#include "Includes/BindablesInclude.h"

#include "Graphics/Core/OcclusionPrimitives.h"
#include "Graphics/Data/DynamicVertex.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Scene/ModelData.h"
#include "Scene/RenderTechnique.h"

#include "Macros/ErrorMacros.h"

namespace
{
	void SetInfluences(DynamicVertex::DynamicVertex& vertexBuffer, const VertexInfluences& influences)
	{
		vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::BlendIndices>() = influences.indices;
		vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::BlendWeight>() = { influences.weights[0], influences.weights[1], influences.weights[2], influences.weights[3] };
	}

	// without influences the mesh is not skinned. Returns the layout of the position buffer of skinned meshes
	std::shared_ptr<InputLayout> HandleVertexData(Graphics& graphics, RenderGraphicsGeometryStep& step, const MeshData& mesh, float scale,
		std::span<const VertexInfluences> influences, const std::string& geometryKey)
	{
		const bool isSkinned = !influences.empty();

		THROW_INTERNAL_ERROR_IF("Skin needs influences for each vertex", isSkinned && influences.size() != mesh.positions.size());

		const size_t numVertices = mesh.positions.size();

		const bool hasNormals = !mesh.normals.empty();
		const bool hasTextureCoords = !mesh.textureCoords.empty();
		const bool hasTangentsAndBitangent = !mesh.tangents.empty() && !mesh.bitangents.empty();
		const bool hasVertexColors = !mesh.colors.empty();

		THROW_INTERNAL_ERROR_IF("Model didn't have vertex positions", numVertices == 0);

		DynamicVertex::DynamicVertexLayout vertexLayout;

		// initializing vertex layout
		{
			vertexLayout.AddElement<DynamicVertex::ElementType::Position>();

			if (hasTextureCoords)
				vertexLayout.AddElement<DynamicVertex::ElementType::TextureCoords>();

			if (hasNormals)
				vertexLayout.AddElement<DynamicVertex::ElementType::Normal>();

			if (hasTangentsAndBitangent)
			{
				vertexLayout.AddElement<DynamicVertex::ElementType::Tangent>();
				vertexLayout.AddElement<DynamicVertex::ElementType::Bitangent>();
			}

			if (hasVertexColors)
				vertexLayout.AddElement<DynamicVertex::ElementType::Color4>();

			if (isSkinned)
			{
				vertexLayout.AddElement<DynamicVertex::ElementType::BlendIndices>();
				vertexLayout.AddElement<DynamicVertex::ElementType::BlendWeight>();
			}
		}

		// pushing all the data to vertex buffer
		{
			DynamicVertex::DynamicVertex vertexBuffer(vertexLayout, numVertices);

			for (size_t vertexIndex = 0; vertexIndex < numVertices; vertexIndex++)
			{
				vertexBuffer.EmplaceBack();

				// position
				{
					const DirectX::XMFLOAT3& position = mesh.positions[vertexIndex];

					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Position>() = { position.x * scale, position.y * scale, position.z * scale };
				}

				if (hasTextureCoords)
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::TextureCoords>() = mesh.textureCoords[vertexIndex];

				if (hasNormals)
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Normal>() = mesh.normals[vertexIndex];

				if (hasTangentsAndBitangent)
				{
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Tangent>() = mesh.tangents[vertexIndex];
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Bitangent>() = mesh.bitangents[vertexIndex];
				}

				if (hasVertexColors)
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Color4>() = mesh.colors[vertexIndex];

				if (isSkinned)
					SetInfluences(vertexBuffer, influences[vertexIndex]);
			}

			std::string vbName = geometryKey + "#AttributeBuffer";
			step.SetAttributeBufferEntry(VertexBufferEntry::GetResource(graphics, vbName, vertexBuffer));
		}

		// creating position only vertex buffer, which of skinned meshes also has the bones and the coordinates of the opacity test
		std::shared_ptr<InputLayout> depthInputLayout;
		{
			DynamicVertex::DynamicVertexLayout positionOnlyVertexLayout;
			positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::Position>();

			if (isSkinned)
			{
				if (hasTextureCoords)
					positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::TextureCoords>();

				positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::BlendIndices>();
				positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::BlendWeight>();
			}

			DynamicVertex::DynamicVertex positionOnlyVertexBuffer(positionOnlyVertexLayout, numVertices);
			BoundingBox boundingBox;

			for (size_t vertexIndex = 0; vertexIndex < numVertices; vertexIndex++)
			{
				positionOnlyVertexBuffer.EmplaceBack();

				const DirectX::XMFLOAT3& source = mesh.positions[vertexIndex];
				const DirectX::XMFLOAT3 position = { source.x * scale, source.y * scale, source.z * scale };

				positionOnlyVertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Position>() = position;

				if (isSkinned)
				{
					if (hasTextureCoords)
						positionOnlyVertexBuffer.Back().GetPropety<DynamicVertex::ElementType::TextureCoords>() = mesh.textureCoords[vertexIndex];

					SetInfluences(positionOnlyVertexBuffer, influences[vertexIndex]);
					boundingBox.Add(BoundingBox(position, position));
				}
			}

			// box of the bind pose, replaced by the animation
			step.SetBoundingBox(isSkinned ? boundingBox : BoundingBox(positionOnlyVertexBuffer));

			std::string vbName = geometryKey + "#PositionBuffer";
			step.SetPositionBufferEntry(VertexBufferEntry::GetResource(graphics, vbName, positionOnlyVertexBuffer));

			if (isSkinned)
				depthInputLayout = InputLayout::GetResource(graphics, positionOnlyVertexBuffer.GetLayout());
		}

		step.AddBindable(InputLayout::GetResource(graphics, vertexLayout));

		return depthInputLayout;
	}

	void HandleIndiceData(Graphics& graphics, RenderGraphicsGeometryStep& step, const MeshData& mesh, const std::string& geometryKey)
	{
		THROW_INTERNAL_ERROR_IF("Mesh had no triangles", mesh.indices.empty());

		std::vector<unsigned int> indices(mesh.indices.begin(), mesh.indices.end());

		std::string ibName = geometryKey + "#IndexBuffer";
		step.SetIndexBufferEntry(IndexBufferEntry::GetResource(graphics, ibName, std::move(indices)));
	}
}

namespace
{
	Mesh BuildMesh(Graphics& graphics, Entity entity, const MeshData& mesh, float scale, std::span<const VertexInfluences> influences, const std::string& geometryKey)
	{
		Mesh objectMesh;

		RenderTechnique technique(RenderJob::JobType::GBuffer);
		RenderGraphicsGeometryStep step(entity);

		{
			std::shared_ptr<InputLayout> depthInputLayout = HandleVertexData(graphics, step, mesh, scale, influences, geometryKey);

			if (depthInputLayout)
				objectMesh.SetSkinned(std::move(depthInputLayout));

			HandleIndiceData(graphics, step, mesh, geometryKey);

			step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
		}

		technique.AddStep(std::move(step));
		objectMesh.AddTechnique(std::move(technique));

		return objectMesh;
	}
}

Mesh ModelMesh::Build(Graphics& graphics, Entity entity, const MeshData& mesh, float scale, const std::string& geometryKey)
{
	return BuildMesh(graphics, entity, mesh, scale, {}, geometryKey);
}

Mesh ModelMesh::BuildSkinned(Graphics& graphics, Entity entity, const MeshData& mesh, float scale, std::span<const VertexInfluences> influences, const std::string& geometryKey)
{
	THROW_INTERNAL_ERROR_IF("Skinned mesh had no vertex influences", influences.empty());

	return BuildMesh(graphics, entity, mesh, scale, influences, geometryKey);
}
