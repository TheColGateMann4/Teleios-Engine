#pragma once
#include "Includes/DirectXIncludes.h"

#include <cstring>

// matrices of the active camera which motion vectors need, all without jitter
struct CameraMotion
{
	DirectX::XMMATRIX viewProjection;
	DirectX::XMMATRIX previousViewProjection;
	DirectX::XMMATRIX viewModelViewProjection;
	DirectX::XMMATRIX previousViewModelViewProjection;
	DirectX::XMMATRIX reprojection; // from clip space of this frame into that of the last one
	DirectX::XMMATRIX skyReprojection; // the same for what is infinitely far away
	DirectX::XMFLOAT3 previousCameraPosition;
};

// keeps the camera of the last frame. No GPU, so it is covered by tests
class CameraHistory
{
public:
	// once per frame. With 'reset', and in the first frame, the last frame is taken to be this one
	CameraMotion Update(DirectX::XMMATRIX view, DirectX::XMMATRIX projection, DirectX::XMMATRIX viewModelProjection, bool reset)
	{
		using namespace DirectX;

		if (reset || !m_valid)
		{
			m_view = view;
			m_projection = projection;
			m_viewModelProjection = viewModelProjection;
			m_valid = true;
		}

		CameraMotion motion;
		motion.viewProjection = view * projection;
		motion.previousViewProjection = m_view * m_projection;
		motion.viewModelViewProjection = view * viewModelProjection;
		motion.previousViewModelViewProjection = m_view * m_viewModelProjection;

		const XMMATRIX inverseView = XMMatrixInverse(nullptr, view);

		// composed step by step, a product of the whole matrices loses precision far from the origin
		if (IsSame(view, m_view) && IsSame(projection, m_projection))
		{
			// exactly no motion, without rounding
			motion.reprojection = XMMatrixIdentity();
			motion.skyReprojection = XMMatrixIdentity();
		}
		else
		{
			const XMMATRIX inverseProjection = XMMatrixInverse(nullptr, projection);

			motion.reprojection = inverseProjection * (inverseView * m_view) * m_projection;

			XMMATRIX rotation = view;
			XMMATRIX previousRotation = m_view;
			rotation.r[3] = g_XMIdentityR3;
			previousRotation.r[3] = g_XMIdentityR3;

			motion.skyReprojection = inverseProjection * (XMMatrixTranspose(rotation) * previousRotation) * m_projection;
		}

		XMStoreFloat3(&motion.previousCameraPosition, XMMatrixInverse(nullptr, m_view).r[3]);

		m_view = view;
		m_projection = projection;
		m_viewModelProjection = viewModelProjection;

		return motion;
	}

	// the next update has no last frame
	void Clear()
	{
		m_valid = false;
	}

private:
	static bool IsSame(const DirectX::XMMATRIX& first, const DirectX::XMMATRIX& second)
	{
		return std::memcmp(&first, &second, sizeof(DirectX::XMMATRIX)) == 0;
	}

private:
	DirectX::XMMATRIX m_view = {};
	DirectX::XMMATRIX m_projection = {};
	DirectX::XMMATRIX m_viewModelProjection = {};
	bool m_valid = false;
};
