#include "ModelMesh.h"

#include "Includes/BindablesInclude.h"

#include "Graphics/Core/OcclusionPrimitives.h"
#include "Graphics/Data/DynamicVertex.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Scene/RenderTechnique.h"

#include "Macros/ErrorMacros.h"

#include <assimp/scene.h>           // Output data structure

namespace
{
	// DynamicVertex counts one vertex less than was added, which unskinned meshes make up for by reading one too many.
	// Skinned meshes have no data past the end, so their count is passed
	std::shared_ptr<VertexBufferEntry> GetVertexEntry(Graphics& graphics, const std::string& name, DynamicVertex::DynamicVertex& vertexBuffer, const aiMesh* mesh, bool isSkinned)
	{
		if (!isSkinned)
			return VertexBufferEntry::GetResource(graphics, name, vertexBuffer);

		return VertexBufferEntry::GetResource(graphics, name, vertexBuffer.GetData(), vertexBuffer.GetLayout(), mesh->mNumVertices);
	}

	void SetInfluences(DynamicVertex::DynamicVertex& vertexBuffer, const VertexInfluences& influences)
	{
		vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::BlendIndices>() = influences.indices;
		vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::BlendWeight>() = { influences.weights[0], influences.weights[1], influences.weights[2], influences.weights[3] };
	}

	// without influences the mesh is not skinned. Returns the layout of the position buffer of skinned meshes
	std::shared_ptr<InputLayout> HandleVertexData(Graphics& graphics, RenderGraphicsGeometryStep& step, aiMesh* mesh, float scale,
		std::span<const VertexInfluences> influences, const std::string& geometryKey)
	{
		const bool isSkinned = !influences.empty();

		THROW_INTERNAL_ERROR_IF("Skin needs influences for each vertex", isSkinned && influences.size() != mesh->mNumVertices);

		size_t numVertices = isSkinned ? mesh->mNumVertices : mesh->mNumVertices + 1;

		bool hasPositions = mesh->HasPositions();
		bool hasNormals = mesh->HasNormals();
		bool hasTextureCoords = mesh->HasTextureCoords(0);
		bool hasTangentsAndBitangent = mesh->HasTangentsAndBitangents();
		bool hasVertexColors = mesh->HasVertexColors(0);

		THROW_INTERNAL_ERROR_IF("Model didn't have vertex positions", !hasPositions);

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
					DirectX::XMFLOAT3* pPosition = reinterpret_cast<DirectX::XMFLOAT3*>(&mesh->mVertices[vertexIndex]);

					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Position>() = { pPosition->x * scale, pPosition->y * scale,pPosition->z * scale };
				}

				if (hasTextureCoords)
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::TextureCoords>() = *reinterpret_cast<DirectX::XMFLOAT2*>(&mesh->mTextureCoords[0][vertexIndex]);

				if (hasNormals)
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Normal>() = *reinterpret_cast<DirectX::XMFLOAT3*>(&mesh->mNormals[vertexIndex]);

				if (hasTangentsAndBitangent)
				{
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Tangent>() = *reinterpret_cast<DirectX::XMFLOAT3*>(&mesh->mTangents[vertexIndex]);
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Bitangent>() = *reinterpret_cast<DirectX::XMFLOAT3*>(&mesh->mBitangents[vertexIndex]);
				}

				if (hasVertexColors)
					vertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Color4>() = *reinterpret_cast<DirectX::XMFLOAT4*>(&mesh->mColors[0][vertexIndex]);

				if (isSkinned)
					SetInfluences(vertexBuffer, influences[vertexIndex]);
			}

			std::string vbName = geometryKey + "#AttributeBuffer";
			step.SetAttributeBufferEntry(GetVertexEntry(graphics, vbName, vertexBuffer, mesh, isSkinned));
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

				DirectX::XMFLOAT3* pPosition = reinterpret_cast<DirectX::XMFLOAT3*>(&mesh->mVertices[vertexIndex]);
				const DirectX::XMFLOAT3 position = { pPosition->x * scale, pPosition->y * scale,pPosition->z * scale };

				positionOnlyVertexBuffer.Back().GetPropety<DynamicVertex::ElementType::Position>() = position;

				if (isSkinned)
				{
					if (hasTextureCoords)
						positionOnlyVertexBuffer.Back().GetPropety<DynamicVertex::ElementType::TextureCoords>() = *reinterpret_cast<DirectX::XMFLOAT2*>(&mesh->mTextureCoords[0][vertexIndex]);

					SetInfluences(positionOnlyVertexBuffer, influences[vertexIndex]);
					boundingBox.Add(BoundingBox(position, position));
				}
			}

			// box of the bind pose, replaced by the animation
			step.SetBoundingBox(isSkinned ? boundingBox : BoundingBox(positionOnlyVertexBuffer));

			std::string vbName = geometryKey + "#PositionBuffer";
			step.SetPositionBufferEntry(GetVertexEntry(graphics, vbName, positionOnlyVertexBuffer, mesh, isSkinned));

			if (isSkinned)
				depthInputLayout = InputLayout::GetResource(graphics, positionOnlyVertexBuffer.GetLayout());
		}

		step.AddBindable(InputLayout::GetResource(graphics, vertexLayout));

		return depthInputLayout;
	}

	void HandleIndiceData(Graphics& graphics, RenderGraphicsGeometryStep& step, aiMesh* mesh, const std::string& geometryKey)
	{
		size_t mNumIndices = mesh->mNumFaces * mesh->mFaces->mNumIndices;
		std::vector<unsigned int> indices(mNumIndices, '\0');

		for (size_t faceIndex = 0; faceIndex < mesh->mNumFaces; faceIndex++)
			for (size_t indiceIndex = 0; indiceIndex < mesh->mFaces[faceIndex].mNumIndices; indiceIndex++)
				indices.at(faceIndex * 3 + indiceIndex) = mesh->mFaces[faceIndex].mIndices[indiceIndex];

		std::string ibName = geometryKey + "#IndexBuffer";
		step.SetIndexBufferEntry(IndexBufferEntry::GetResource(graphics, ibName, std::move(indices)));
	}
}

namespace
{
	Mesh BuildMesh(Graphics& graphics, Entity entity, aiMesh* mesh, float scale, std::span<const VertexInfluences> influences, const std::string& geometryKey)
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

Mesh ModelMesh::Build(Graphics& graphics, Entity entity, aiMesh* mesh, float scale)
{
	return BuildMesh(graphics, entity, mesh, scale, {}, mesh->mName.C_Str());
}

Mesh ModelMesh::BuildSkinned(Graphics& graphics, Entity entity, aiMesh* mesh, float scale, std::span<const VertexInfluences> influences, const std::string& geometryKey)
{
	THROW_INTERNAL_ERROR_IF("Skinned mesh had no vertex influences", influences.empty());

	return BuildMesh(graphics, entity, mesh, scale, influences, geometryKey);
}
