#include "ParticleAssets.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Bindables/Texture.h"
#include "Graphics/Resources/GraphicsTexture.h"
#include "Particles/ParticleDescription.h"
#include "System/ContentPaths.h"
#include "Scene/ModelReader.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace
{
	constexpr unsigned int spotSize = 64;
	constexpr unsigned int smokeSize = 256;	// 4x4 frames
	constexpr unsigned int smokeFrames = 4;
	// deeper levels would mix the frames of the flipbook
	constexpr unsigned int maxMipLevels = 5;

	std::uint32_t PackWhite(float alpha)
	{
		const std::uint32_t value = static_cast<std::uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);

		return 0x00FFFFFFu | (value << 24);
	}

	std::vector<std::uint32_t> BuildSpot()
	{
		std::vector<std::uint32_t> pixels(spotSize * spotSize);

		for (unsigned int y = 0; y < spotSize; y++)
			for (unsigned int x = 0; x < spotSize; x++)
			{
				const float dx = (static_cast<float>(x) + 0.5f) / spotSize * 2.0f - 1.0f;
				const float dy = (static_cast<float>(y) + 0.5f) / spotSize * 2.0f - 1.0f;
				const float falloff = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);

				pixels[y * spotSize + x] = PackWhite(falloff * falloff * (3.0f - 2.0f * falloff));
			}

		return pixels;
	}

	float Hash(int x, int y, int z)
	{
		std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u + static_cast<std::uint32_t>(z) * 2246822519u;
		h = (h ^ (h >> 13)) * 1274126177u;

		return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / 16777215.0f;
	}

	float ValueNoise(float x, float y, float z)
	{
		const int ix = static_cast<int>(std::floor(x));
		const int iy = static_cast<int>(std::floor(y));
		const int iz = static_cast<int>(std::floor(z));

		const auto smooth = [](float t) { return t * t * (3.0f - 2.0f * t); };

		const float fx = smooth(x - static_cast<float>(ix));
		const float fy = smooth(y - static_cast<float>(iy));
		const float fz = smooth(z - static_cast<float>(iz));

		const auto plane = [&](int oz)
			{
				const float bottom = std::lerp(Hash(ix, iy, iz + oz), Hash(ix + 1, iy, iz + oz), fx);
				const float top = std::lerp(Hash(ix, iy + 1, iz + oz), Hash(ix + 1, iy + 1, iz + oz), fx);

				return std::lerp(bottom, top, fy);
			};

		return std::lerp(plane(0), plane(1), fz);
	}

	// a puff which gets more ragged from frame to frame
	std::vector<std::uint32_t> BuildSmoke()
	{
		constexpr unsigned int cell = smokeSize / smokeFrames;

		std::vector<std::uint32_t> pixels(smokeSize * smokeSize);

		for (unsigned int frame = 0; frame < smokeFrames * smokeFrames; frame++)
		{
			const float time = static_cast<float>(frame) / static_cast<float>(smokeFrames * smokeFrames - 1);

			for (unsigned int y = 0; y < cell; y++)
				for (unsigned int x = 0; x < cell; x++)
				{
					const float dx = (static_cast<float>(x) + 0.5f) / cell * 2.0f - 1.0f;
					const float dy = (static_cast<float>(y) + 0.5f) / cell * 2.0f - 1.0f;

					float noise = 0.0f;
					float amplitude = 0.5f;
					float frequency = 2.5f;

					for (int octave = 0; octave < 4; octave++, amplitude *= 0.5f, frequency *= 2.0f)
						noise += amplitude * ValueNoise(dx * frequency + 17.0f, dy * frequency + 31.0f, time * 3.0f);

					const float radius = std::sqrt(dx * dx + dy * dy) + (noise - 0.47f) * (0.5f + 0.7f * time);
					const float edge = std::clamp((0.9f - radius) / 0.6f, 0.0f, 1.0f);
					// nothing reaches the border of the cell
					const float border = std::clamp((1.0f - std::sqrt(dx * dx + dy * dy)) * 6.0f, 0.0f, 1.0f);
					const float alpha = edge * edge * (3.0f - 2.0f * edge) * border * std::clamp(noise * 1.8f, 0.0f, 1.0f);

					pixels[(frame / smokeFrames * cell + y) * smokeSize + frame % smokeFrames * cell + x] = PackWhite(alpha);
				}
		}

		return pixels;
	}

	ParticleAssets::MeshVertex MakeVertex(DirectX::XMVECTOR position, DirectX::XMVECTOR normal, float u, float v)
	{
		ParticleAssets::MeshVertex vertex = {};
		DirectX::XMStoreFloat3(&vertex.position, position);
		DirectX::XMStoreFloat3(&vertex.normal, normal);
		vertex.textureCoords = { u, v };

		return vertex;
	}

	void AddCube(std::vector<ParticleAssets::MeshVertex>& vertices)
	{
		using namespace DirectX;

		struct Face
		{
			XMFLOAT3 normal;
			XMFLOAT3 up;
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

		for (const Face& face : faces)
		{
			const XMVECTOR normal = XMLoadFloat3(&face.normal);
			const XMVECTOR up = XMLoadFloat3(&face.up);
			// to the right of a viewer who looks at the face
			const XMVECTOR right = XMVector3Cross(normal, up);

			const auto corner = [&](float x, float y)
				{
					const XMVECTOR position = XMVectorScale(XMVectorAdd(normal, XMVectorAdd(XMVectorScale(right, x), XMVectorScale(up, y))), 0.5f);

					return MakeVertex(position, normal, x * 0.5f + 0.5f, 0.5f - y * 0.5f);
				};

			// clockwise seen from outside
			for (const auto& [x, y] : { std::pair{ -1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, -1.0f }, { -1.0f, -1.0f } })
				vertices.push_back(corner(x, y));
		}
	}

	// all meshes of the file as one, each where its node puts it
	bool AddFile(const std::string& path, std::vector<ParticleAssets::MeshVertex>& vertices)
	{
		using namespace DirectX;

		ModelData model;

		// whatever can't be read is drawn as a cube, a file picked in the inspector must not end the application
		try
		{
			model = ModelReader::Read(path);
		}
		catch (const ErrorHandler::Exception& error)
		{
			OutputDebugStringA(error.what().c_str());
			return false;
		}

		const size_t first = vertices.size();

		std::vector<XMMATRIX> transforms;

		for (const ModelNodeData& node : model.nodes)
		{
			XMMATRIX transform = XMLoadFloat4x4(&node.transform);

			if (node.parent != ModelNodeData::noParent)
				transform = transform * transforms[node.parent];

			transforms.push_back(transform);

			const XMMATRIX normalTransform = XMMatrixTranspose(XMMatrixInverse(nullptr, transform));

			for (const std::uint32_t meshIndex : node.meshes)
			{
				const MeshData& mesh = model.meshes[meshIndex];

				if (mesh.normals.empty())
					continue;

				for (const std::uint32_t index : mesh.indices)
				{
					ParticleAssets::MeshVertex vertex = {};

					XMStoreFloat3(&vertex.position, XMVector3TransformCoord(XMLoadFloat3(&mesh.positions[index]), transform));
					XMStoreFloat3(&vertex.normal, XMVector3Normalize(XMVector3TransformNormal(XMLoadFloat3(&mesh.normals[index]), normalTransform)));

					if (!mesh.textureCoords.empty())
						vertex.textureCoords = mesh.textureCoords[index];

					vertices.push_back(vertex);
				}
			}
		}

		return vertices.size() != first;
	}
}

