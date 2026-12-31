#include "ParticleRenderData.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Bindables/ParticleBuffer.h"

#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	// have to match Particle.hlsli
	constexpr std::uint32_t flagAdditive = 1 << 0;
	constexpr std::uint32_t flagLit = 1 << 1;
	constexpr std::uint32_t flagStretched = 1 << 2;
	constexpr std::uint32_t flagLoopFrames = 1 << 3;
	constexpr std::uint32_t flagDefaultTexture = 1 << 4;

	struct FrameData
	{
		DirectX::XMFLOAT4X4 view;
		DirectX::XMFLOAT4X4 projection;
		float depthA; // view depth is depthB / (depth - depthA)
		float depthB;
		std::uint32_t billboardCount;
		std::uint32_t padding;
	};

	struct EmitterData
	{
		std::uint32_t textureIndex;
		std::uint32_t flags;
		float softness;
		float intensity;
		float stretch;
		std::uint32_t columns;
		std::uint32_t rows;
		float padding;
	};

	struct TrailPoint
	{
		DirectX::XMFLOAT3 position;
		float width;
		DirectX::XMFLOAT3 tangent;
		std::uint32_t color;
		float u; // 0 at the head, 1 at the oldest possible point
		std::uint32_t emitterIndex;
		float padding[2];
	};

	static_assert(sizeof(FrameData) == 144 && sizeof(EmitterData) == 32 && sizeof(TrailPoint) == 48);

	std::uint32_t PackColor(float red, float green, float blue, float alpha)
	{
		const auto toByte = [](float value) { return static_cast<std::uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };

		return toByte(red) | (toByte(green) << 8) | (toByte(blue) << 16) | (toByte(alpha) << 24);
	}
}

ParticleRenderData::ParticleRenderData(Graphics& graphics)
	:
	m_instanceBuffer(std::make_shared<ParticleBuffer>(graphics, 0, static_cast<unsigned int>(sizeof(ParticleInstance)))),
	m_emitterBuffer(std::make_shared<ParticleBuffer>(graphics, 1, static_cast<unsigned int>(sizeof(EmitterData)))),
	m_frameBuffer(std::make_shared<ParticleBuffer>(graphics, 2, static_cast<unsigned int>(sizeof(FrameData)))),
	m_orderBuffer(std::make_shared<ParticleBuffer>(graphics, 3, static_cast<unsigned int>(sizeof(std::uint32_t)))),
	m_trailBuffer(std::make_shared<ParticleBuffer>(graphics, 4, static_cast<unsigned int>(sizeof(TrailPoint)))),
	m_meshInstanceBuffer(std::make_shared<ParticleBuffer>(graphics, 0, static_cast<unsigned int>(sizeof(ParticleInstance)))),
	m_meshVertexBuffer(std::make_shared<ParticleBuffer>(graphics, 3, static_cast<unsigned int>(sizeof(ParticleAssets::MeshVertex))))
{

}

ParticleRenderData::~ParticleRenderData() = default;

void ParticleRenderData::Initialize(Graphics& graphics, Pipeline& pipeline)
{
	m_assets.Initialize(graphics, pipeline);
}

