#include "EditorThumbnails.h"

#include "EditorAssets.h"

#include "Assets/AssetLibrary.h"
#include "Error/ErrorHandler.h"

#include <imgui.h>
#include <imgui_internal.h> // textures of the application

#include <algorithm>
#include <cstring>

void EditorThumbnails::Deleter::operator()(ImTextureData*) const
{
	// those which are left when the program ends are freed by the backend of ImGui, which still points to them then
}

void EditorThumbnails::Update()
{
	m_frame++;
	m_made = 0;

	std::erase_if(m_retired, [](Texture& texture)
		{
			if (texture->Status != ImTextureStatus_Destroyed)
			{
				// the backend waits until no frame in flight uses it
				texture->UnusedFrames++;
				return false;
			}

			ImTextureData* data = texture.release();
			ImGui::UnregisterUserTexture(data);
			IM_DELETE(data);

			return true;
		});
}

ImTextureData* EditorThumbnails::Get(const AssetInfo& asset)
{
	const auto found = m_entries.find(asset.id.GetValue());

	if (found != m_entries.end())
	{
		found->second.seen = m_frame;

		return found->second.texture.get();
	}

	if (m_made >= perFrame)
		return nullptr;

	m_made++;

	if (m_entries.size() >= capacity)
	{
		const auto oldest = std::ranges::min_element(m_entries, {}, [](const auto& entry) { return entry.second.seen; });

		// all are seen in this frame
		if (oldest->second.seen == m_frame)
			return nullptr;

		Retire(std::move(oldest->second.texture));
		m_entries.erase(oldest);
	}

	Entry& entry = m_entries[asset.id.GetValue()];
	entry.seen = m_frame;

	try
	{
		const AssetLibrary& library = AssetLibrary::GetShared();
		const std::vector<std::byte> content = library.Load(asset.id, AssetType::Texture, TextureFile::version);
		const EditorAssets::Picture picture = EditorAssets::MakePicture(TextureFile::Read(content), size);

		if (!picture.pixels.empty())
		{
			entry.texture.reset(IM_NEW(ImTextureData)());
			entry.texture->Create(ImTextureFormat_RGBA32, static_cast<int>(picture.width), static_cast<int>(picture.height));
			std::memcpy(entry.texture->GetPixels(), picture.pixels.data(), picture.pixels.size());
			entry.texture->UseColors = true;
			ImGui::RegisterUserTexture(entry.texture.get());
		}
	}
	catch (const ErrorHandler::Exception&)
	{
		// a symbol is shown instead
	}
	catch (const std::exception&)
	{
	}

	return entry.texture.get();
}

void EditorThumbnails::Clear()
{
	for (auto& [id, entry] : m_entries)
		Retire(std::move(entry.texture));

	m_entries.clear();
}

size_t EditorThumbnails::GetCount() const
{
	return m_entries.size();
}

void EditorThumbnails::Retire(Texture texture)
{
	if (!texture)
		return;

	// without it ImGui would make it again once the backend destroyed it
	texture->WantDestroyNextFrame = true;
	texture->SetStatus(ImTextureStatus_WantDestroy);
	m_retired.push_back(std::move(texture));
}
