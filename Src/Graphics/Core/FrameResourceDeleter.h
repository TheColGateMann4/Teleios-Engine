#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Core/ReleaseThread.h"

#include <deque>

class Graphics;

// purpose of this class is to hang onto the resource as long as frames-in-flight could potentially use the resource
class FrameResourceDeleter
{
	struct FrameIdentifier
	{
		FrameIdentifier(unsigned int _frameIndex, size_t _fenceValue);
		bool operator==(const FrameIdentifier& other) const;

		unsigned int frameIndex;
		size_t fenceValue;
	};

	using ResourceForDeletion = std::move_only_function<void()>;
	using ResourcesPerFrame = std::vector<ResourceForDeletion>;

	struct FrameIdentifierHash
	{
		size_t operator()(const FrameIdentifier& key) const
		{
			return std::hash<unsigned int>{}(key.frameIndex) ^ 
				std::hash<size_t>{}(key.fenceValue);
		}
	};

public:
	template<class T>
	void DeleteResource(Graphics& graphics, T&& resource)
	{
		static_assert(!std::is_trivial<T>());

		FrameIdentifier frameIdentifier = FrameIdentifier(GetFrameIndex(graphics), GetFenceValueForCurrentFrame(graphics));

		m_resources[frameIdentifier].push_back(ResourceForDeletion([res = std::move(resource)]() mutable {}));
	};

	void Update(Graphics& graphics);

	// only while the GPU is idle
	void ReleaseAll();

private:
	// destroying many objects takes long, so it is spread over frames. The D3D12 resources among them are released
	// by a thread
	void ReleaseExpired();

	static unsigned int GetFrameIndex(Graphics& graphics);
	static unsigned int GetFenceValueForCurrentFrame(Graphics& graphics);

private:
	// more of them waiting for the thread means it has fallen behind
	static constexpr size_t maxPendingReleases = 1024;

	// objects which may wait for their destruction before the budget is given up
	static constexpr size_t maxExpired = 4096;

private:
	// destroyed last, after what is released by the destructors of the containers
	ReleaseThread m_releaseThread;
	std::unordered_map<FrameIdentifier, ResourcesPerFrame, FrameIdentifierHash> m_resources;
	std::deque<ResourceForDeletion> m_expired; // no frame uses them anymore
};