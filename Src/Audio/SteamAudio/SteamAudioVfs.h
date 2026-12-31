#pragma once
#include "Audio/SteamAudio/MiniaudioInclude.h"

#include <filesystem>
#include <string>

// internal to the Steam Audio backend
// the files of the resource manager of miniaudio, which streams sounds: each one is an imported audio file,
// of which only the source inside of it can be seen
namespace SteamAudioVfs
{
	// ma_vfs_callbacks for the resource manager, without any state
	ma_vfs* Get();

	// the name under which the resource manager opens an imported file
	std::string MakeName(const std::filesystem::path& importedFile);
}