void ParticleRenderData::Prepare(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	m_quadCount = 0;
	m_meshDraws.clear();

	const std::span<const ParticleEmitter* const> emitters = scene.GetParticleSystem().GetVisibleEmitters();

	if (emitters.empty())
		return;

	CPUProfiler& cpuProfiler = graphics.GetProfiler().GetCPUProfiler();
	CommandList* commandList = pipeline.GetGraphicCommandList();

	const CameraComponent& camera = scene.GetActiveCameraComponent();
	const DirectX::XMMATRIX cameraWorld = DirectX::XMMatrixInverse(nullptr, camera.view);

	DirectX::XMFLOAT3 cameraPosition;
	DirectX::XMFLOAT3 cameraForward;
	DirectX::XMStoreFloat3(&cameraPosition, cameraWorld.r[3]);
	DirectX::XMStoreFloat3(&cameraForward, DirectX::XMVector3Normalize(cameraWorld.r[2]));

	m_trailEmitters.clear();
	m_meshEmitters.clear();

	// emitter values
	{
		std::vector<EmitterData> data(emitters.size());

		for (std::uint32_t i = 0; i < emitters.size(); i++)
		{
			const ParticleEmitterDescription& description = emitters[i]->GetDescription();
			const ParticleRenderSettings& render = description.render;

			EmitterData& values = data[i];
			values = {};
			values.textureIndex = m_assets.GetTexture(graphics, pipeline, render.texturePath);
			values.softness = render.softnessDistance;
			values.intensity = render.intensity;
			values.stretch = render.stretchPerSpeed;
			values.columns = description.flipbook.columns;
			values.rows = description.flipbook.rows;

			if (render.blend == ParticleBlendMode::Additive)
				values.flags |= flagAdditive;
			if (render.lit)
				values.flags |= flagLit;
			if (render.mode == ParticleRenderMode::StretchedBillboard)
				values.flags |= flagStretched;
			if (description.flipbook.mode == ParticleFlipbookMode::FramesPerSecond || description.flipbook.randomStartFrame)
				values.flags |= flagLoopFrames;
			if (render.texturePath.empty())
				values.flags |= flagDefaultTexture;

			if (render.mode == ParticleRenderMode::Trail)
				m_trailEmitters.push_back(i);
			else if (render.mode == ParticleRenderMode::Mesh)
				m_meshEmitters.push_back(i);
		}

		std::memcpy(m_emitterBuffer->Map(graphics, data.size()), data.data(), data.size() * sizeof(EmitterData));
		m_emitterBuffer->Upload(graphics, commandList);
	}

	const std::uint32_t billboardCount = CountParticleInstances(emitters);

	std::span<const std::uint32_t> order;

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Sort");

		order = m_sorting.Sort(emitters, cameraPosition, cameraForward);
		PrepareTrails(m_trailEmitters, emitters, cameraPosition);
	}

	CPUProfilerScope profilerScope(cpuProfiler, "Write");

	if (billboardCount > 0)
	{
		void* memory = m_instanceBuffer->Map(graphics, billboardCount);
		WriteParticleInstances(emitters, { static_cast<ParticleInstance*>(memory), billboardCount });
		m_instanceBuffer->Upload(graphics, commandList);
	}

	if (!m_segments.empty())
	{
		std::memcpy(m_trailBuffer->Map(graphics, m_points.size() / sizeof(TrailPoint)), m_points.data(), m_points.size());
		m_trailBuffer->Upload(graphics, commandList);
	}

	m_quadCount = billboardCount + static_cast<unsigned int>(m_segments.size());

	// billboards from back to front, then the trail segments
	if (m_quadCount > 0)
	{
		std::uint32_t* memory = static_cast<std::uint32_t*>(m_orderBuffer->Map(graphics, m_quadCount));
		std::ranges::copy(order, memory);
		std::ranges::copy(m_segments, memory + order.size());
		m_orderBuffer->Upload(graphics, commandList);
	}

	if (!m_meshEmitters.empty())
	{
		size_t total = 0;

		for (const std::uint32_t i : m_meshEmitters)
			total += emitters[i]->GetCount();

		ParticleInstance* memory = static_cast<ParticleInstance*>(m_meshInstanceBuffer->Map(graphics, total));
		unsigned int written = 0;

		for (const std::uint32_t i : m_meshEmitters)
		{
			const unsigned int count = emitters[i]->GetCount();

			WriteParticleEmitterInstances(*emitters[i], i, { memory + written, count });
			m_meshDraws.push_back({ written, count, m_assets.GetMesh(emitters[i]->GetDescription().render.meshPath) });

			written += count;
		}

		m_meshInstanceBuffer->Upload(graphics, commandList);

		const std::vector<ParticleAssets::MeshVertex>& vertices = m_assets.GetMeshVertices();

		// meshes are only added, so they are uploaded once
		if (vertices.size() != m_uploadedMeshVertices)
		{
			std::memcpy(m_meshVertexBuffer->Map(graphics, vertices.size()), vertices.data(), vertices.size() * sizeof(ParticleAssets::MeshVertex));
			m_meshVertexBuffer->Upload(graphics, commandList);
			m_uploadedMeshVertices = vertices.size();
		}
	}

	{
		FrameData frame = {};
		DirectX::XMStoreFloat4x4(&frame.view, camera.view);
		DirectX::XMStoreFloat4x4(&frame.projection, camera.jitteredProjection);
		frame.depthA = frame.projection._33;
		frame.depthB = frame.projection._43;
		frame.billboardCount = billboardCount;

		std::memcpy(m_frameBuffer->Map(graphics, 1), &frame, sizeof(FrameData));
		m_frameBuffer->Upload(graphics, commandList);
	}
}

