// the log file, its limits, and what the engine writes into it
#include "System/Log.h"
#include "System/JobSystem.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Includes/CppIncludes.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <format>
#include <fstream>
#include <process.h>
#include <regex>
#include <sstream>
#include <thread>

namespace
{
	namespace fs = std::filesystem;

	constexpr const char* timePattern = R"(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3} )";

	// a folder of its own, the log is closed and the folder removed at the end, also when a check fails
	struct TestFolder
	{
		TestFolder()
		{
			static int counter = 0;
			path = fs::temp_directory_path() / std::format("TeleiosLog-{}-{}", _getpid(), counter++);
			fs::remove_all(path);
		}

		~TestFolder()
		{
			Log::Close();

			std::error_code error;
			fs::remove_all(path, error);
		}

		fs::path path;
	};

	std::string ReadText(const fs::path& file)
	{
		std::ifstream stream(file, std::ios::binary);
		std::ostringstream text;
		text << stream.rdbuf();

		return text.str();
	}

	std::vector<std::string> ReadLines(const fs::path& file)
	{
		std::istringstream stream(ReadText(file));
		std::vector<std::string> lines;

		for (std::string line; std::getline(stream, line);)
			lines.push_back(line);

		return lines;
	}

	// what follows the time of a line
	std::string WithoutTime(const std::string& line)
	{
		CHECK(std::regex_search(line, std::regex("^" + std::string(timePattern))));

		return line.size() > 24 ? line.substr(24) : std::string();
	}

	HANDLE OpenFile(const fs::path& file, DWORD access, DWORD share, DWORD disposition)
	{
		return CreateFileW(file.c_str(), access, share, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
	}
}

TEST_SUITE("Log")
{
	TEST_CASE("Lines have time, level, category and text")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "deeper" / "game.log";

		REQUIRE(Log::Open(file));
		CHECK(Log::GetPath() == file);

		Log::Write(LogLevel::Info, "game", "first");
		Log::Write(LogLevel::Warning, "audio", "second \xC5\x82\xC3\xB3\n\n");
		Log::Write(LogLevel::Error, "jobs", "third\r\nmore\nand more\r\n");

		// others may read while it is open, but not write
		CHECK(ReadLines(file).size() == 5);
		CHECK(OpenFile(file, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING) == INVALID_HANDLE_VALUE);

		Log::Close();
		CHECK(Log::GetPath().empty());

		// without a file only the debugger gets it
		Log::Write(LogLevel::Info, "game", "after");

		const std::vector<std::string> lines = ReadLines(file);
		REQUIRE(lines.size() == 5);
		CHECK(WithoutTime(lines[0]) == "Info    [game] first");
		CHECK(WithoutTime(lines[1]) == "Warning [audio] second \xC5\x82\xC3\xB3");
		CHECK(WithoutTime(lines[2]) == "Error   [jobs] third");
		CHECK(lines[3] == "    more");
		CHECK(lines[4] == "    and more");
	}

	TEST_CASE("The file of the last run is kept")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		const fs::path previous = folder.path / "game.previous.log";

		for (const char* text : { "one", "two", "three" })
		{
			REQUIRE(Log::Open(file));
			Log::Write(LogLevel::Info, "game", text);
		}

		Log::Close();

