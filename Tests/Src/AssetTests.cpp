#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Assets/AssetList.h"
#include "Assets/AudioFile.h"
#include "Error/ErrorHandler.h"
#include "System/ContentPaths.h"
#include "System/JobSystem.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <unordered_set>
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
				("TeleiosAssets_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));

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
		std::ofstream(path, std::ios::binary) << text;
	}

	std::vector<std::byte> ToBytes(const std::string& text)
	{
		const auto bytes = std::as_bytes(std::span(text));
		return { bytes.begin(), bytes.end() };
	}

	// overwrites bytes of a file
	template<class T>
	void Patch(const std::filesystem::path& path, std::streamoff offset, T value)
	{
		std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
		file.seekp(offset);
		file.write(reinterpret_cast<const char*>(&value), sizeof(value));
	}

	const std::string firstId = "00000000000000a1";
	const std::string secondId = "00000000000000b2";

	std::string Line(const std::string& path, const std::string& id, const std::string& type, const std::string& settings = "")
	{
		return path + '\t' + id + '\t' + type + (settings.empty() ? "" : '\t' + settings) + '\n';
	}

	AssetInfo MakeInfo(std::uint64_t id, AssetType type, const std::string& path, AssetSettings settings = {})
	{
		AssetInfo info;
		info.id = AssetId(id);
		info.type = type;
		info.path = path;
		info.settings = std::move(settings);
		info.fileName = info.id.ToString();
		info.size = id * 10;

		return info;
	}
}

