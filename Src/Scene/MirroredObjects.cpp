#include "MirroredObjects.h"

#include "Macros/ErrorMacros.h"

void MirroredObjects::Reserve(size_t count)
{
	if (count > m_flags.size())
		m_flags.resize(count, 0);
}

void MirroredObjects::Set(unsigned int sceneIndex, const DirectX::XMMATRIX& transform)
{
	// the determinant of the upper 3x3, which is all that an affine transform has
	const float determinant = DirectX::XMVectorGetX(DirectX::XMVector3Dot(transform.r[0], DirectX::XMVector3Cross(transform.r[1], transform.r[2])));

	SetFlag(sceneIndex, determinant < 0.0f);
}

void MirroredObjects::Release(unsigned int sceneIndex)
{
	if (sceneIndex < m_flags.size())
		SetFlag(sceneIndex, false);
}

const std::uint8_t* MirroredObjects::GetFlags() const
{
	return m_mirroredCount > 0 ? m_flags.data() : nullptr;
}

void MirroredObjects::SetFlag(unsigned int sceneIndex, bool isMirrored)
{
	THROW_INTERNAL_ERROR_IF("Scene index wasn't reserved", sceneIndex >= m_flags.size());

	const std::uint8_t flag = isMirrored ? 1 : 0;

	if (m_flags[sceneIndex] == flag)
		return;

	m_flags[sceneIndex] = flag;
	isMirrored ? m_mirroredCount++ : m_mirroredCount--;
}
