#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>

enum class LogLevel
{
	Info,
	Warning,
	Error
};

// messages of the engine and the game. They always go to the debugger output, and to a file after Open
namespace Log
{
	struct Options
	{
		std::uint64_t sizeLimit = 64 * 1024 * 1024; // the file doesn't get bigger than this
	};

	// creates the folder and keeps the file of the last run as "<name>.previous<ext>". If the file is taken by another
	// running program, "<name>-2<ext>" up to "-9" is used. Closes the file which was open before.
	// Returns false if no file can be made, since a game must not fail because of its log
	bool Open(const std::filesystem::path& file, const Options& options = {}) noexcept;
	void Close() noexcept;

	// empty without an open file
	std::filesystem::path GetPath();

	// from any thread. Written at once, so that a crash loses nothing
	void Write(LogLevel level, std::string_view category, std::string_view text) noexcept;

	// for threads which may not wait or allocate, such as the audio thread. The message is only queued, and written by
	// Flush, which Write and Close do too. Long texts are cut, and messages which the full queue can't take are counted
	void WriteRealtime(LogLevel level, std::string_view category, std::string_view text) noexcept;

	// writes what is queued, costs next to nothing when there is nothing
	void Flush() noexcept;
}
