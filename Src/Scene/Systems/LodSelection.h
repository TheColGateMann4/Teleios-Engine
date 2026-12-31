#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Scene/Components/LodComponent.h"

#include <span>

// which level of detail each object shows. No GPU, so it is covered by tests
namespace LevelOfDetail
{
	constexpr unsigned int maxLevels = 8; // one bit each

	// part of a threshold which the size has to pass before the level changes, half to each side
	constexpr float hysteresis = 0.1f;

	// of the camera which chooses the levels
	struct View
	{
		DirectX::XMFLOAT3 position = {};
		float projectionScale = 1.0f; // second element of the diagonal of the projection, 1 / tan(vertical field of view / 2)

		bool operator==(const View& other) const;
	};

	// diameter of a sphere on the screen, as a part of its height
	float GetScreenSize(float radius, float distance, float projectionScale);

	// 'minScreenSizes' fall from the finest level on, the count of them means culled. 'current' keeps a size near a border on its level
	unsigned int SelectLevel(std::span<const float> minScreenSizes, float screenSize, std::optional<unsigned int> current);

	// for each mesh the bits of the levels which show it. Throws if the levels don't fit the meshes
	std::vector<std::uint8_t> GetMeshLevelMasks(std::span<const LodLevel> levels, size_t meshCount);
}

// keeps the chosen level of every object with levels of detail, by scene index
class LodSelection
{
public:
	void Add(unsigned int sceneIndex, std::span<const LodLevel> levels, bool castsShadow);

	// does nothing for objects without levels, as SetBounds does
	void Remove(unsigned int sceneIndex);

	// 'box' in the space of the object. Scale counts, rotation doesn't change the size
	void SetBounds(unsigned int sceneIndex, const BoundingBox& box, const DirectX::XMMATRIX& world);

	// chooses again for all objects if the view differs from the last one, otherwise only for those with new bounds.
	// The indices of casters whose level changed are appended to 'changedCasters'
	void Update(const LevelOfDetail::View& view, std::vector<unsigned int>& changedCasters);

	// by scene index, one bit for the chosen level and none if culled. Only meaningful for added objects
	const std::uint8_t* GetLevelBits() const;

	// the count of levels if culled
	std::optional<unsigned int> GetLevel(unsigned int sceneIndex) const;

	size_t GetCount() const;

private:
	struct Entry
	{
		DirectX::XMFLOAT3 center = {};
		float radius = 0.0f;
		std::array<float, LevelOfDetail::maxLevels> minScreenSizes = {};
		unsigned int sceneIndex = 0;
		std::uint8_t levelCount = 0;
		std::uint8_t level = 0;
		bool selected = false; // 'level' holds a choice
		bool castsShadow = false;
	};

	Entry* Find(unsigned int sceneIndex);
	const Entry* Find(unsigned int sceneIndex) const;

	void Select(Entry& entry, std::vector<unsigned int>& changedCasters);

private:
	std::vector<Entry> m_entries; // dense, in no order
	std::vector<unsigned int> m_slots; // entry of each scene index, UINT_MAX without one
	std::vector<std::uint8_t> m_bits; // by scene index
	std::vector<unsigned int> m_outdated; // scene indices with new bounds
	std::optional<LevelOfDetail::View> m_view;
};
