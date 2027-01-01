#include "ModelMesh.h"

#include "Includes/BindablesInclude.h"

#include "Graphics/Core/OcclusionPrimitives.h"
#include "Graphics/Core/ResourceList.h"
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

		const std::string vbName = geometryKey + "#AttributeBuffer";
		const std::string positionName = geometryKey + "#PositionBuffer";

		// position only buffer, which of skinned meshes also has the bones and the coordinates of the opacity test
		DynamicVertex::DynamicVertexLayout positionOnlyVertexLayout;
		positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::Position>();

		if (isSkinned)
		{
			if (hasTextureCoords)
				positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::TextureCoords>();

			positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::BlendIndices>();
			positionOnlyVertexLayout.AddElement<DynamicVertex::ElementType::BlendWeight>();
		}

		// the buffers of a mesh which was made before are there, so the vertices don't have to be put together again
		std::shared_ptr<VertexBufferEntry> attributeBuffer = ResourceList::FindResourceByID<VertexBufferEntry>(vbName);
		std::shared_ptr<VertexBufferEntry> positionBuffer = ResourceList::FindResourceByID<VertexBufferEntry>(positionName);

		// pushing all the data to vertex buffer
		if (attributeBuffer == nullptr)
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

			attributeBuffer = VertexBufferEntry::GetResource(graphics, vbName, vertexBuffer);
		}

		if (positionBuffer == nullptr)
		{
			DynamicVertex::DynamicVertex positionOnlyVertexBuffer(positionOnlyVertexLayout, numVertices);

			for (size_t vertexIndex = 0; vertexIndex < numVertices; vertexIndex++)
			{
				positionOnlyVertexBuffer.EmplaceBack();

				const DirectX::XMFLOAT3& source = mesh.positions[vertexIndex];

				positionOnlyVertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Position>() = { source.x * scale, source.y * scale, source.z * scale };

				if (isSkinned)
				{
					if (hasTextureCoords)
						positionOnlyVertexBuffer.Back().GetPropety<DynamicVertex::ElementType::TextureCoords>() = mesh.textureCoords[vertexIndex];

					SetInfluences(positionOnlyVertexBuffer, influences[vertexIndex]);
				}
			}

			positionBuffer = VertexBufferEntry::GetResource(graphics, positionName, positionOnlyVertexBuffer);
		}

		step.SetAttributeBufferEntry(std::move(attributeBuffer));
		step.SetPositionBufferEntry(std::move(positionBuffer));

		// box of the bind pose, of skinned meshes replaced by the animation
		BoundingBox boundingBox;

		for (const DirectX::XMFLOAT3& source : mesh.positions)
		{
			const DirectX::XMFLOAT3 position = { source.x * scale, source.y * scale, source.z * scale };
			boundingBox.Add(BoundingBox(position, position));
		}

		step.SetBoundingBox(boundingBox);

		std::shared_ptr<InputLayout> depthInputLayout;

		if (isSkinned)
			depthInputLayout = InputLayout::GetResource(graphics, positionOnlyVertexLayout);

		step.AddBindable(InputLayout::GetResource(graphics, vertexLayout));

		return depthInputLayout;
	}

	void HandleIndiceData(Graphics& graphics, RenderGraphicsGeometryStep& step, const MeshData& mesh, const std::string& geometryKey)
	{
		THROW_INTERNAL_ERROR_IF("Mesh had no triangles", mesh.indices.empty());

		const std::string ibName = geometryKey + "#IndexBuffer";
		std::shared_ptr<IndexBufferEntry> indexBuffer = ResourceList::FindResourceByID<IndexBufferEntry>(ibName);

		if (indexBuffer == nullptr)
			indexBuffer = IndexBufferEntry::GetResource(graphics, ibName, std::vector<unsigned int>(mesh.indices.begin(), mesh.indices.end()));

		step.SetIndexBufferEntry(std::move(indexBuffer));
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