		REQUIRE(ReadLines(file).size() == 1);
		REQUIRE(ReadLines(previous).size() == 1);
		CHECK(ReadText(file).ends_with("three\n"));
		CHECK(ReadText(previous).ends_with("two\n"));
	}

	TEST_CASE("A file which another program writes to is left alone")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		fs::create_directories(folder.path);

		// as the log of another running program holds its file
		std::vector<HANDLE> held = { OpenFile(file, GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS) };
		REQUIRE(held.back() != INVALID_HANDLE_VALUE);

		DWORD written = 0;
		WriteFile(held.back(), "theirs", 6, &written, nullptr);

		REQUIRE(Log::Open(file));
		CHECK(Log::GetPath() == folder.path / "game-2.log");
		Log::Write(LogLevel::Info, "game", "mine");
		Log::Close();

		CHECK(ReadText(file) == "theirs");
		CHECK(ReadText(folder.path / "game-2.log").ends_with("mine\n"));

		for (int number = 2; number <= 9; number++)
			held.push_back(OpenFile(folder.path / std::format("game-{}.log", number), GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS));

		CHECK_FALSE(Log::Open(file));

		for (const HANDLE handle : held)
			CloseHandle(handle);
	}

	TEST_CASE("A file which can't be made is not an error")
	{
		const TestFolder folder;
		fs::create_directories(folder.path);
		std::ofstream(folder.path / "blocker") << "a file, not a folder";

		bool isOpen = true;
		CHECK_NOTHROW(isOpen = Log::Open(folder.path / "blocker" / "game.log"));
		CHECK_FALSE(isOpen);
		CHECK(Log::GetPath().empty());

		// a folder in the place of the file stays where it is
		fs::create_directories(folder.path / "taken.log");
		CHECK_FALSE(Log::Open(folder.path / "taken.log"));
		CHECK(fs::is_directory(folder.path / "taken.log"));

		CHECK_NOTHROW(Log::Write(LogLevel::Error, "game", "still works"));
		CHECK_NOTHROW(Log::WriteRealtime(LogLevel::Error, "game", "still works"));
		CHECK_NOTHROW(Log::Flush());
	}

	TEST_CASE("Messages of many threads are not mixed")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		REQUIRE(Log::Open(file));

		constexpr int threadCount = 8;
		constexpr int messageCount = 500;

		{
			std::vector<std::jthread> threads;

			for (int thread = 0; thread < threadCount; thread++)
				threads.emplace_back([thread]()
					{
						for (int i = 0; i < messageCount; i++)
							Log::Write(LogLevel::Info, "game", std::format("thread {} message {} {}", thread, i, std::string(100, static_cast<char>('a' + thread))));
					});
		}

		Log::Close();

		const std::regex pattern(std::string(timePattern) + R"(Info    \[game\] thread (\d) message (\d+) ([a-h]{100}))");
		std::array<int, threadCount> next = {};
		int badLines = 0;

		for (const std::string& line : ReadLines(file))
		{
			std::smatch match;

			if (!std::regex_match(line, match, pattern))
			{
				badLines++;
				continue;
			}

			const size_t thread = std::stoul(match[1]);

			if (std::stoi(match[2]) != next[thread]++ || match[3] != std::string(100, static_cast<char>('a' + thread)))
				badLines++;
		}

		CHECK(badLines == 0);

		for (const int count : next)
			CHECK(count == messageCount);
	}

	TEST_CASE("Queued messages arrive whole and in order, or are counted as lost")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		REQUIRE(Log::Open(file));

		constexpr int threadCount = 8;
		constexpr int messageCount = 2000;

		{
			std::atomic<bool> isDone = false;

			std::jthread flusher([&isDone]()
				{
					while (!isDone)
						Log::Flush();
				});

			{
				std::vector<std::jthread> threads;

				for (int thread = 0; thread < threadCount; thread++)
					threads.emplace_back([thread]()
						{
							for (int i = 0; i < messageCount; i++)
							{
								Log::WriteRealtime(LogLevel::Warning, "audio", std::format("thread {} message {} {}", thread, i, std::string(200, static_cast<char>('a' + thread))));

								// half of the threads give the reader a chance, the other half fill the queue
								if (thread % 2 == 0 && i % 16 == 0)
									Sleep(1);
							}
						});
			}

			isDone = true;
		}

		Log::Close();

		const std::regex pattern(std::string(timePattern) + R"(Warning \[audio\] thread (\d) message (\d+) ([a-h]{200}))");
		const std::regex lostPattern(std::string(timePattern) + R"(Warning \[log\] (\d+) messages were lost, the queue was full)");
		std::array<int, threadCount> last;
		last.fill(-1);
		int arrived = 0;
		int lost = 0;
		int badLines = 0;

		for (const std::string& line : ReadLines(file))
		{
			std::smatch match;

			if (std::regex_match(line, match, pattern))
			{
				const size_t thread = std::stoul(match[1]);
				const int message = std::stoi(match[2]);

				if (message <= last[thread] || match[3] != std::string(200, static_cast<char>('a' + thread)))
					badLines++;

				last[thread] = message;
				arrived++;
			}
			else if (std::regex_match(line, match, lostPattern))
				lost += std::stoi(match[1]);
			else
				badLines++;
		}

		MESSAGE("arrived " << arrived << ", lost " << lost);
		CHECK(badLines == 0);
		CHECK(arrived + lost == threadCount * messageCount);
		CHECK(arrived >= 256);
	}

	TEST_CASE("A full queue counts what it can't take")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		REQUIRE(Log::Open(file));

		// twice, so that the second round reuses the entries
		for (int round = 0; round < 2; round++)
		{
			for (int i = 0; i < 300; i++)
				Log::WriteRealtime(LogLevel::Info, "audio", std::format("round {} message {}", round, i));

			// nothing is written before the flush
			CHECK(ReadLines(file).size() == static_cast<size_t>(round * 257));
			Log::Flush();
		}

		const std::vector<std::string> lines = ReadLines(file);
		REQUIRE(lines.size() == 2 * 257);
		CHECK(WithoutTime(lines[0]) == "Info    [audio] round 0 message 0");
		CHECK(WithoutTime(lines[255]) == "Info    [audio] round 0 message 255");
		CHECK(WithoutTime(lines[256]) == "Warning [log] 44 messages were lost, the queue was full");
		CHECK(WithoutTime(lines[257]) == "Info    [audio] round 1 message 0");
	}

	TEST_CASE("Queued messages come before later ones, and long ones are cut")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		REQUIRE(Log::Open(file));

		// 488 bytes are left for category and text, "audio" takes 5 of them, and the letter of 2 bytes doesn't fit anymore
		const std::string fits(482, 'x');
		Log::WriteRealtime(LogLevel::Info, "audio", fits + "\xC5\x82" + std::string(100, 'y'));
		Log::WriteRealtime(LogLevel::Info, std::string(100, 'c'), "short\n");
		Log::Write(LogLevel::Info, "game", "later");

		const std::vector<std::string> lines = ReadLines(file);
		REQUIRE(lines.size() == 3);
		CHECK(WithoutTime(lines[0]) == "Info    [audio] " + fits);
		CHECK(WithoutTime(lines[1]) == "Info    [" + std::string(31, 'c') + "] short");
		CHECK(WithoutTime(lines[2]) == "Info    [game] later");
	}

	TEST_CASE("A repeated message is counted")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		REQUIRE(Log::Open(file));

		for (int i = 0; i < 5; i++)
			Log::Write(LogLevel::Warning, "ui", "same\n");

		// another level or category is another message
		Log::Write(LogLevel::Error, "ui", "same");
		Log::Write(LogLevel::Error, "game", "same");

		for (int i = 0; i < 3; i++)
			Log::WriteRealtime(LogLevel::Error, "game", "same");

		Log::Close();

		const std::vector<std::string> lines = ReadLines(file);
		REQUIRE(lines.size() == 5);
		CHECK(WithoutTime(lines[0]) == "Warning [ui] same");
		CHECK(WithoutTime(lines[1]) == "Warning [ui] repeated 4 times");
		CHECK(WithoutTime(lines[2]) == "Error   [ui] same");
		CHECK(WithoutTime(lines[3]) == "Error   [game] same");
		CHECK(WithoutTime(lines[4]) == "Error   [game] repeated 3 times");

		// a new file starts without a last message
		REQUIRE(Log::Open(file));
		Log::Write(LogLevel::Error, "game", "same");
		CHECK(ReadLines(file).size() == 1);
	}

	TEST_CASE("The file stops at its size limit")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";

		Log::Options options;
		options.sizeLimit = 2000;
		REQUIRE(Log::Open(file, options));

		for (int i = 0; i < 200; i++)
			Log::Write(LogLevel::Info, "game", std::format("message {}", i));

		// neither a short one nor the count of repetitions comes after the end
		Log::Write(LogLevel::Info, "game", "a");
		Log::Write(LogLevel::Info, "game", "a");
		Log::Close();

		const std::vector<std::string> lines = ReadLines(file);
		REQUIRE(lines.size() > 10);
		CHECK(fs::file_size(file) <= options.sizeLimit);
		CHECK(WithoutTime(lines.back()) == "Warning [log] The log is full, nothing more is written to it");
		CHECK(ReadText(file).find("[game] a\n") == std::string::npos);
	}

	TEST_CASE("Errors of PhysX are logged")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		REQUIRE(Log::Open(file));

		const std::unique_ptr<PhysicsWorld> world = PhysicsWorld::Create(PhysicsWorldOptions());

		// a triangle without an area, which cooking reports
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsMeshShape>(std::vector<DirectX::XMFLOAT3>{ { 0, 0, 0 }, { 1, 0, 0 }, { 2, 0, 0 } }, std::vector<std::uint32_t>{ 0, 1, 2 });
		description.motionType = PhysicsMotionType::Static;
		CHECK_THROWS(world->CreateBody(description));

		Log::Close();

		const std::string text = ReadText(file);
		INFO(text);
		CHECK(std::regex_search(text, std::regex(std::string(timePattern) + R"((Warning|Error  ) \[PhysX\] .+ \[.+:\d+\])")));
	}

	TEST_CASE("A failed job which nobody looked at is logged")
	{
		const TestFolder folder;
		const fs::path file = folder.path / "game.log";
		REQUIRE(Log::Open(file));

		{
			JobSystem jobs(1);
			Job<void> job = jobs.Run([]() { throw std::runtime_error("the job broke"); });
			job.Wait();
		}

		const std::vector<std::string> lines = ReadLines(file);
		REQUIRE(lines.size() == 1);
		CHECK(WithoutTime(lines[0]) == "Error   [jobs] Job failed and nobody looked: the job broke");
	}
}
