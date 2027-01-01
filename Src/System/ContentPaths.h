#pragma once
#include <string>
#include <vector>

// folders from which assets, shaders and imported files are loaded, and that of compiled shaders.
// All but the last are relative to the working directory by default.
// set them on the main thread, before the first resource is loaded
namespace ContentPaths
{
	// where the shaders of an application are searched
	enum class ShaderFolderOrder
	{
		BeforeEngine, // its files replace those of the engine with the same name
		AfterEngine
	};

	// asset paths such as "Assets/Models/x.gltf" are relative to this folder, "" is the working directory
	void SetAssetRoot(std::string folder);

	// folder which holds the .hlsl files, "Shaders/" by default
	void SetShaderFolder(std::string folder);

	// a folder with shaders of the application. Folders of one order are searched in the order they were added.
	// Main files and #include look through all folders, so both find files of the engine and of the application
	void AddShaderFolder(std::string folder, ShaderFolderOrder order = ShaderFolderOrder::AfterEngine);

	// leaves only the engine's folder
	void ClearShaderFolders();

	// all folders in the order in which they are searched
	std::vector<std::string> GetShaderSearchFolders();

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

	// the file of that name in the first folder which has one, else a path in the engine's folder
	std::wstring ResolveShader(const std::wstring& fileName);

	// for a path inside one of the folders, the file which the search order takes for the same name.
	// Other paths are returned unchanged
	std::wstring ResolveShaderPath(const std::wstring& path);
}