ParticleAssets::~ParticleAssets() = default;

void ParticleAssets::Initialize(Graphics& graphics, Pipeline& pipeline)
{
	m_spot = CreateTexture(graphics, pipeline, BuildSpot(), spotSize);
	m_smoke = CreateTexture(graphics, pipeline, BuildSmoke(), smokeSize);
}

ParticleAssets::GeneratedTexture ParticleAssets::CreateTexture(Graphics& graphics, Pipeline& pipeline, std::vector<std::uint32_t> pixels, unsigned int size)
{
	unsigned int mipLevels = 1;

	while (mipLevels < maxMipLevels && (size >> mipLevels) > 0)
		mipLevels++;

	GeneratedTexture result;
	result.texture = std::make_shared<GraphicsTexture>(graphics, GraphicsTextureDimensions(size, size, mipLevels), DXGI_FORMAT_R8G8B8A8_UNORM,
		GraphicsTexture::CPUAccess::notavailable, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_NONE);

	for (unsigned int mip = 0, width = size; mip < mipLevels; mip++, width /= 2)
	{
		result.texture->Update(graphics, pipeline, pixels.data(), width * 4, width, width * 4, mip, DXGI_FORMAT_R8G8B8A8_UNORM);

		if (mip + 1 == mipLevels)
			break;

		// the color is white everywhere, only the alpha is averaged
		std::vector<std::uint32_t> smaller((width / 2) * (width / 2));

		for (unsigned int y = 0; y < width / 2; y++)
			for (unsigned int x = 0; x < width / 2; x++)
			{
				const std::uint32_t sum = (pixels[2 * y * width + 2 * x] >> 24) + (pixels[2 * y * width + 2 * x + 1] >> 24) +
					(pixels[(2 * y + 1) * width + 2 * x] >> 24) + (pixels[(2 * y + 1) * width + 2 * x + 1] >> 24);

				smaller[y * (width / 2) + x] = 0x00FFFFFFu | (((sum + 2) / 4) << 24);
			}

		pixels = std::move(smaller);
	}

	D3D12_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
	viewDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	viewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	viewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	viewDesc.Texture2D.MipLevels = mipLevels;

	graphics.GetDescriptorHeap().RequestMoreSpace();
	graphics.GetDescriptorHeap().Update(graphics);

	result.descriptor = graphics.GetDescriptorHeap().GetNextHandle().offsetInDescriptorFromStart;
	graphics.GetDescriptorHeap().CreateShaderResourceView(graphics, result.descriptor, result.texture->GetResource(), &viewDesc);

	return result;
}

