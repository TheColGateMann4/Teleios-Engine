#include "System/ContentPaths.h"

#include <doctest/doctest.h>

#include <string>

namespace
{
	// tests run from Build/<configuration> and read source files from the source tree. Other test files
	// give paths like "Assets/..." to the engine, so the root is set for the whole program before main.
	// Debug tests use the imported files where the importer writes them
	const struct TestFolders
	{
		TestFolders()
		{
			ContentPaths::SetAssetRoot("../../");
#ifdef _DEBUG
			ContentPaths::SetContentFolder("../Content/");
#endif
		}
	} testFolders;

	// puts the folders back, also when a check fails
	struct SavedFolders
	{
		const std::string assetRoot = ContentPaths::GetAssetRoot();
		const std::string shaderFolder = ContentPaths::GetShaderFolder();

		~SavedFolders()
		{
			ContentPaths::SetAssetRoot(assetRoot);
			ContentPaths::SetShaderFolder(shaderFolder);
		}
	};
}

TEST_SUITE("ContentPaths")
{
	TEST_CASE("Folders are put in front of paths")
	{
		const SavedFolders saved;

		ContentPaths::SetAssetRoot("../../");
		CHECK(ContentPaths::ResolveAsset("Assets/Images/brickwall.jpg") == "../../Assets/Images/brickwall.jpg");

		ContentPaths::SetShaderFolder("../../Src/Shaders/");
		CHECK(ContentPaths::ResolveShader(L"VS.hlsl") == L"../../Src/Shaders/VS.hlsl");

		ContentPaths::SetAssetRoot("");
		CHECK(ContentPaths::ResolveAsset("Assets/Images/brickwall.jpg") == "Assets/Images/brickwall.jpg");
	}

	TEST_CASE("A missing trailing slash is added")
	{
		const SavedFolders saved;

		ContentPaths::SetAssetRoot("Content");
		CHECK(ContentPaths::GetAssetRoot() == "Content/");

		ContentPaths::SetAssetRoot("Content\\");
		CHECK(ContentPaths::GetAssetRoot() == "Content\\");

		ContentPaths::SetShaderFolder("Compiled/Shaders");
		CHECK(ContentPaths::GetShaderFolder() == "Compiled/Shaders/");

		// an empty folder is the working directory, not the root of the drive
		ContentPaths::SetShaderFolder("");
		CHECK(ContentPaths::ResolveShader(L"VS.hlsl") == L"VS.hlsl");
	}

	TEST_CASE("Absolute paths are not changed")
	{
		const SavedFolders saved;

		ContentPaths::SetAssetRoot("Content/");
		CHECK(ContentPaths::ResolveAsset("C:/Assets/a.png") == "C:/Assets/a.png");
		CHECK(ContentPaths::ResolveAsset("C:\\Assets\\a.png") == "C:\\Assets\\a.png");
		CHECK(ContentPaths::ResolveAsset("\\\\server\\share\\a.png") == "\\\\server\\share\\a.png");
	}
}
