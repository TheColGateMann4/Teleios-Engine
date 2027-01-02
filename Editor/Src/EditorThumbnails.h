#pragma once
#include "Assets/AssetIndex.h"

#include <map>
#include <memory>

struct ImTextureData;

// small pictures of textures for ImGui. They are made when they are first seen, a few in each frame, and the ones which
// were not seen for the longest time are freed again
class EditorThumbnails
{
public:
	static constexpr unsigned int size = 64;
	static constexpr unsigned int perFrame = 3;
	static constexpr size_t capacity = 200; // within the descriptors of ImGui

	EditorThumbnails() = default;
	EditorThumbnails(const EditorThumbnails&) = delete;
	EditorThumbnails& operator=(const EditorThumbnails&) = delete;

public:
	// once per frame, before the pictures are asked for
	void Update();

	// null while it is not made yet, and for what can't be shown
	ImTextureData* Get(const AssetInfo& asset);

	// after assets were imported again
	void Clear();

	size_t GetCount() const;

private:
	// ImGui keeps pointers to the textures until the backend freed them
	struct Deleter
	{
		void operator()(ImTextureData* texture) const;
	};

	using Texture = std::unique_ptr<ImTextureData, Deleter>;

	struct Entry
	{
		Texture texture; // null for one which can't be shown
		std::uint64_t seen = 0;
	};

	void Retire(Texture texture);

private:
	std::map<std::uint64_t, Entry> m_entries; // by the id of the asset
	std::vector<Texture> m_retired; // until the GPU doesn't use them anymore
	std::uint64_t m_frame = 0;
	unsigned int m_made = 0; // of this frame
};