// ribbons can't be sorted with the billboards, only with each other, by emitter
void ParticleRenderData::PrepareTrails(const std::vector<std::uint32_t>& trailEmitters, std::span<const ParticleEmitter* const> emitters, const DirectX::XMFLOAT3& cameraPosition)
{
	using namespace DirectX;

	m_segments.clear();
	m_points.clear();

	std::vector<std::pair<float, std::uint32_t>> sorted;
	sorted.reserve(trailEmitters.size());

	for (const std::uint32_t i : trailEmitters)
	{
		const ParticleBounds& bounds = emitters[i]->GetBounds();
		const float x = 0.5f * (bounds.min.x + bounds.max.x) - cameraPosition.x;
		const float y = 0.5f * (bounds.min.y + bounds.max.y) - cameraPosition.y;
		const float z = 0.5f * (bounds.min.z + bounds.max.z) - cameraPosition.z;

		sorted.push_back({ x * x + y * y + z * z, i });
	}

	std::ranges::sort(sorted, [](const auto& first, const auto& second) { return first.first > second.first; });

	std::uint32_t pointCount = 0;

	for (const auto& [distance, emitterIndex] : sorted)
	{
		const ParticleEmitter& emitter = *emitters[emitterIndex];
		const ParticleEmitterDescription& description = emitter.GetDescription();
		const std::uint32_t maxPoints = std::clamp(description.render.trailSegments, 1u, ParticleEmitter::maxTrailSegments);

		XMFLOAT4X4 m;
		XMStoreFloat4x4(&m, emitter.GetSimulationTransform());

		const auto toWorld = [&m](float x, float y, float z)
			{
				return XMFLOAT3{
					x * m._11 + y * m._21 + z * m._31 + m._41,
					x * m._12 + y * m._22 + z * m._32 + m._42,
					x * m._13 + y * m._23 + z * m._33 + m._43 };
			};

		const std::span<const float> x = emitter.Get(ParticleAttribute::PositionX);
		const std::span<const float> y = emitter.Get(ParticleAttribute::PositionY);
		const std::span<const float> z = emitter.Get(ParticleAttribute::PositionZ);
		const std::span<const float> size = emitter.Get(ParticleAttribute::Size);
		const std::span<const float> red = emitter.Get(ParticleAttribute::Red);
		const std::span<const float> green = emitter.Get(ParticleAttribute::Green);
		const std::span<const float> blue = emitter.Get(ParticleAttribute::Blue);
		const std::span<const float> alpha = emitter.Get(ParticleAttribute::Alpha);

		// without keys the width is the size over the whole trail
		const ParticleCurve& widthCurve = description.render.trailWidth;

		for (std::uint32_t particle = 0; particle < emitter.GetCount(); particle++)
		{
			XMFLOAT3 positions[ParticleEmitter::maxTrailSegments + 1];
			std::uint32_t count = 0;

			positions[count++] = toWorld(x[particle], y[particle], z[particle]);

			const std::uint32_t historyCount = emitter.GetTrailPointCount(particle);

			for (std::uint32_t age = 0; age < historyCount; age++)
			{
				const XMFLOAT3& point = emitter.GetTrailPoint(particle, age);
				const XMFLOAT3 position = toWorld(point.x, point.y, point.z);
				const XMFLOAT3& last = positions[count - 1];

				// the newest point is often where the particle still is
				const float dx = position.x - last.x;
				const float dy = position.y - last.y;
				const float dz = position.z - last.z;

				if (dx * dx + dy * dy + dz * dz > 1e-8f)
					positions[count++] = position;
			}

			if (count < 2)
				continue;

			const std::uint32_t color = PackColor(red[particle], green[particle], blue[particle], alpha[particle]);
			const size_t offset = m_points.size();
			m_points.resize(offset + count * sizeof(TrailPoint));

			for (std::uint32_t i = 0; i < count; i++)
			{
				const XMFLOAT3& before = positions[i == 0 ? 0 : i - 1];
				const XMFLOAT3& after = positions[i + 1 == count ? i : i + 1];

				TrailPoint point = {};
				point.position = positions[i];
				point.u = (std::min)(1.0f, static_cast<float>(i) / static_cast<float>(maxPoints));
				point.width = size[particle] * widthCurve.Evaluate(point.u);
				point.tangent = { before.x - after.x, before.y - after.y, before.z - after.z };
				point.color = color;
				point.emitterIndex = emitterIndex;

				std::memcpy(m_points.data() + offset + i * sizeof(TrailPoint), &point, sizeof(TrailPoint));

				if (i + 1 < count)
					m_segments.push_back(pointCount + i);
			}

			pointCount += count;
		}
	}
}

unsigned int ParticleRenderData::GetQuadCount() const
{
	return m_quadCount;
}

const std::vector<ParticleRenderData::MeshDraw>& ParticleRenderData::GetMeshDraws() const
{
	return m_meshDraws;
}

std::shared_ptr<ParticleBuffer> ParticleRenderData::GetInstanceBuffer() const
{
	return m_instanceBuffer;
}

std::shared_ptr<ParticleBuffer> ParticleRenderData::GetEmitterBuffer() const
{
	return m_emitterBuffer;
}

std::shared_ptr<ParticleBuffer> ParticleRenderData::GetFrameBuffer() const
{
	return m_frameBuffer;
}

std::shared_ptr<ParticleBuffer> ParticleRenderData::GetOrderBuffer() const
{
	return m_orderBuffer;
}

std::shared_ptr<ParticleBuffer> ParticleRenderData::GetTrailBuffer() const
{
	return m_trailBuffer;
}

std::shared_ptr<ParticleBuffer> ParticleRenderData::GetMeshInstanceBuffer() const
{
	return m_meshInstanceBuffer;
}

std::shared_ptr<ParticleBuffer> ParticleRenderData::GetMeshVertexBuffer() const
{
	return m_meshVertexBuffer;
}
