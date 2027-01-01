#include "Log.h"

#include "Includes/CppIncludes.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <mutex>

namespace
{
	constexpr int maxNumberedFiles = 9;
	// room which is kept for the line which says that the file is full
	constexpr std::uint64_t fullLineRoom = 128;

	constexpr std::uint64_t queueCapacity = 256;
	constexpr size_t maxCategoryLength = 31;

	// one message which was queued by WriteRealtime
	struct Entry
	{
		Entry() = default;
		Entry(const Entry&) = delete;
		Entry& operator=(const Entry&) = delete;

		// the queue is a ring which is used in laps. In lap L the entry is free when turn is 2L, and holds a message
		// when it is 2L + 1. Zero is free in the first lap, so the queue needs no initialization at runtime
		std::atomic<std::uint64_t> turn;
		FILETIME time;
		LogLevel level;
		std::uint8_t categoryLength;
		std::uint16_t textLength;
		char characters[512 - 24]; // category, then text
	};

	static_assert(sizeof(Entry) == 512);

	constexpr size_t maxCharacters = sizeof(Entry::characters);

	// Writers take a position with head and may be many. There is one reader at a time, the one which holds the mutex.
	// Storing turn with release and loading it with acquire passes the content of the entry from the writer to the
	// reader, and the free entry back to the writer. head only hands out positions, so it needs no order of its own
	Entry s_queue[queueCapacity];
	std::atomic<std::uint64_t> s_head = 0;
	std::atomic<std::uint64_t> s_tail = 0; // changed by the reader only, atomic for the check of Flush
	std::atomic<std::uint64_t> s_lost = 0;

	struct Sink
	{
		Sink() = default;
		Sink(const Sink&) = delete;
		Sink& operator=(const Sink&) = delete;

		std::mutex mutex;
		HANDLE file = INVALID_HANDLE_VALUE;
		std::filesystem::path path;
		std::uint64_t size = 0;
		std::uint64_t sizeLimit = 0;
		bool isFull = false;

		// the message which was written last, to count its repetitions
		bool hasLast = false;
		LogLevel lastLevel = LogLevel::Info;
		std::string lastCategory;
		std::string lastText;
		std::uint64_t repeats = 0;
		FILETIME lastRepeatTime = {};
	};

	// never destroyed, since objects which are destroyed at the end of the program may still write
	Sink& GetSink()
	{
		static Sink* const pSink = new Sink;

		return *pSink;
	}

	FILETIME GetTime()
	{
		FILETIME time;
		GetSystemTimeAsFileTime(&time);

		return time;
	}

	std::string FormatLine(const FILETIME& time, LogLevel level, std::string_view category, std::string_view text)
	{
		SYSTEMTIME utc = {};
		SYSTEMTIME local = {};
		FileTimeToSystemTime(&time, &utc);
		SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local);

		const char* levelName = level == LogLevel::Error ? "Error" : level == LogLevel::Warning ? "Warning" : "Info";

		std::string line = std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03} {:<7} [{}] ",
			local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute, local.wSecond, local.wMilliseconds, levelName, category);

		// further lines of the text are indented, so that each message starts with its time
		for (const char character : text)
		{
			if (character == '\r')
				continue;

			line += character;

			if (character == '\n')
				line += "    ";
		}

		line += '\n';

		return line;
	}

	void WriteBytes(Sink& sink, std::string_view bytes)
	{
		DWORD written = 0;

		// one call for each message and no buffer here, so that a crash loses nothing
		if (WriteFile(sink.file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr))
			sink.size += written;
	}

	void WriteToFile(Sink& sink, const FILETIME& time, std::string_view line)
	{
		if (sink.isFull)
			return;

		if (sink.size + line.size() + fullLineRoom > sink.sizeLimit)
		{
			sink.isFull = true;
			WriteBytes(sink, FormatLine(time, LogLevel::Warning, "log", "The log is full, nothing more is written to it"));

			return;
		}

		WriteBytes(sink, line);
	}

	void WriteRepeats(Sink& sink)
	{
		if (sink.repeats == 0)
			return;

		const std::string text = std::format("repeated {} times", sink.repeats);
		sink.repeats = 0;

		WriteToFile(sink, sink.lastRepeatTime, FormatLine(sink.lastRepeatTime, sink.lastLevel, sink.lastCategory, text));
	}

	// the lock has to be held
	void Add(Sink& sink, const FILETIME& time, LogLevel level, std::string_view category, std::string_view text)
	{
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
			text.remove_suffix(1);

		const std::string line = FormatLine(time, level, category, text);

		OutputDebugStringA(line.c_str());

		if (sink.file == INVALID_HANDLE_VALUE)
			return;

		// a message which comes every frame must not fill the disk
		if (sink.hasLast && sink.lastLevel == level && sink.lastCategory == category && sink.lastText == text)
		{
			sink.repeats++;
			sink.lastRepeatTime = time;

			return;
		}

		WriteRepeats(sink);
		WriteToFile(sink, time, line);

		// not valid while one of the copies could throw
		sink.hasLast = false;
		sink.lastLevel = level;
		sink.lastCategory = category;
		sink.lastText = text;
		sink.hasLast = true;
	}

	// writes the queued messages, the lock has to be held
	void Drain(Sink& sink)
	{
		// only what is queued now, writers which don't stop can't keep the reader here
		const std::uint64_t end = s_head.load(std::memory_order_relaxed);

		for (std::uint64_t position = s_tail.load(std::memory_order_relaxed); position < end; position++)
		{
			Entry& entry = s_queue[position % queueCapacity];
			const std::uint64_t holdsMessage = position / queueCapacity * 2 + 1;

			// a writer has taken the position, but is not done yet. It is written by the next call
			if (entry.turn.load(std::memory_order_acquire) != holdsMessage)
				break;

			const FILETIME time = entry.time;
			const LogLevel level = entry.level;
			const size_t categoryLength = entry.categoryLength;
			const size_t textLength = entry.textLength;

			char characters[maxCharacters];
			std::memcpy(characters, entry.characters, categoryLength + textLength);

			// freed before anything which could throw
			entry.turn.store(holdsMessage + 1, std::memory_order_release);
			s_tail.store(position + 1, std::memory_order_relaxed);

			Add(sink, time, level, { characters, categoryLength }, { characters + categoryLength, textLength });
		}

		const std::uint64_t lost = s_lost.exchange(0, std::memory_order_relaxed);

		if (lost > 0)
			Add(sink, GetTime(), LogLevel::Warning, "log", std::format("{} messages were lost, the queue was full", lost));
	}

	// the lock has to be held
	void CloseFile(Sink& sink)
	{
		if (sink.file == INVALID_HANDLE_VALUE)
			return;

		WriteRepeats(sink);
		CloseHandle(sink.file);

		sink.file = INVALID_HANDLE_VALUE;
		sink.path.clear();
		sink.hasLast = false;
	}

	std::filesystem::path AddToName(const std::filesystem::path& file, const std::wstring& suffix)
	{
		std::filesystem::path name = file.stem();
		name += suffix;
		name += file.extension();

		return file.parent_path() / name;
	}

	// cuts at the start of a character of UTF-8
	std::string_view Cut(std::string_view text, size_t length)
	{
		if (text.size() <= length)
			return text;

		while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80)
			length--;

		return text.substr(0, length);
	}
}

