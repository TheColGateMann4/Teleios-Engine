#include "ModelMesh.h"

#include "Includes/BindablesInclude.h"

#include "Graphics/Core/Graphics.h"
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

	struct Layouts
	{
		DynamicVertex::DynamicVertexLayout vertex;
		// position only buffer, which of skinned meshes also has the bones and the coordinates of the opacity test
		DynamicVertex::DynamicVertexLayout position;
	};

	Layouts GetLayouts(const MeshData& mesh, bool isSkinned)
	{
		Layouts layouts;
		const bool hasTextureCoords = !mesh.textureCoords.empty();

		// initializing vertex layout
		{
			layouts.vertex.AddElement<DynamicVertex::ElementType::Position>();

			if (hasTextureCoords)
				layouts.vertex.AddElement<DynamicVertex::ElementType::TextureCoords>();

			if (!mesh.normals.empty())
				layouts.vertex.AddElement<DynamicVertex::ElementType::Normal>();

			if (!mesh.tangents.empty() && !mesh.bitangents.empty())
			{
				layouts.vertex.AddElement<DynamicVertex::ElementType::Tangent>();
				layouts.vertex.AddElement<DynamicVertex::ElementType::Bitangent>();
			}

			if (!mesh.colors.empty())
				layouts.vertex.AddElement<DynamicVertex::ElementType::Color4>();

			if (isSkinned)
			{
				layouts.vertex.AddElement<DynamicVertex::ElementType::BlendIndices>();
				layouts.vertex.AddElement<DynamicVertex::ElementType::BlendWeight>();
			}
		}

		layouts.position.AddElement<DynamicVertex::ElementType::Position>();

		if (isSkinned)
		{
			if (hasTextureCoords)
				layouts.position.AddElement<DynamicVertex::ElementType::TextureCoords>();

			layouts.position.AddElement<DynamicVertex::ElementType::BlendIndices>();
			layouts.position.AddElement<DynamicVertex::ElementType::BlendWeight>();
		}

		return layouts;
	}

	// the content of the buffers of one mesh, which needs no GPU
	struct PackedMesh
	{
		// pointers since DynamicVertex owns memory and can't be moved
		std::unique_ptr<DynamicVertex::DynamicVertex> attributes;
		std::unique_ptr<DynamicVertex::DynamicVertex> positions;
		std::vector<unsigned int> indices;
	};

	PackedMesh Pack(const MeshData& mesh, float scale, std::span<const VertexInfluences> influences)
	{
		const bool isSkinned = !influences.empty();

		THROW_INTERNAL_ERROR_IF("Skin needs influences for each vertex", isSkinned && influences.size() != mesh.positions.size());

		const size_t numVertices = mesh.positions.size();

		const bool hasNormals = !mesh.normals.empty();
		const bool hasTextureCoords = !mesh.textureCoords.empty();
		const bool hasTangentsAndBitangent = !mesh.tangents.empty() && !mesh.bitangents.empty();
		const bool hasVertexColors = !mesh.colors.empty();

		THROW_INTERNAL_ERROR_IF("Model didn't have vertex positions", numVertices == 0);
		THROW_INTERNAL_ERROR_IF("Mesh had no triangles", mesh.indices.empty());

		const Layouts layouts = GetLayouts(mesh, isSkinned);

		PackedMesh packed;

		// pushing all the data to vertex buffer
		{
			packed.attributes = std::make_unique<DynamicVertex::DynamicVertex>(layouts.vertex, numVertices);
			DynamicVertex::DynamicVertex& vertexBuffer = *packed.attributes;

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
		}

		{
			packed.positions = std::make_unique<DynamicVertex::DynamicVertex>(layouts.position, numVertices);
			DynamicVertex::DynamicVertex& positionOnlyVertexBuffer = *packed.positions;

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
		}

		packed.indices.assign(mesh.indices.begin(), mesh.indices.end());

		return packed;
	}

	struct Buffers
	{
		std::shared_ptr<VertexBufferEntry> attributes;
		std::shared_ptr<VertexBufferEntry> positions;
		std::shared_ptr<IndexBufferEntry> indices;
	};

	Buffers FindBuffers(const std::string& geometryKey)
	{
		return { ResourceList::FindResourceByID<VertexBufferEntry>(geometryKey + "#AttributeBuffer"),
			ResourceList::FindResourceByID<VertexBufferEntry>(geometryKey + "#PositionBuffer"),
			ResourceList::FindResourceByID<IndexBufferEntry>(geometryKey + "#IndexBuffer") };
	}

	Buffers GetBuffers(Graphics& graphics, const MeshData& mesh, float scale, std::span<const VertexInfluences> influences, const std::string& geometryKey)
	{
		THROW_INTERNAL_ERROR_IF("Skin needs influences for each vertex", !influences.empty() && influences.size() != mesh.positions.size());

		// the buffers of a mesh which was made before are there, so the vertices don't have to be put together again
		Buffers buffers = FindBuffers(geometryKey);

		if (buffers.attributes && buffers.positions && buffers.indices)
			return buffers;

		std::optional<PackedMesh> packed = graphics.GetPreparedResources().Take<PackedMesh, PackedMesh>(geometryKey);

		if (!packed)
			packed = Pack(mesh, scale, influences);

		if (!buffers.attributes)
			buffers.attributes = VertexBufferEntry::GetResource(graphics, geometryKey + "#AttributeBuffer", *packed->attributes);

		if (!buffers.positions)
			buffers.positions = VertexBufferEntry::GetResource(graphics, geometryKey + "#PositionBuffer", *packed->positions);

		if (!buffers.indices)
			buffers.indices = IndexBufferEntry::GetResource(graphics, geometryKey + "#IndexBuffer", std::move(packed->indices));

		return buffers;
	}

	// without influences the mesh is not skinned. Returns the layout of the position buffer of skinned meshes
	std::shared_ptr<InputLayout> HandleGeometry(Graphics& graphics, RenderGraphicsGeometryStep& step, const MeshData& mesh, float scale,
		std::span<const VertexInfluences> influences, const std::string& geometryKey)
	{
		const bool isSkinned = !influences.empty();

		Buffers buffers = GetBuffers(graphics, mesh, scale, influences, geometryKey);

		step.SetAttributeBufferEntry(std::move(buffers.attributes));
		step.SetPositionBufferEntry(std::move(buffers.positions));
		step.SetIndexBufferEntry(std::move(buffers.indices));

		// box of the bind pose, of skinned meshes replaced by the animation
		BoundingBox boundingBox;

		for (const DirectX::XMFLOAT3& source : mesh.positions)
		{
			const DirectX::XMFLOAT3 position = { source.x * scale, source.y * scale, source.z * scale };
			boundingBox.Add(BoundingBox(position, position));
		}

		step.SetBoundingBox(boundingBox);

		const Layouts layouts = GetLayouts(mesh, isSkinned);
		std::shared_ptr<InputLayout> depthInputLayout;

		if (isSkinned)
			depthInputLayout = InputLayout::GetResource(graphics, layouts.position);

		step.AddBindable(InputLayout::GetResource(graphics, layouts.vertex));

		return depthInputLayout;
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
			std::shared_ptr<InputLayout> depthInputLayout = HandleGeometry(graphics, step, mesh, scale, influences, geometryKey);

			if (depthInputLayout)
				objectMesh.SetSkinned(std::move(depthInputLayout));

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

PreparedHandle ModelMesh::Prepare(Graphics& graphics, JobSystem& jobs, std::shared_ptr<const ModelData> model, const MeshData& mesh, float scale,
	std::span<const VertexInfluences> influences, const std::string& geometryKey, JobPriority priority)
{
	if (const Buffers buffers = FindBuffers(geometryKey); buffers.attributes && buffers.positions && buffers.indices)
		return {};

	return graphics.GetPreparedResources().Prepare<PackedMesh, PackedMesh>(geometryKey, jobs, priority,
		[model = std::move(model), &mesh, scale, influences]() { return Pack(mesh, scale, influences); });
}

std::vector<std::shared_ptr<const void>> ModelMesh::CreateBuffers(Graphics& graphics, const MeshData& mesh, float scale,
	std::span<const VertexInfluences> influences, const std::string& geometryKey)
{
	Buffers buffers = GetBuffers(graphics, mesh, scale, influences, geometryKey);

	return { std::move(buffers.attributes), std::move(buffers.positions), std::move(buffers.indices) };
}
