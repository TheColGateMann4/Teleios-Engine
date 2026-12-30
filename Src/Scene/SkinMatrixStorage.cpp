#include "SkinMatrixStorage.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>

bool SkinMatrixStorage::Set(unsigned int sceneIndex, std::span<const DirectX::XMMATRIX> matrices, size_t matrixCount, std::uint64_t revision)
{
	THROW_INTERNAL_ERROR_IF("Skin has a different number of matrices than its palette", !matrices.empty() && matrices.size() != matrixCount);

	if (sceneIndex >= m_slots.size())
	{
		m_slots.resize(sceneIndex + 1);
		m_offsets.resize(sceneIndex + 1, 0);
	}

	Slot& slot = m_slots[sceneIndex];
	const unsigned int count = static_cast<unsigned int>(matrixCount);

	if (slot.count == count && slot.revision == revision)
		return false;

	if (slot.count != count)
	{
		Release(sceneIndex);

		if (count == 0)
			return false;

		slot.offset = m_allocator.Allocate(count);
		slot.count = count;

		m_offsets[sceneIndex] = slot.offset;
		m_changedOffsets.push_back({ sceneIndex, sceneIndex + 1 });
	}

	slot.revision = revision;

	m_matrices.resize(m_allocator.GetEnd());

	if (matrices.empty())
		std::fill_n(m_matrices.begin() + slot.offset, count, DirectX::XMMatrixIdentity());
	else
		std::ranges::copy(matrices, m_matrices.begin() + slot.offset);

	m_changedMatrices.push_back({ slot.offset, slot.offset + count });

	return true;
}

void SkinMatrixStorage::Release(unsigned int sceneIndex)
{
	if (sceneIndex >= m_slots.size() || m_slots[sceneIndex].count == 0)
		return;

	Slot& slot = m_slots[sceneIndex];

	m_allocator.Free(slot.offset, slot.count);
	slot = {};
}

const std::vector<DirectX::XMMATRIX>& SkinMatrixStorage::GetMatrices() const
{
	return m_matrices;
}

const std::vector<unsigned int>& SkinMatrixStorage::GetOffsets() const
{
	return m_offsets;
}

std::vector<ElementRange>& SkinMatrixStorage::GetChangedMatrices()
{
	return m_changedMatrices;
}

std::vector<ElementRange>& SkinMatrixStorage::GetChangedOffsets()
{
	return m_changedOffsets;
}

void SkinMatrixStorage::ClearChanges()
{
	m_changedMatrices.clear();
	m_changedOffsets.clear();
}