bool Log::Open(const std::filesystem::path& file, const Options& options) noexcept
{
	try
	{
		Sink& sink = GetSink();
		const std::lock_guard lock(sink.mutex);

		Drain(sink);
		CloseFile(sink);

		std::error_code error;

		if (file.has_parent_path())
			std::filesystem::create_directories(file.parent_path(), error);

		for (int number = 1; number <= maxNumberedFiles; number++)
		{
			const std::filesystem::path candidate = number == 1 ? file : AddToName(file, L"-" + std::to_wstring(number));

			// fails for a file which another program writes to, since it doesn't share deletion
			if (std::filesystem::is_regular_file(candidate, error))
				MoveFileExW(candidate.c_str(), AddToName(candidate, L".previous").c_str(), MOVEFILE_REPLACE_EXISTING);

			const HANDLE handle = CreateFileW(candidate.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

			if (handle != INVALID_HANDLE_VALUE)
			{
				sink.file = handle;
				sink.path = candidate;
				sink.size = 0;
				sink.sizeLimit = options.sizeLimit;
				sink.isFull = false;

				return true;
			}

			if (GetLastError() != ERROR_SHARING_VIOLATION)
				break;
		}
	}
	catch (...)
	{
		OutputDebugStringA("Log: the file could not be opened\n");
	}

	return false;
}

void Log::Close() noexcept
{
	try
	{
		Sink& sink = GetSink();
		const std::lock_guard lock(sink.mutex);

		Drain(sink);
		CloseFile(sink);
	}
	catch (...)
	{
		OutputDebugStringA("Log: the file could not be closed\n");
	}
}

std::filesystem::path Log::GetPath()
{
	Sink& sink = GetSink();
	const std::lock_guard lock(sink.mutex);

	return sink.path;
}

void Log::Write(LogLevel level, std::string_view category, std::string_view text) noexcept
{
	try
	{
		Sink& sink = GetSink();
		const std::lock_guard lock(sink.mutex);

		// queued messages are older
		Drain(sink);
		Add(sink, GetTime(), level, category, text);
	}
	catch (...)
	{
		OutputDebugStringA("Log: a message could not be written\n");
	}
}

void Log::WriteRealtime(LogLevel level, std::string_view category, std::string_view text) noexcept
{
	category = Cut(category, maxCategoryLength);
	text = Cut(text, maxCharacters - category.size());

	std::uint64_t position = s_head.load(std::memory_order_relaxed);

	while (true)
	{
		Entry& entry = s_queue[position % queueCapacity];
		const std::uint64_t isFree = position / queueCapacity * 2;
		const std::uint64_t turn = entry.turn.load(std::memory_order_acquire);

		if (turn == isFree)
		{
			// on failure position gets the new head
			if (s_head.compare_exchange_weak(position, position + 1, std::memory_order_relaxed))
			{
				entry.time = GetTime();
				entry.level = level;
				entry.categoryLength = static_cast<std::uint8_t>(category.size());
				entry.textLength = static_cast<std::uint16_t>(text.size());
				std::copy(category.begin(), category.end(), entry.characters);
				std::copy(text.begin(), text.end(), entry.characters + category.size());

				entry.turn.store(isFree + 1, std::memory_order_release);
				return;
			}
		}
		// still holds the message of the lap before
		else if (turn < isFree)
		{
			s_lost.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		// another writer was faster
		else
		{
			position = s_head.load(std::memory_order_relaxed);
		}
	}
}

void Log::Flush() noexcept
{
	// without the lock, a message which is queued right now is written by the next call
	if (s_head.load(std::memory_order_relaxed) == s_tail.load(std::memory_order_relaxed) && s_lost.load(std::memory_order_relaxed) == 0)
		return;

	try
	{
		Sink& sink = GetSink();
		const std::lock_guard lock(sink.mutex);

		Drain(sink);
	}
	catch (...)
	{
		OutputDebugStringA("Log: queued messages could not be written\n");
	}
}
