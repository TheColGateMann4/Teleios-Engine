#include "FrameResourceDeleter.h"
#include "Graphics.h"
#include "Graphics/Resources/GraphicsResource.h"

#include <chrono>

FrameResourceDeleter::FrameIdentifier::FrameIdentifier(unsigned int _frameIndex, size_t _fenceValue)
	:
	frameIndex(_frameIndex),
	fenceValue(_fenceValue)
{

}

bool FrameResourceDeleter::FrameIdentifier::operator==(const FrameIdentifier& other) const
{
	return other.frameIndex == frameIndex &&
		other.fenceValue == fenceValue;
}

void FrameResourceDeleter::Update(Graphics& graphics)
{
	unsigned int curentGraphicsBufferIndex = graphics.GetCurrentBufferIndex();
	size_t currentBufferCurrentFenceValue = graphics.GetFence(curentGraphicsBufferIndex)->GetValue();

	if (curentGraphicsBufferIndex == 0 && currentBufferCurrentFenceValue > 0)
		currentBufferCurrentFenceValue--; // we use first graphics frame for initialization where we needed to force-sync after to start drawing

	std::erase_if(m_resources, [&](auto& entry) {
		auto& [key, resources] = entry;

		if (key.frameIndex != curentGraphicsBufferIndex || key.fenceValue >= currentBufferCurrentFenceValue)
			return false;

		std::ranges::move(resources, std::back_inserter(m_expired));

		return true;
	});

	ReleaseExpired();
}

void FrameResourceDeleter::ReleaseExpired()
{
	constexpr std::chrono::milliseconds budget(2);

	// a share of what is over the limit is destroyed however long it takes, so that memory can't grow without end
	const size_t minCount = m_expired.size() > maxExpired ? (m_expired.size() - maxExpired) / 64 + 1 : 0;
	const auto end = std::chrono::steady_clock::now() + budget;

	// what the thread can't keep up with waits, and is released here once too much waits
	const bool isThreadBehind = m_releaseThread.GetPendingCount() >= maxPendingReleases;

	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> released;

	{
		std::optional<GraphicsResource::ReleaseCollector> collector;

		if (!isThreadBehind)
			collector.emplace(released);

		for (size_t count = 0; !m_expired.empty() && (count < minCount || !isThreadBehind && std::chrono::steady_clock::now() < end); count++)
			m_expired.pop_front();
	}

	for (auto& resource : released)
		m_releaseThread.Add(std::move(resource));
}

void FrameResourceDeleter::ReleaseAll()
{
	m_resources.clear();
	m_expired.clear();

	m_releaseThread.WaitUntilEmpty();
}

unsigned int FrameResourceDeleter::GetFrameIndex(Graphics& graphics)
{
	return graphics.GetCurrentBufferIndex();
}

unsigned int FrameResourceDeleter::GetFenceValueForCurrentFrame(Graphics& graphics)
{
	return graphics.GetFence(GetFrameIndex(graphics))->GetValue();
}