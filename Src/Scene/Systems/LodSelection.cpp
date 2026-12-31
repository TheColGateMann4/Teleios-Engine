#include "LodSelection.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>

bool LevelOfDetail::View::operator==(const View& other) const
{
	return position.x == other.position.x && position.y == other.position.y && position.z == other.position.z && projectionScale == other.projectionScale;
}

float LevelOfDetail::GetScreenSize(float radius, float distance, float projectionScale)
{
	// the screen is 2 * distance / projectionScale high there
	return radius * projectionScale / (std::max)(distance, 1e-4f);
}

unsigned int LevelOfDetail::SelectLevel(std::span<const float> minScreenSizes, float screenSize, std::optional<unsigned int> current)
{
	const auto select = [&](float factor)
		{
			unsigned int level = 0;

			while (level < minScreenSizes.size() && screenSize < minScreenSizes[level] * factor)
				level++;

			return level;
		};

	const unsigned int target = select(1.0f);

	if (!current || target == *current)
		return target;

	// towards coarser levels the size has to fall below the border, towards finer ones to rise above it
	if (target > *current)
		return (std::max)(*current, select(1.0f - hysteresis * 0.5f));

	return (std::min)(*current, select(1.0f + hysteresis * 0.5f));
}

std::vector<std::uint8_t> LevelOfDetail::GetMeshLevelMasks(std::span<const LodLevel> levels, size_t meshCount)
{
	THROW_INTERNAL_ERROR_IF("Levels of detail need 1 to 8 levels", levels.empty() || levels.size() > maxLevels);

	std::vector<std::uint8_t> masks(meshCount, 0);

	for (size_t level = 0; level < levels.size(); level++)
	{
		THROW_INTERNAL_ERROR_IF("Screen sizes of levels of detail can't be negative", !(levels[level].minScreenSize >= 0.0f));
		THROW_INTERNAL_ERROR_IF("Screen sizes of levels of detail have to fall", level > 0 && !(levels[level].minScreenSize < levels[level - 1].minScreenSize));

		for (const unsigned int mesh : levels[level].meshes)
		{
			THROW_INTERNAL_ERROR_IF("Level of detail showed a mesh which doesn't exist", mesh >= meshCount);

			masks[mesh] |= std::uint8_t(1u << level);
		}
	}

	THROW_INTERNAL_ERROR_IF("A mesh was in no level of detail", std::ranges::find(masks, std::uint8_t(0)) != masks.end());

	return masks;
}

void LodSelection::Add(unsigned int sceneIndex, std::span<const LodLevel> levels, bool castsShadow)
{
	THROW_INTERNAL_ERROR_IF("Levels of detail need 1 to 8 levels", levels.empty() || levels.size() > LevelOfDetail::maxLevels);
	THROW_INTERNAL_ERROR_IF("Scene index already had levels of detail", Find(sceneIndex) != nullptr);

	if (m_slots.size() <= sceneIndex)
	{
		m_slots.resize(sceneIndex + 1, UINT_MAX);
		m_bits.resize(sceneIndex + 1, 0);
	}

	m_slots[sceneIndex] = static_cast<unsigned int>(m_entries.size());
	m_bits[sceneIndex] = 0;

	Entry& entry = m_entries.emplace_back();
	entry.sceneIndex = sceneIndex;
	entry.levelCount = static_cast<std::uint8_t>(levels.size());
	entry.castsShadow = castsShadow;

	for (size_t i = 0; i < levels.size(); i++)
		entry.minScreenSizes[i] = levels[i].minScreenSize;

	m_outdated.push_back(sceneIndex);
}

void LodSelection::Remove(unsigned int sceneIndex)
{
	if (Find(sceneIndex) == nullptr)
		return;

	const unsigned int slot = m_slots[sceneIndex];

	m_entries[slot] = m_entries.back();
	m_slots[m_entries[slot].sceneIndex] = slot;
	m_entries.pop_back();

	m_slots[sceneIndex] = UINT_MAX;
	m_bits[sceneIndex] = 0;
}

void LodSelection::SetBounds(unsigned int sceneIndex, const BoundingBox& box, const DirectX::XMMATRIX& world)
{
	Entry* entry = Find(sceneIndex);

	if (entry == nullptr)
		return;

	const DirectX::XMVECTOR min = DirectX::XMLoadFloat3(&box.min);
	const DirectX::XMVECTOR max = DirectX::XMLoadFloat3(&box.max);
	const DirectX::XMVECTOR center = DirectX::XMVectorScale(DirectX::XMVectorAdd(min, max), 0.5f);

	const float scale = (std::max)({
		DirectX::XMVectorGetX(DirectX::XMVector3Length(world.r[0])),
		DirectX::XMVectorGetX(DirectX::XMVector3Length(world.r[1])),
		DirectX::XMVectorGetX(DirectX::XMVector3Length(world.r[2])) });

	// an empty box has no size
	const bool isEmpty = box.min.x > box.max.x;

	DirectX::XMStoreFloat3(&entry->center, isEmpty ? world.r[3] : DirectX::XMVector3Transform(center, world));
	entry->radius = isEmpty ? 0.0f : DirectX::XMVectorGetX(DirectX::XMVector3Length(DirectX::XMVectorSubtract(max, center))) * scale;

	m_outdated.push_back(sceneIndex);
}

void LodSelection::Update(const LevelOfDetail::View& view, std::vector<unsigned int>& changedCasters)
{
	if (!m_view || !(*m_view == view))
	{
		m_view = view;

		for (Entry& entry : m_entries)
			Select(entry, changedCasters);
	}
	else
	{
		// removed ones are not found anymore
		for (const unsigned int sceneIndex : m_outdated)
			if (Entry* entry = Find(sceneIndex))
				Select(*entry, changedCasters);
	}

	m_outdated.clear();
}

const std::uint8_t* LodSelection::GetLevelBits() const
{
	return m_bits.data();
}

std::optional<unsigned int> LodSelection::GetLevel(unsigned int sceneIndex) const
{
	const Entry* entry = Find(sceneIndex);

	if (entry == nullptr || !entry->selected)
		return std::nullopt;

	return entry->level;
}

size_t LodSelection::GetCount() const
{
	return m_entries.size();
}

LodSelection::Entry* LodSelection::Find(unsigned int sceneIndex)
{
	if (sceneIndex >= m_slots.size() || m_slots[sceneIndex] == UINT_MAX)
		return nullptr;

	return &m_entries[m_slots[sceneIndex]];
}

const LodSelection::Entry* LodSelection::Find(unsigned int sceneIndex) const
{
	return const_cast<LodSelection*>(this)->Find(sceneIndex);
}

void LodSelection::Select(Entry& entry, std::vector<unsigned int>& changedCasters)
{
	const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&entry.center), DirectX::XMLoadFloat3(&m_view->position));
	const float screenSize = LevelOfDetail::GetScreenSize(entry.radius, DirectX::XMVectorGetX(DirectX::XMVector3Length(offset)), m_view->projectionScale);

	const unsigned int level = LevelOfDetail::SelectLevel(std::span(entry.minScreenSizes.data(), entry.levelCount), screenSize,
		entry.selected ? std::optional<unsigned int>(entry.level) : std::nullopt);

	if (entry.selected && level == entry.level)
		return;

	entry.level = static_cast<std::uint8_t>(level);
	entry.selected = true;
	m_bits[entry.sceneIndex] = level < entry.levelCount ? std::uint8_t(1u << level) : std::uint8_t(0);

	if (entry.castsShadow)
		changedCasters.push_back(entry.sceneIndex);
}
