#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Scene/RangeAllocator.h" // ElementRange
#include "Scene/Components/InstancePropertiesComponent.h"

// has to match InstanceProperties of VS.hlsl
struct InstancePropertiesData
{
	DirectX::XMFLOAT4 tint = { 1.0f, 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 data = { 0.0f, 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 previousData = { 0.0f, 0.0f, 0.0f, 0.0f }; // of the last frame, for motion vectors
};

// CPU side of the properties of all objects, by scene index. Those without the component have the defaults.
// No GPU, so it is covered by tests
class InstancePropertiesStorage
{
public:
	// once a frame before the calls of Set. 'indexCount' is the one of the scene indices
	void BeginFrame(unsigned int indexCount);

	// for every object which has the component
	void Set(unsigned int sceneIndex, const InstancePropertiesComponent& properties);

	// after them: objects which lost the component get the defaults
	void EndFrame();

	// the index is free, the mesh which gets it next doesn't inherit anything
	void Release(unsigned int sceneIndex);

public:
	// since BeginFrame, by a change of values
	bool HasChanged(unsigned int sceneIndex) const;

	const std::vector<InstancePropertiesData>& GetElements() const;

	// ranges to be uploaded. The uploader may reorder them, and calls ClearUploads
	std::vector<ElementRange>& GetUploads();
	void ClearUploads();

private:
	void Write(unsigned int sceneIndex, const InstancePropertiesComponent& properties);
	void AddUpload(unsigned int sceneIndex);

private:
	std::vector<InstancePropertiesData> m_elements;
	std::vector<std::uint8_t> m_isListed; // in m_occupied
	std::vector<std::uint32_t> m_seenFrame; // of the last Set
	std::vector<std::uint8_t> m_isChanged;
	std::vector<unsigned int> m_occupied; // had the component
	std::vector<unsigned int> m_changed; // in this frame
	std::vector<unsigned int> m_settling; // data differs from the previous one
	std::vector<ElementRange> m_uploads;
	std::uint32_t m_frame = 0;
};
