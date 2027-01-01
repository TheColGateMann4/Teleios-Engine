#include "Graphics/Core/ShaderCompiler.h"
#include "System/ContentPaths.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <process.h>

namespace
{
	using Order = ContentPaths::ShaderFolderOrder;

	// an engine folder, an application folder and a cache, all temporary
	struct Folders
	{
		std::filesystem::path root = std::filesystem::temp_directory_path() / std::format("TeleiosShaderFolders-{}", _getpid());
		const std::string shaderFolder = ContentPaths::GetShaderFolder();
		const std::string cacheFolder = ContentPaths::GetShaderCacheFolder();

		Folders()
		{
			std::filesystem::remove_all(root);
			std::filesystem::create_directories(root / "engine");
			std::filesystem::create_directories(root / "app");

			ContentPaths::SetShaderFolder((root / "engine").string());
			ContentPaths::SetShaderCacheFolder((root / "cache").string());

			Write("engine/Value.hlsli", "#define VALUE 0.25\n");
			Write("engine/Common.hlsli", "#include \"Value.hlsli\"\n");
			Write("engine/Main.hlsl", "#include \"Common.hlsli\"\nfloat4 PSMain() : SV_Target\n{\n    return VALUE;\n}\n");
		}

		~Folders()
		{
			ContentPaths::ClearShaderFolders();
			ContentPaths::SetShaderFolder(shaderFolder);
			ContentPaths::SetShaderCacheFolder(cacheFolder);

			std::error_code error;
			std::filesystem::remove_all(root, error);
		}

		void Write(const char* file, const char* content) const
		{
			std::ofstream(root / file, std::ios::binary) << content;
		}

		void AddApplicationFolder(Order order) const
		{
			ContentPaths::AddShaderFolder((root / "app").string(), order);
		}

		std::filesystem::path Resolve(const wchar_t* name) const
		{
			return ContentPaths::ResolveShader(name);
		}
	};

	CompiledShader Compile(const wchar_t* name = L"Main.hlsl")
	{
		return ShaderCompiler::Compile(name, ShaderType::PixelShader, {});
	}
}

TEST_SUITE("ShaderFolders")
{
	TEST_CASE("Folders are searched in their order")
	{
		const Folders folders;
		folders.Write("app/Value.hlsli", "#define VALUE 0.5\n");
		folders.Write("app/Own.hlsl", "");

		CHECK(folders.Resolve(L"Own.hlsl") == folders.root / "engine" / "Own.hlsl");

		folders.AddApplicationFolder(Order::AfterEngine);

		CHECK(folders.Resolve(L"Own.hlsl") == folders.root / "app" / "Own.hlsl");
		CHECK(folders.Resolve(L"Value.hlsli") == folders.root / "engine" / "Value.hlsli");
		CHECK(folders.Resolve(L"Missing.hlsl") == folders.root / "engine" / "Missing.hlsl");

		ContentPaths::ClearShaderFolders();
		folders.AddApplicationFolder(Order::BeforeEngine);

		CHECK(folders.Resolve(L"Value.hlsli") == folders.root / "app" / "Value.hlsli");
		CHECK(ContentPaths::GetShaderSearchFolders().size() == 2);
	}

	TEST_CASE("Includes find files of both folders in the same order")
	{
		const Folders folders;

		const CompiledShader engineOnly = Compile();

		// a file of the application which includes one of the engine
		folders.Write("app/Own.hlsl", "#include \"Common.hlsli\"\nfloat4 PSMain() : SV_Target\n{\n    return VALUE;\n}\n");
		folders.AddApplicationFolder(Order::AfterEngine);

		CHECK(Compile(L"Own.hlsl").bytecode == engineOnly.bytecode);

		// the engine's include stays in front of the application's
		folders.Write("app/Value.hlsli", "#define VALUE 0.5\n");

		CHECK(Compile().isFromCache);
		CHECK(Compile(L"Own.hlsl").bytecode == engineOnly.bytecode);
	}

	TEST_CASE("A file which now replaces an include is noticed by the cache")
	{
		const Folders folders;
		folders.AddApplicationFolder(Order::BeforeEngine);

		const CompiledShader first = Compile();
		CHECK(Compile().isFromCache);

		// included by an include of the engine, which lies in another folder
		folders.Write("app/Value.hlsli", "#define VALUE 0.5\n");
		const CompiledShader replaced = Compile();

		CHECK_FALSE(replaced.isFromCache);
		CHECK(replaced.bytecode != first.bytecode);
		CHECK(Compile().isFromCache);

		std::filesystem::remove(folders.root / "app" / "Value.hlsli");
		const CompiledShader restored = Compile();

		CHECK_FALSE(restored.isFromCache);
		CHECK(restored.bytecode == first.bytecode);
	}
}
