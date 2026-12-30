#include "Graphics/Bindables/TextureCache.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace
{
	struct TemporaryFolder
	{
		std::filesystem::path path;

		TemporaryFolder()
		{
			static std::atomic<unsigned int> counter = 0;

			path = std::filesystem::temp_directory_path() /
				("TeleiosTextureCache_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));

			std::filesystem::create_directories(path);
		}

		~TemporaryFolder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}
	};

	void WriteText(const std::filesystem::path& path, const std::string& text)
	{
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << text;
	}

	std::string ReadText(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	size_t CountFiles(const std::filesystem::path& folder, const std::string& extension)
	{
		size_t count = 0;

		for (const auto& entry : std::filesystem::directory_iterator(folder))
			if (entry.path().extension() == extension)
				count++;

		return count;
	}

	bool WriteAndCommit(const std::filesystem::path& entryPath, const std::string& text)
	{
		const std::filesystem::path temporaryPath = TextureCache::GetTemporaryPath(entryPath);
		WriteText(temporaryPath, text);

		return TextureCache::Commit(temporaryPath, entryPath);
	}

	void SetAge(const std::filesystem::path& path, std::chrono::hours age)
	{
		std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - age);
	}

	constexpr std::chrono::hours maxAge = std::chrono::hours(24 * 30);
	constexpr std::chrono::hours old = std::chrono::hours(24 * 60);
}