unsigned int ParticleAssets::GetTexture(Graphics& graphics, Pipeline& pipeline, const std::string& path)
{
	if (path.empty())
		return m_spot.descriptor;

	if (path == particleSmokeTexture)
		return m_smoke.descriptor;

	const auto found = m_textures.find(path);

	if (found != m_textures.end())
		return found->second.descriptor;

	LoadedTexture loaded;
	loaded.descriptor = m_spot.descriptor;

	std::string extension = std::filesystem::path(path).extension().string();
	std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

	const bool isSupported = extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp" || extension == ".tga" || extension == ".tif" || extension == ".tiff";

	// a path being typed in the inspector must not end the application
	if (isSupported && std::filesystem::is_regular_file(ContentPaths::ResolveAsset(path)))
	{
		loaded.texture = Texture::GetResource(graphics, path.c_str(), TextureType::texture_albedo);
		loaded.texture->InitializeGraphicResources(graphics, pipeline);

		graphics.GetDescriptorHeap().Update(graphics);
		static_cast<DescriptorBindable&>(*loaded.texture).Initialize(graphics);

		loaded.descriptor = loaded.texture->GetOffsetInDescriptor();
	}

	return m_textures.emplace(path, std::move(loaded)).first->second.descriptor;
}

ParticleAssets::MeshRange ParticleAssets::GetMesh(const std::string& path)
{
	const auto found = m_meshes.find(path);

	if (found != m_meshes.end())
		return found->second;

	MeshRange range;
	range.firstVertex = static_cast<unsigned int>(m_meshVertices.size());

	if (path.empty() || !std::filesystem::is_regular_file(ContentPaths::ResolveAsset(path)) || !AddFile(path, m_meshVertices))
		AddCube(m_meshVertices);

	range.vertexCount = static_cast<unsigned int>(m_meshVertices.size()) - range.firstVertex;

	return m_meshes.emplace(path, range).first->second;
}

const std::vector<ParticleAssets::MeshVertex>& ParticleAssets::GetMeshVertices() const
{
	return m_meshVertices;
}
