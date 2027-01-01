#include "InstancePropertiesStorage.h"

#include <cstring>

namespace
{
	bool IsSame(const DirectX::XMFLOAT4& first, const DirectX::XMFLOAT4& second)
	{
		return std::memcmp(&first, &second, sizeof(DirectX::XMFLOAT4)) == 0;
	}
}

void InstancePropertiesStorage::BeginFrame(unsigned int indexCount)
{
	m_frame++;

	for (const unsigned int index : m_changed)
		m_isChanged[index] = 0;

	m_changed.clear();

	if (indexCount > m_elements.size())
	{
		// the buffer starts with zeros, which would be a black tint
		m_uploads.push_back({ static_cast<unsigned int>(m_elements.size()), indexCount });

		m_elements.resize(indexCount);
		m_isListed.resize(indexCount, 0);
		m_seenFrame.resize(indexCount, 0);
		m_isChanged.resize(indexCount, 0);
	}

	// what changed in the last frame has arrived
	for (const unsigned int index : m_settling)
	{
		m_elements[index].previousData = m_elements[index].data;
		AddUpload(index);
	}

	m_settling.clear();
}

void InstancePropertiesStorage::Set(unsigned int sceneIndex, const InstancePropertiesComponent& properties)
{
	m_seenFrame[sceneIndex] = m_frame;

	if (!m_isListed[sceneIndex])
	{
		m_isListed[sceneIndex] = 1;
		m_occupied.push_back(sceneIndex);
	}

	Write(sceneIndex, properties);
}

void InstancePropertiesStorage::EndFrame()
{
	std::erase_if(m_occupied, [this](unsigned int index)
		{
			if (m_seenFrame[index] == m_frame)
				return false;

			Write(index, {});
			m_isListed[index] = 0;

			return true;
		});
}

void InstancePropertiesStorage::Release(unsigned int sceneIndex)
{
	if (sceneIndex >= m_elements.size())
		return;

	// it stays in the list until EndFrame, which finds nothing to change
	m_elements[sceneIndex] = {};
	AddUpload(sceneIndex);
}

bool InstancePropertiesStorage::HasChanged(unsigned int sceneIndex) const
{
	return sceneIndex < m_isChanged.size() && m_isChanged[sceneIndex] != 0;
}

const std::vector<InstancePropertiesData>& InstancePropertiesStorage::GetElements() const
{
	return m_elements;
}

std::vector<ElementRange>& InstancePropertiesStorage::GetUploads()
{
	return m_uploads;
}

void InstancePropertiesStorage::ClearUploads()
{
	m_uploads.clear();
}

void InstancePropertiesStorage::Write(unsigned int sceneIndex, const InstancePropertiesComponent& properties)
{
	InstancePropertiesData& element = m_elements[sceneIndex];

	const bool isSameData = IsSame(element.data, properties.data);

	if (isSameData && IsSame(element.tint, properties.tint))
		return;

	if (!isSameData)
	{
		element.previousData = element.data;
		m_settling.push_back(sceneIndex);
	}

	element.tint = properties.tint;
	element.data = properties.data;

	m_isChanged[sceneIndex] = 1;
	m_changed.push_back(sceneIndex);

	AddUpload(sceneIndex);
}

void InstancePropertiesStorage::AddUpload(unsigned int sceneIndex)
{
	// views are iterated from the last to the first, so neighbors are common
	if (!m_uploads.empty())
	{
		ElementRange& last = m_uploads.back();

		if (last.begin == sceneIndex + 1)
		{
			last.begin = sceneIndex;
			return;
		}

		if (last.end == sceneIndex)
		{
			last.end = sceneIndex + 1;
			return;
		}
	}

	m_uploads.push_back({ sceneIndex, sceneIndex + 1 });
}
