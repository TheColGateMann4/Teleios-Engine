#include "TransformHistory.h"

#include <cstring>

void TransformHistory::BeginFrame(const std::vector<DirectX::XMMATRIX>& transforms)
{
	m_uploads.clear();

	for (const unsigned int index : m_movedIndices)
	{
		m_moved[index] = 0;

		m_previous[index] = transforms[index];
		m_uploads.push_back(index);
	}

	m_movedIndices.clear();
}

void TransformHistory::EndFrame(const std::vector<DirectX::XMMATRIX>& transforms, std::span<const unsigned int> changedIndices)
{
	// indices beyond the end are new
	m_previous.resize(transforms.size());
	m_moved.resize(transforms.size(), 0);
	m_fresh.resize(transforms.size(), 1);

	// BeginFrame still had the transforms of objects which were removed from the end
	std::erase_if(m_uploads, [&transforms](unsigned int index) { return index >= transforms.size(); });

	for (const unsigned int index : changedIndices)
	{
		if (m_fresh[index])
		{
			m_fresh[index] = 0;
			m_previous[index] = transforms[index];
			m_uploads.push_back(index);
		}
		// a new bounding box alone also counts as a change
		else if (std::memcmp(&m_previous[index], &transforms[index], sizeof(DirectX::XMMATRIX)) != 0)
			MarkMoved(index);
	}
}

void TransformHistory::Reset(const std::vector<DirectX::XMMATRIX>& transforms)
{
	m_isActive = true;

	m_previous = transforms;
	m_moved.assign(transforms.size(), 0);
	m_fresh.assign(transforms.size(), 0);
	m_movedIndices.clear();

	m_uploads.resize(transforms.size());

	for (unsigned int i = 0; i < m_uploads.size(); i++)
		m_uploads[i] = i;
}

void TransformHistory::Clear()
{
	*this = {};
}

void TransformHistory::Release(unsigned int sceneIndex)
{
	if (sceneIndex >= m_previous.size())
		return;

	// it stays in the list of moved indices, BeginFrame only copies a transform
	m_fresh[sceneIndex] = 1;
	m_moved[sceneIndex] = 0;
}

void TransformHistory::MarkMoved(unsigned int sceneIndex)
{
	if (sceneIndex >= m_previous.size() || m_fresh[sceneIndex] || m_moved[sceneIndex])
		return;

	m_moved[sceneIndex] = 1;
	m_movedIndices.push_back(sceneIndex);
}

bool TransformHistory::IsActive() const
{
	return m_isActive;
}

const std::vector<DirectX::XMMATRIX>& TransformHistory::GetPrevious() const
{
	return m_previous;
}

std::vector<unsigned int>& TransformHistory::GetUploads()
{
	return m_uploads;
}

const std::vector<std::uint8_t>& TransformHistory::GetMoved() const
{
	return m_moved;
}