TEST_SUITE("TextureCache")
{
	TEST_CASE("entry path follows the source and the settings")
	{
		const TemporaryFolder folder;
		const std::filesystem::path cache = folder.path / "cache";
		const std::filesystem::path source = folder.path / "Models" / "car" / "paint.png";
		WriteText(source, "abc");

		const std::filesystem::path entry = TextureCache::GetEntryPath(cache, source, "a");

		CHECK(entry == TextureCache::GetEntryPath(cache, source, "a"));
		CHECK(entry.parent_path() == cache / "car");
		CHECK(entry.filename().string().starts_with("paint.png."));
		CHECK(entry.extension() == ".dds");
		CHECK(entry != TextureCache::GetEntryPath(cache, source, "b"));

		const auto writeTime = std::filesystem::last_write_time(source);

		WriteText(source, "abcd");
		std::filesystem::last_write_time(source, writeTime);
		const std::filesystem::path resizedEntry = TextureCache::GetEntryPath(cache, source, "a");
		CHECK(resizedEntry != entry);

		std::filesystem::last_write_time(source, writeTime + std::chrono::hours(1));
		CHECK(TextureCache::GetEntryPath(cache, source, "a") != resizedEntry);

		CHECK_THROWS(TextureCache::GetEntryPath(cache, folder.path / "missing.png", "a"));
		CHECK_THROWS(TextureCache::GetEntryPath(cache, folder.path, "a"));
	}

	TEST_CASE("same file name in different folders does not collide")
	{
		const TemporaryFolder folder;
		const std::filesystem::path first = folder.path / "first" / "paint.png";
		const std::filesystem::path second = folder.path / "second" / "paint.png";
		WriteText(first, "abc");
		WriteText(second, "abc");
		std::filesystem::last_write_time(second, std::filesystem::last_write_time(first));

		CHECK(TextureCache::GetEntryPath(folder.path, first, "a") != TextureCache::GetEntryPath(folder.path, second, "a"));
	}

	TEST_CASE("commit creates the entry and removes only outdated ones")
	{
		const TemporaryFolder folder;
		const std::filesystem::path cache = folder.path / "cache";
		const std::filesystem::path source = folder.path / "paint.png";
		WriteText(source, "abc");
		std::filesystem::create_directories(cache);

		const std::filesystem::path oldEntry = TextureCache::GetEntryPath(cache, source, "a");
		const std::filesystem::path otherSettings = TextureCache::GetEntryPath(cache, source, "b");
		REQUIRE(WriteAndCommit(oldEntry, "old"));
		REQUIRE(WriteAndCommit(otherSettings, "other"));

		// look alike, but are not entries of this texture
		const std::string oldName = oldEntry.filename().string();
		const std::string prefix = oldName.substr(0, oldName.size() - 20);
		const std::filesystem::path unrelated[] = {
			cache / "paint.dds",
			cache / (prefix + "not-a-hash-value.dds"),
			cache / (prefix + "0123456789abcdef.txt"),
		};
		for (const auto& path : unrelated)
			WriteText(path, "keep");

		WriteText(source, "changed");
		const std::filesystem::path newEntry = TextureCache::GetEntryPath(cache, source, "a");
		REQUIRE(WriteAndCommit(newEntry, "new"));

		CHECK(ReadText(newEntry) == "new");
		CHECK_FALSE(std::filesystem::exists(oldEntry));
		CHECK(std::filesystem::exists(otherSettings));
		for (const auto& path : unrelated)
			CHECK(std::filesystem::exists(path));
		CHECK(CountFiles(cache, ".tmp") == 0);
	}

	TEST_CASE("commit while the entry is being read")
	{
		const TemporaryFolder folder;
		const std::filesystem::path entry = folder.path / "paint.png.0000000000000000.1111111111111111.dds";
		REQUIRE(WriteAndCommit(entry, "content"));

		{
			// does not share delete access, so the entry can't be replaced
			const std::ifstream reader(entry, std::ios::binary);
			REQUIRE(reader.is_open());

			bool committed = false;
			CHECK_NOTHROW(committed = WriteAndCommit(entry, "content"));
			CHECK(committed);
		}

		CHECK(ReadText(entry) == "content");
		CHECK(CountFiles(folder.path, ".tmp") == 0);
	}

	TEST_CASE("several threads commit the same entry")
	{
		const TemporaryFolder folder;
		const std::filesystem::path entry = folder.path / "paint.png.0000000000000000.1111111111111111.dds";
		const std::string content(64 * 1024, 'x');

		std::atomic<int> failures = 0;
		{
			std::vector<std::jthread> threads;

			for (int i = 0; i < 8; i++)
				threads.emplace_back([&]
					{
						for (int repeat = 0; repeat < 20; repeat++)
							if (!WriteAndCommit(entry, content))
								failures++;
					});
		}

		CHECK(failures == 0);
		CHECK(ReadText(entry) == content);
		CHECK(CountFiles(folder.path, ".dds") == 1);
		CHECK(CountFiles(folder.path, ".tmp") == 0);
	}

	TEST_CASE("unused entries and left temporary files are removed")
	{
		const TemporaryFolder folder;
		const std::filesystem::path cache = folder.path / "cache";
		const std::string name = "paint.png.0123456789abcdef.0123456789abcdef.dds";

		const std::filesystem::path unused = cache / "car" / "wheel" / name;
		const std::filesystem::path recent = cache / name;
		const std::filesystem::path marked = cache / "ship" / name;
		const std::filesystem::path oldTemporary = TextureCache::GetTemporaryPath(recent);
		const std::filesystem::path freshTemporary = TextureCache::GetTemporaryPath(recent);

		const std::filesystem::path foreign[] = {
			cache / "readme.txt",
			cache / "brickwall.dds",
			cache / "a.b.dds",
			cache / "other" / "data.tmp",
		};

		for (const auto& path : { unused, recent, marked, oldTemporary, freshTemporary })
			WriteText(path, "content");
		for (const auto& path : foreign)
		{
			WriteText(path, "keep");
			SetAge(path, old);
		}

		SetAge(unused, old);
		SetAge(recent, std::chrono::hours(24 * 10));
		SetAge(marked, old);
		SetAge(oldTemporary, std::chrono::hours(48));

		TextureCache::MarkUsed(marked);
		TextureCache::RemoveUnused(cache, maxAge);

		CHECK_FALSE(std::filesystem::exists(cache / "car"));
		CHECK(std::filesystem::exists(recent));
		CHECK(std::filesystem::exists(marked));
		CHECK_FALSE(std::filesystem::exists(oldTemporary));
		CHECK(std::filesystem::exists(freshTemporary));
		for (const auto& path : foreign)
			CHECK(std::filesystem::exists(path));
	}

	TEST_CASE("removing unused entries never throws")
	{
		const TemporaryFolder folder;
		const std::filesystem::path entry = folder.path / "paint.png.0123456789abcdef.0123456789abcdef.dds";
		WriteText(entry, "content");
		SetAge(entry, old);

		{
			const std::ifstream reader(entry, std::ios::binary);
			REQUIRE(reader.is_open());

			CHECK_NOTHROW(TextureCache::RemoveUnused(folder.path, maxAge));
		}

		CHECK_NOTHROW(TextureCache::RemoveUnused(folder.path / "missing", maxAge));
		CHECK_NOTHROW(TextureCache::MarkUsed(folder.path / "missing.dds"));
	}
}
