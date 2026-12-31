#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

class Graphics;
class Pipeline;
class Texture;
class GraphicsTexture;

// textures and meshes of particles, loaded when they are first drawn
class ParticleAssets
{
public:
	struct MeshVertex
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 normal;
		DirectX::XMFLOAT2 textureCoords;
	};

	static_assert(sizeof(MeshVertex) == 32);

	// part of GetMeshVertices, a triangle list
	struct MeshRange
	{
		unsigned int firstVertex = 0;
		unsigned int vertexCount = 0;
	};

public:
	ParticleAssets() = default;
	~ParticleAssets();

public:
	// makes the soft spot and the smoke flipbook
	void Initialize(Graphics& graphics, Pipeline& pipeline);

	// index into the bindless textures. Empty paths, and files which don't exist, give the soft spot. Records uploads
	unsigned int GetTexture(Graphics& graphics, Pipeline& pipeline, const std::string& path);

	// triangles of all meshes of the file. An empty path, and files which can't be read, give a cube of size 1
	MeshRange GetMesh(const std::string& path);

	const std::vector<MeshVertex>& GetMeshVertices() const;

private:
	struct GeneratedTexture
	{
		std::shared_ptr<GraphicsTexture> texture;
		unsigned int descriptor = 0;
	};

	struct LoadedTexture
	{
		std::shared_ptr<Texture> texture; // null for the fallback
		unsigned int descriptor = 0;
	};

private:
	static GeneratedTexture CreateTexture(Graphics& graphics, Pipeline& pipeline, std::vector<std::uint32_t> pixels, unsigned int size);

private:
	GeneratedTexture m_spot;
	GeneratedTexture m_smoke;

	std::unordered_map<std::string, LoadedTexture> m_textures;
	std::unordered_map<std::string, MeshRange> m_meshes;
	std::vector<MeshVertex> m_meshVertices;
};
