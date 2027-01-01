#include "NavigationDebugDraw.h"

#include "Scene/Components/CameraComponent.h"

#include <imgui.h>

#include <cmath>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMVECTOR;

	class Projector
	{
	public:
		explicit Projector(const CameraComponent& camera)
			:
			m_transform(DirectX::XMMatrixMultiply(camera.view, camera.projection)),
			m_size(ImGui::GetIO().DisplaySize)
		{}

		void Line(const XMFLOAT3& from, const XMFLOAT3& to, ImU32 color) const
		{
			// a little above the ground
			XMVECTOR a = DirectX::XMVector4Transform(DirectX::XMVectorSet(from.x, from.y + 0.05f, from.z, 1.0f), m_transform);
			XMVECTOR b = DirectX::XMVector4Transform(DirectX::XMVectorSet(to.x, to.y + 0.05f, to.z, 1.0f), m_transform);

			// cut off what is behind the camera
			constexpr float nearest = 0.1f;
			const float wa = DirectX::XMVectorGetW(a);
			const float wb = DirectX::XMVectorGetW(b);

			if (wa < nearest && wb < nearest)
				return;

			if (wa < nearest)
				a = DirectX::XMVectorLerp(a, b, (nearest - wa) / (wb - wa));
			else if (wb < nearest)
				b = DirectX::XMVectorLerp(b, a, (nearest - wb) / (wa - wb));

			m_pList->AddLine(GetScreen(a), GetScreen(b), color);
		}

	private:
		ImVec2 GetScreen(XMVECTOR clip) const
		{
			const XMVECTOR point = DirectX::XMVectorDivide(clip, DirectX::XMVectorSplatW(clip));

			return { (DirectX::XMVectorGetX(point) * 0.5f + 0.5f) * m_size.x, (0.5f - DirectX::XMVectorGetY(point) * 0.5f) * m_size.y };
		}

	private:
		DirectX::XMMATRIX m_transform;
		ImVec2 m_size;
		ImDrawList* m_pList = ImGui::GetBackgroundDrawList();
	};
}

void NavigationDebugDraw::Draw(const NavigationDebugOptions& options, const NavigationMesh& mesh, const NavigationCrowd* crowd,
	std::span<const NavigationCrowd::AgentId> agents, const CameraComponent& camera)
{
	if (!options.IsAnything())
		return;

	const Projector projector(camera);

	if (options.polygons || options.tileBorders)
	{
		XMFLOAT3 center;
		DirectX::XMStoreFloat3(&center, DirectX::XMMatrixInverse(nullptr, camera.view).r[3]);

		if (m_revision != mesh.GetRevision() || m_radius != options.radius || std::hypot(center.x - m_center.x, center.z - m_center.z) > 8.0f)
		{
			m_revision = mesh.GetRevision();
			m_radius = options.radius;
			m_center = center;
			m_lines.clear();
			mesh.GetDebugLines(center, options.radius, m_lines);
		}

		for (const NavigationDebugLine& line : m_lines)
		{
			const bool isBorder = line.kind == NavigationDebugLine::tileBorder;

			if (isBorder ? !options.tileBorders : !options.polygons)
				continue;

			ImU32 color = IM_COL32(40, 200, 255, 120);

			if (isBorder)
				color = IM_COL32(255, 180, 0, 220);
			else if (line.kind == NavigationAreas::road)
				color = IM_COL32(230, 230, 230, 160);
			else if (line.kind == NavigationAreas::water)
				color = IM_COL32(60, 90, 255, 180);

			projector.Line(line.from, line.to, color);
		}
	}

	if (options.paths && crowd != nullptr)
	{
		XMFLOAT3 corners[64];

		for (const NavigationCrowd::AgentId agent : agents)
		{
			const size_t count = crowd->GetCorners(agent, corners);

			for (size_t i = 1; i < count; i++)
				projector.Line(corners[i - 1], corners[i], IM_COL32(255, 60, 200, 200));
		}
	}
}
