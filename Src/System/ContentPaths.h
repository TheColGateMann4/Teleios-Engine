#pragma once
#include <string>

// folders from which assets, shaders and imported files are loaded, and that of compiled shaders.
// All but the last are relative to the working directory by default.
// set them on the main thread, before the first resource is loaded
namespace ContentPaths
{
	// asset paths such as "Assets/Models/x.gltf" are relative to this folder, "" is the working directory
	void SetAssetRoot(std::string folder);

	// folder which holds the .hlsl files, "Shaders/" by default
	void SetShaderFolder(std::string folder);

	// folder of imported files, "Content/" by default
	void SetContentFolder(std::string folder);

	// folder in which compiled shaders are kept, "ShaderCache/" beside the executable by default
	void SetShaderCacheFolder(std::string folder);

	const std::string& GetAssetRoot();

	const std::string& GetShaderFolder();

	const std::string& GetContentFolder();

	const std::string& GetShaderCacheFolder();

	// absolute paths are returned unchanged
	std::string ResolveAsset(const std::string& path);

	std::wstring ResolveShader(const std::wstring& fileName);
}