TEST_SUITE("Assets")
{
	TEST_CASE("Ids are written as 16 lower case hexadecimal digits")
	{
		CHECK(AssetId().ToString() == "0000000000000000");
		CHECK_FALSE(AssetId().IsValid());
		CHECK(AssetId(0x0123456789abcdefull).ToString() == "0123456789abcdef");
		CHECK(AssetId::FromString("0123456789abcdef") == AssetId(0x0123456789abcdefull));
		CHECK(AssetId::FromString("ffffffffffffffff") == AssetId(std::numeric_limits<std::uint64_t>::max()));
		CHECK(AssetId(1) < AssetId(2));

		for (const char* wrong : { "", "0123456789abcde", "0123456789abcdef0", "0123456789ABCDEF", "0x23456789abcdef", " 123456789abcdef", "0123456789abcdeg" })
			CHECK_FALSE(AssetId::FromString(wrong).has_value());

		std::unordered_set<AssetId> ids;

		for (int i = 0; i < 1000; i++)
		{
			const AssetId id = AssetId::Create();

			CHECK(id.IsValid());
			ids.insert(id);
		}

		CHECK(ids.size() == 1000);
	}

	TEST_CASE("Types have names and fixed numbers")
	{
		std::uint32_t number = 1;

		for (const char* name : { "model", "texture", "audio", "scene", "prefab", "data" })
		{
			const std::optional<AssetType> type = FindAssetType(name);

			REQUIRE(type.has_value());
			CHECK(static_cast<std::uint32_t>(*type) == number++);
			CHECK(GetAssetTypeName(*type) == name);
		}

		CHECK_FALSE(FindAssetType("Model").has_value());
		CHECK(GetAssetTypeName(AssetIndex::containerType).empty());
	}

	TEST_CASE("The list is sorted and its text is stable")
	{
		const std::string header = "# assets of the game\n\n# second comment\n";
		const std::string sorted =
			header +
			Line("Assets/Images/brickwall.jpg", "0000000000000003", "texture") +
			Line("Assets/Images/brickwall.jpg", "0000000000000002", "texture", "srgb=false") +
			Line("Assets/Images/brickwall.jpg", "0000000000000001", "data") +
			Line("Assets/Models/a b.gltf", "0000000000000004", "model", "note=a=b\tscale=2");

		const std::string shuffled =
			header +
			Line("Assets\\Models\\a b.gltf", "0000000000000004", "model", "scale=2\tnote=a=b") +
			"# a comment further down is dropped\n" +
			Line("Assets/Images/brickwall.jpg", "0000000000000001", "data") +
			"\n" +
			Line("Assets/Images/brickwall.jpg", "0000000000000002", "texture", "srgb=false") +
			Line("Assets/Images/brickwall.jpg", "0000000000000003", "texture");

		// texture is 2 and data is 6
		const AssetList list = AssetList::Parse(shuffled);

		CHECK(list.ToText() == sorted);
		CHECK(AssetList::Parse(sorted).ToText() == sorted);

		std::string windowsText;

		for (const char character : sorted)
			windowsText += character == '\n' ? std::string("\r\n") : std::string(1, character);

		CHECK(AssetList::Parse(windowsText).ToText() == sorted);
		CHECK(AssetList::Parse("\xEF\xBB\xBF" + sorted).ToText() == sorted);

		// without a line break at the end
		CHECK(AssetList::Parse(sorted.substr(0, sorted.size() - 1)).ToText() == sorted);
		CHECK(AssetList::Parse("").ToText().empty());
	}

	TEST_CASE("Assets are added, found and removed")
	{
		AssetList list;

		const AssetId color = list.Add("Assets\\Images\\Wall.png", AssetType::Texture);
		const AssetId data = list.Add("Assets/Images/Wall.png", AssetType::Texture, { { "srgb", "false" } });
		const AssetId model = list.Add("Assets/Models/x.gltf", AssetType::Model);

		REQUIRE(list.GetEntries().size() == 3);
		CHECK(list.GetEntries()[0].path == "Assets/Images/Wall.png");

		REQUIRE(list.Find("assets/images/wall.PNG", AssetType::Texture) != nullptr);
		CHECK(list.Find("assets/images/wall.PNG", AssetType::Texture)->id == color);
		CHECK(list.Find("Assets/Images/Wall.png", AssetType::Texture, { { "srgb", "false" } })->id == data);
		CHECK(list.Find("Assets/Images/Wall.png", AssetType::Model) == nullptr);
		CHECK(list.Find("Assets/Images/Wall.png", AssetType::Texture, { { "srgb", "true" } }) == nullptr);
		CHECK(list.Find(model)->path == "Assets/Models/x.gltf");
		CHECK(list.Find(AssetId()) == nullptr);

		CHECK_THROWS_AS(list.Add("ASSETS/images/wall.png", AssetType::Texture), ErrorHandler::InternalException);
		CHECK_THROWS_AS(list.Add({ "Assets/other.png", color, AssetType::Texture, {} }), ErrorHandler::InternalException);
		CHECK_THROWS_AS(list.Add({ "Assets/other.png", AssetId(), AssetType::Texture, {} }), ErrorHandler::InternalException);
		CHECK_THROWS_AS(list.Add("../other.png", AssetType::Texture), ErrorHandler::InternalException);
		CHECK_THROWS_AS(list.Add("other.png", AssetType::Texture, { { "a=b", "c" } }), ErrorHandler::InternalException);
		CHECK_THROWS_AS(list.Add("other.png", AssetType::Texture, { { "a", "c\td" } }), ErrorHandler::InternalException);

		CHECK(list.Remove(data));
		CHECK_FALSE(list.Remove(data));
		CHECK(list.GetEntries().size() == 2);
	}

	TEST_CASE("Errors of the list name the line")
	{
		struct Wrong
		{
			std::string line;
			const char* reason;
		};

		const Wrong wrongLines[] = {
			{ "a.png", "separated by tabs" },
			{ "a.png " + firstId + " texture", "separated by tabs" },
			{ Line("a.png", "123", "texture"), "wrong id" },
			{ Line("a.png", "00000000000000A1", "texture"), "wrong id" },
			{ Line("a.png", "0000000000000000", "texture"), "id is 0" },
			{ Line("a.png", secondId, "picture"), "unknown type" },
			{ Line("a.png", secondId, "texture", "srgb"), "has no =" },
			{ Line("a.png", secondId, "texture", "a=1\ta=2"), "is there twice" },
			{ Line("a.png", secondId, "texture", "=1"), "wrong name" },
			{ Line("a.png", secondId, "texture") + "\t", "" },
			{ Line("b.png", firstId, "texture"), "is used twice" },
			{ Line("FIRST.png", secondId, "texture"), "same type and settings" },
			{ Line("/a.png", secondId, "texture"), "absolute" },
			{ Line("C:/a.png", secondId, "texture"), "absolute" },
			{ Line("\\\\server\\a.png", secondId, "texture"), "absolute" },
			{ Line("Assets/../a.png", secondId, "texture"), "contains .." },
			{ Line("Assets//a.png", secondId, "texture"), "empty part" },
			{ Line("", secondId, "texture"), "path is empty" },
			{ "<<<<<<< HEAD", "conflict of git" },
			{ "=======", "conflict of git" },
			{ ">>>>>>> other", "conflict of git" },
			{ "||||||| base", "conflict of git" }
		};

		for (const Wrong& wrong : wrongLines)
		{
			CAPTURE(wrong.line);

			const std::string text = "# comment\n" + Line("first.png", firstId, "texture") + wrong.line;
			std::string message;

			try
			{
				AssetList::Parse(text);
			}
			catch (const ErrorHandler::InternalException& exception)
			{
				message = exception.GetErrorString();
			}

			// the line with a trailing tab is the one after the good line it holds
			const std::string line = wrong.line.ends_with("\t") ? "line 4" : "line 3";

			CHECK(message.find(line) != std::string::npos);
			CHECK(message.find(wrong.reason) != std::string::npos);
		}
	}

	TEST_CASE("Lines which are added in different places merge")
	{
		const std::string a = Line("Assets/a.png", "000000000000000a", "texture");
		const std::string b = Line("Assets/b.png", "000000000000000b", "texture");
		const std::string c = Line("Assets/c.png", "000000000000000c", "texture");
		const std::string d = Line("Assets/d.png", "000000000000000d", "texture");
		const std::string e = Line("Assets/e.png", "000000000000000e", "texture");

		AssetList ours = AssetList::Parse(a + c + e);
		ours.Add({ "Assets/b.png", AssetId(0xb), AssetType::Texture, {} });

		AssetList theirs = AssetList::Parse(a + c + e);
		theirs.Add({ "Assets/d.png", AssetId(0xd), AssetType::Texture, {} });

		// each side only inserted its own line, so a merge of text takes both
		CHECK(ours.ToText() == a + b + c + e);
		CHECK(theirs.ToText() == a + c + d + e);

		const std::string merged = a + b + c + d + e;
		CHECK(AssetList::Parse(merged).ToText() == merged);
	}

	TEST_CASE("The list is only written when it changes")
	{
		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "Assets" / "AssetList.txt";

		CHECK_THROWS_AS(AssetList::Load(path), ErrorHandler::InternalException);

		AssetList list;
		list.Add("Assets/a.png", AssetType::Texture);

		CHECK(list.Save(path));
		CHECK(AssetFile::ReadText(path) == list.ToText());
		CHECK_FALSE(list.Save(path));
		CHECK(AssetList::Load(path).ToText() == list.ToText());

		// a checkout with CRLF is the same list
		std::string windowsText = list.ToText();
		windowsText.insert(windowsText.size() - 1, "\r");
		WriteText(path, windowsText);

		CHECK_FALSE(list.Save(path));
		CHECK(AssetFile::ReadText(path) == windowsText);

		list.Add("Assets/b.png", AssetType::Texture);
		CHECK(list.Save(path));

		// no temporary file is left
		size_t fileCount = 0;

		for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(path.parent_path()))
			fileCount++;

		CHECK(fileCount == 1);
	}

	TEST_CASE("The hash is XXH64")
	{
		const auto hash = [](const std::string& text) { return AssetFile::Hash(ToBytes(text)); };

		CHECK(hash("") == 0xef46db3751d8e999ull);
		CHECK(hash("a") == 0xd24ec4f1a98c6e5bull);
		CHECK(hash("abc") == 0x44bc2cf5ad770999ull);
		CHECK(hash("message digest") == 0x066ed728fceeb3beull);
		CHECK(hash("abcdefghijklmnopqrstuvwxyz") == 0xcfe1f278fa89835cull);
		CHECK(hash("Nobody inspects the spammish repetition") == 0xfbcea83c8a378bf1ull);
		CHECK(hash("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") == 0xaaa46907d3047814ull);
		CHECK(hash("12345678901234567890123456789012345678901234567890123456789012345678901234567890") == 0xe04a477f19ee145dull);
	}

	TEST_CASE("Content comes back from its container")
	{
		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "file";

		for (const size_t size : { size_t(0), size_t(1), size_t(5 * 1024 * 1024 + 3) })
		{
			std::vector<std::byte> content(size);

			for (size_t i = 0; i < size; i++)
				content[i] = static_cast<std::byte>(i * 7 + i / 251);

			// also over the file of the last round
			AssetFile::Write(path, AssetType::Model, 3, content);

			CHECK(std::filesystem::file_size(path) == AssetFile::headerSize + size);
			CHECK(AssetFile::Read(path, AssetType::Model, 3) == content);
		}
	}

	TEST_CASE("A damaged container is refused with its name and the reason")
	{
		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "damaged";

		const auto write = [&path]() { AssetFile::Write(path, AssetType::Audio, 2, ToBytes("some content of a file")); };

		const auto checkRefused = [&path](const char* reason)
			{
				std::string message;

				try
				{
					AssetFile::Read(path, AssetType::Audio, 2);
				}
				catch (const ErrorHandler::InternalException& exception)
				{
					message = exception.GetErrorString();
				}

				CAPTURE(message);
				CHECK(message.find("damaged: ") != std::string::npos);
				CHECK(message.find(reason) != std::string::npos);
			};

		checkRefused("missing");

		write();
		std::filesystem::resize_file(path, AssetFile::headerSize - 1);
		checkRefused("too short");

		write();
		Patch(path, 0, std::uint32_t(0));
		checkRefused("not an imported file");

		write();
		Patch(path, 4, AssetFile::containerVersion + 1);
		checkRefused("container version");

		write();
		Patch(path, 8, static_cast<std::uint32_t>(AssetType::Model));
		checkRefused("asset type");

		write();
		Patch(path, 12, std::uint32_t(1));
		checkRefused("import it again");

		// must not be allocated
		write();
		Patch(path, 16, std::numeric_limits<std::uint64_t>::max());
		checkRefused("size of the content");

		write();
		std::filesystem::resize_file(path, std::filesystem::file_size(path) - 1);
		checkRefused("size of the content");

		write();
		std::filesystem::resize_file(path, std::filesystem::file_size(path) + 1);
		checkRefused("size of the content");

		write();
		Patch(path, 24, std::uint64_t(0));
		checkRefused("hash");

		write();
		Patch(path, AssetFile::headerSize + 3, 'X');
		checkRefused("hash");
	}

	TEST_CASE("The library finds and loads what the index lists")
	{
		const TemporaryFolder folder;

		const std::vector<AssetInfo> assets = {
			MakeInfo(3, AssetType::Texture, "Assets/Images/Wall.png"),
			MakeInfo(1, AssetType::Texture, "Assets/Images/Wall.png", { { "srgb", "false" } }),
			MakeInfo(2, AssetType::Data, "Assets/Images/Wall.png")
		};

		AssetIndex::Save(folder.path, assets);

		for (const AssetInfo& info : assets)
			AssetFile::Write(folder.path / info.fileName, info.type, 1, ToBytes("content of " + info.fileName));

		const AssetLibrary library(folder.path);

		CHECK(library.Find("Assets/Images/Wall.png", AssetType::Texture) == AssetId(3));
		CHECK(library.Find("assets\\IMAGES\\wall.png", AssetType::Texture) == AssetId(3));
		CHECK(library.Find("Assets/Images/Wall.png", AssetType::Texture, { { "srgb", "false" } }) == AssetId(1));
		CHECK(library.Find("Assets/Images/Wall.png", AssetType::Data) == AssetId(2));
		CHECK_FALSE(library.Find("Assets/Images/Wall.png", AssetType::Model).IsValid());
		CHECK_FALSE(library.Find("Assets/Images/Floor.png", AssetType::Texture).IsValid());

		const AssetInfo* info = library.GetInfo(AssetId(1));

		REQUIRE(info != nullptr);
		CHECK(info->type == AssetType::Texture);
		CHECK(info->path == "Assets/Images/Wall.png");
		CHECK(info->settings == AssetSettings{ { "srgb", "false" } });
		CHECK(info->fileName == "0000000000000001");
		CHECK(info->size == 10);
		CHECK(library.GetInfo(AssetId(4)) == nullptr);

		CHECK(library.Load(AssetId(2), AssetType::Data, 1) == ToBytes("content of 0000000000000002"));
		CHECK_THROWS_AS(library.Load(AssetId(4), AssetType::Data, 1), ErrorHandler::InternalException);
		CHECK_THROWS_AS(library.Load(AssetId(2), AssetType::Texture, 1), ErrorHandler::InternalException);
		CHECK_THROWS_AS(library.Load(AssetId(2), AssetType::Data, 2), ErrorHandler::InternalException);

		JobSystem jobs(4);
		std::atomic<size_t> goodCount = 0;

		jobs.ParallelFor(200, 1, [&](size_t begin, size_t end)
			{
				for (size_t i = begin; i < end; i++)
				{
					const AssetInfo& asset = assets[i % assets.size()];
					const AssetId id = library.Find(asset.path, asset.type, asset.settings);

					if (id == asset.id && library.Load(id, asset.type, 1) == ToBytes("content of " + asset.fileName))
						goodCount++;
				}
			});

		CHECK(goodCount == 200);
	}

	TEST_CASE("The library finds paths with . and ..")
	{
		const TemporaryFolder folder;

		const AssetInfo assets[] = { MakeInfo(1, AssetType::Data, "Assets/Models/a.data") };
		AssetIndex::Save(folder.path, assets);

		const AssetLibrary library(folder.path);

		CHECK(library.Find("Assets/Images/../Models/a.data", AssetType::Data) == AssetId(1));
		CHECK(library.Find("./Assets/./Models\\a.data", AssetType::Data) == AssetId(1));
		CHECK(library.Find("Assets\\Models\\sub\\..\\a.data", AssetType::Data) == AssetId(1));
		CHECK_FALSE(library.Find("../Assets/Models/a.data", AssetType::Data).IsValid());
	}

	TEST_CASE("An asset which is not listed gives an error which tells how to add it")
	{
		std::string message;

		try
		{
			(void)AssetLibrary::GetShared().Require("Assets/NoSuchImage.png", AssetType::Texture, { { "usage", "data" } });
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			message = exception.GetErrorString();
		}

		CHECK(message.find("Assets/NoSuchImage.png") != std::string::npos);
		CHECK(message.find("AssetImporter add \"Assets/NoSuchImage.png\" usage=data") != std::string::npos);
	}

	TEST_CASE("A missing or wrong index is refused")
	{
		const TemporaryFolder folder;

		std::string message;

		try
		{
			const AssetLibrary library(folder.path);
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			message = exception.GetErrorString();
		}

		CHECK(message.find("the assets have to be imported") != std::string::npos);

		AssetInfo info = MakeInfo(1, AssetType::Data, "Assets/a.data");

		for (const char* name : { "", "..", "../outside", "folder/file", "folder\\file", "C:file" })
		{
			CAPTURE(name);
			info.fileName = name;

			CHECK_FALSE(AssetIndex::IsValidFileName(name));
			CHECK_THROWS_AS(AssetIndex::Save(folder.path, std::span(&info, 1)), ErrorHandler::InternalException);
		}

		// an index which was changed by hand: the name is replaced by one of the same length
		info.fileName = "xx_outside";
		AssetIndex::Save(folder.path, std::span(&info, 1));

		const std::filesystem::path path = folder.path / AssetIndex::fileName;
		std::vector<std::byte> content = AssetFile::Read(path, AssetIndex::containerType, AssetIndex::version);
		const std::vector<std::byte> name = ToBytes(info.fileName);
		const auto position = std::search(content.begin(), content.end(), name.begin(), name.end());

		REQUIRE(position != content.end());
		std::copy_n(ToBytes("../outside").begin(), name.size(), position);
		AssetFile::Write(path, AssetIndex::containerType, AssetIndex::version, content);

		CHECK_THROWS_AS(AssetIndex::Load(folder.path), ErrorHandler::InternalException);

		// two entries with one id
		const AssetInfo twice[] = { MakeInfo(1, AssetType::Data, "a"), MakeInfo(1, AssetType::Data, "b") };
		AssetIndex::Save(folder.path, twice);

		CHECK_THROWS_AS(AssetLibrary{ folder.path }, ErrorHandler::InternalException);
	}

	TEST_CASE("The content of a file is found without reading it")
	{
		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "file";

		AssetFile::Write(path, AssetType::Audio, 2, ToBytes("0123456789"));

		const AssetFile::ContentRange range = AssetFile::FindContent(path, AssetType::Audio, 2);
		CHECK(range.offset == AssetFile::headerSize);
		CHECK(range.size == 10);

		// the hash is not checked, everything else of the header is
		Patch(path, AssetFile::headerSize, 'X');
		CHECK(AssetFile::FindContent(path, AssetType::Audio, 2).size == 10);
		CHECK_THROWS_AS(AssetFile::FindContent(path, AssetType::Model, 2), ErrorHandler::InternalException);
		CHECK_THROWS_AS(AssetFile::FindContent(path, AssetType::Audio, 3), ErrorHandler::InternalException);

		std::filesystem::resize_file(path, std::filesystem::file_size(path) - 1);
		CHECK_THROWS_AS(AssetFile::FindContent(path, AssetType::Audio, 2), ErrorHandler::InternalException);

		CHECK_THROWS_AS(AssetFile::FindContent(folder.path / "missing", AssetType::Audio, 2), ErrorHandler::InternalException);
	}

	TEST_CASE("A section of a file shows only its part")
	{
		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "file";

		WriteText(path, "before0123456789after");

		AssetFile::Section section(path, 6, 10);
		CHECK(section.GetSize() == 10);
		CHECK(section.Tell() == 0);

		std::vector<std::byte> buffer(4);
		CHECK(section.Read(buffer) == 4);
		CHECK(buffer == ToBytes("0123"));
		CHECK(section.Tell() == 4);

		// ends with the part
		buffer.resize(100);
		CHECK(section.Read(buffer) == 6);
		buffer.resize(6);
		CHECK(buffer == ToBytes("456789"));
		CHECK(section.Read(buffer) == 0);

		CHECK(section.Seek(8));
		CHECK(section.Read(buffer) == 2);
		CHECK(buffer[0] == std::byte{ '8' });

		CHECK(section.Seek(3));
		CHECK_FALSE(section.Seek(11));
		CHECK(section.Tell() == 3);

		CHECK(section.Seek(10));
		CHECK(section.Read(buffer) == 0);

		CHECK(section.Seek(0));
		CHECK(section.Read(buffer) == 6);
		CHECK(buffer == ToBytes("012345"));

		CHECK_THROWS_AS(AssetFile::Section(path, 6, 100), ErrorHandler::InternalException);
		CHECK_THROWS_AS(AssetFile::Section(path, 100, 0), ErrorHandler::InternalException);
		CHECK_THROWS_AS(AssetFile::Section(folder.path / "missing", 0, 0), ErrorHandler::InternalException);
	}

	TEST_CASE("Audio content comes back and its source can be read from the file")
	{
		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "sound";

		const AudioContent audio = { { 2, 44100, 123456789012ull }, ToBytes("the bytes of a sound file") };
		const std::vector<std::byte> content = AudioFile::Write(audio);

		CHECK(content.size() == AudioFile::headerSize + audio.source.size());

		const AudioContent read = AudioFile::Read(content);
		CHECK(read.format.channelCount == 2);
		CHECK(read.format.sampleRate == 44100);
		CHECK(read.format.frameCount == 123456789012ull);
		CHECK(read.source == audio.source);

		AssetFile::Write(path, AssetType::Audio, AudioFile::version, content);

		const AudioSourceLocation location = AudioFile::Locate(path);
		CHECK(location.format.frameCount == read.format.frameCount);
		CHECK(location.offset == AssetFile::headerSize + AudioFile::headerSize);
		CHECK(location.size == audio.source.size());

		AssetFile::Section section(path, location.offset, location.size);
		std::vector<std::byte> source(audio.source.size() + 100);
		source.resize(section.Read(source));
		CHECK(source == audio.source);
	}

	TEST_CASE("Damaged audio content is refused")
	{
		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "sound";

		const AudioContent audio = { { 1, 48000, 10 }, ToBytes("source") };
		const std::vector<std::byte> content = AudioFile::Write(audio);

		const auto checkRefused = [&path](const std::vector<std::byte>& damaged, const char* reason)
			{
				std::string message;

				try
				{
					AudioFile::Read(damaged);
				}
				catch (const ErrorHandler::InternalException& exception)
				{
					message = exception.GetErrorString();
				}

				CAPTURE(message);
				CHECK(message.find(reason) != std::string::npos);

				AssetFile::Write(path, AssetType::Audio, AudioFile::version, damaged);
				CHECK_THROWS_AS(AudioFile::Locate(path), ErrorHandler::InternalException);
			};

		const auto patched = [&content](size_t offset, auto value)
			{
				std::vector<std::byte> result = content;
				std::memcpy(result.data() + offset, &value, sizeof(value));
				return result;
			};

		checkRefused(patched(0, std::uint32_t(0)), "channels");
		checkRefused(patched(0, std::uint32_t(9)), "channels");
		checkRefused(patched(4, std::uint32_t(999)), "sample rate");
		checkRefused(patched(4, std::uint32_t(384001)), "sample rate");
		checkRefused(patched(8, std::uint64_t(0)), "no samples");
		checkRefused(patched(16, std::uint64_t(0)), "empty");
		checkRefused(patched(16, std::uint64_t(5)), "size of the content");
		checkRefused(patched(16, std::numeric_limits<std::uint64_t>::max()), "size of the content");
		checkRefused({ content.begin(), content.begin() + AudioFile::headerSize - 1 }, "too short");
		checkRefused({ content.begin(), content.end() - 1 }, "size of the content");

		CHECK_THROWS_AS(AudioFile::Write({ { 0, 48000, 10 }, ToBytes("source") }), ErrorHandler::InternalException);
		CHECK_THROWS_AS(AudioFile::Write({ { 1, 48000, 10 }, {} }), ErrorHandler::InternalException);
	}

	TEST_CASE("The content folder can be set")
	{
		const std::string folder = ContentPaths::GetContentFolder();
#ifdef _DEBUG
		// set for the whole program, see ContentPathsTests.cpp
		CHECK(folder == "../Content/");
#else
		CHECK(folder == "Content/");
#endif

		ContentPaths::SetContentFolder("Somewhere/Else");
		CHECK(ContentPaths::GetContentFolder() == "Somewhere/Else/");

		ContentPaths::SetContentFolder(folder);
	}
}
