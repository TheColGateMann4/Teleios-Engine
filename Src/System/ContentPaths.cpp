#include "ContentPaths.h"
#include "Includes/CppIncludes.h"

#include <filesystem>
#include <utility>

namespace
{
	// local statics, so the folders can also be set by constructors of static objects
	std::string& AssetRoot()
	{
		static std::string folder;
		return folder;
	}

	std::string& ShaderFolder()
	{
		static std::string folder = "Shaders/";
		return folder;
	}

	std::string& ContentFolder()
	{
		static std::string folder = "Content/";
		return folder;
	}

	std::string& ShaderCacheFolder()
	{
		static std::string folder = []()
			{
				char executable[MAX_PATH] = {};
				const DWORD length = GetModuleFileNameA(nullptr, executable, MAX_PATH);

				// a path which is too long leaves the folder relative to the working directory
				if (length == 0 || length == MAX_PATH)
					return std::string("ShaderCache/");

				return (std::filesystem::path(executable).parent_path() / "ShaderCache").string() + '/';
			}();

		return folder;
	}

	std::string WithTrailingSlash(std::string folder)
	{
		if (!folder.empty() && folder.back() != '/' && folder.back() != '\\')
			folder += '/';

		return folder;
	}
}

void ContentPaths::SetAssetRoot(std::string folder)
{
	AssetRoot() = WithTrailingSlash(std::move(folder));
}

void ContentPaths::SetShaderFolder(std::string folder)
{
	ShaderFolder() = WithTrailingSlash(std::move(folder));
}

void ContentPaths::SetContentFolder(std::string folder)
{
	ContentFolder() = WithTrailingSlash(std::move(folder));
}

void ContentPaths::SetShaderCacheFolder(std::string folder)
{
	ShaderCacheFolder() = WithTrailingSlash(std::move(folder));
}

const std::string& ContentPaths::GetAssetRoot()
{
	return AssetRoot();
}

const std::string& ContentPaths::GetShaderFolder()
{
	return ShaderFolder();
}

const std::string& ContentPaths::GetContentFolder()
{
	return ContentFolder();
}

const std::string& ContentPaths::GetShaderCacheFolder()
{
	return ShaderCacheFolder();
}

std::string ContentPaths::ResolveAsset(const std::string& path)
{
	if (std::filesystem::path(path).has_root_path())
		return path;

	// plain concatenation, names of cached textures are hashed from the path string
	return AssetRoot() + path;
}

std::wstring ContentPaths::ResolveShader(const std::wstring& fileName)
{
	return std::filesystem::path(ShaderFolder()).wstring() + fileName;
}
