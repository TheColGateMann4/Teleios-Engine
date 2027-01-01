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

	struct ApplicationShaderFolder
	{
		std::string folder;
		ContentPaths::ShaderFolderOrder order;
	};

	std::vector<ApplicationShaderFolder>& ApplicationShaderFolders()
	{
		static std::vector<ApplicationShaderFolder> folders;
		return folders;
	}

	std::wstring InFolder(const std::string& folder, const std::wstring& fileName)
	{
		return std::filesystem::path(folder).wstring() + fileName;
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

void ContentPaths::AddShaderFolder(std::string folder, ShaderFolderOrder order)
{
	ApplicationShaderFolders().push_back({ WithTrailingSlash(std::move(folder)), order });
}

void ContentPaths::ClearShaderFolders()
{
	ApplicationShaderFolders().clear();
}

std::vector<std::string> ContentPaths::GetShaderSearchFolders()
{
	std::vector<std::string> folders;

	for (const ApplicationShaderFolder& entry : ApplicationShaderFolders())
		if (entry.order == ShaderFolderOrder::BeforeEngine)
			folders.push_back(entry.folder);

	folders.push_back(ShaderFolder());

	for (const ApplicationShaderFolder& entry : ApplicationShaderFolders())
		if (entry.order == ShaderFolderOrder::AfterEngine)
			folders.push_back(entry.folder);

	return folders;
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
	// without folders of an application nothing has to be searched
	if (!ApplicationShaderFolders().empty() && !fileName.empty())
		for (const std::string& folder : GetShaderSearchFolders())
		{
			std::wstring path = InFolder(folder, fileName);
			std::error_code error;

			if (std::filesystem::is_regular_file(path, error))
				return path;
		}

	return InFolder(ShaderFolder(), fileName);
}

std::wstring ContentPaths::ResolveShaderPath(const std::wstring& path)
{
	if (ApplicationShaderFolders().empty())
		return path;

	const std::filesystem::path normalPath = std::filesystem::path(path).lexically_normal();
	std::wstring name;

	// the folders may lie in each other, the deepest one gives the shortest name
	for (const std::string& folder : GetShaderSearchFolders())
	{
		const std::filesystem::path base = std::filesystem::path(folder.empty() ? "." : folder).lexically_normal();
		const std::filesystem::path relative = normalPath.lexically_relative(base);

		if (relative.empty() || *relative.begin() == ".." || relative == ".")
			continue;

		if (name.empty() || relative.native().size() < name.size())
			name = relative.native();
	}

	if (name.empty())
		return path;

	const std::wstring resolved = ResolveShader(name);

	// the same file keeps its spelling, which the compiler and the cache compare
	return std::filesystem::path(resolved).lexically_normal() == normalPath ? path : resolved;
}
