#pragma once
#include "Includes/CppIncludes.h"

#include <filesystem>
#include <functional>
#include <string>

// only one process at a time may import into a content folder. The lock is released by Windows when
// its process ends, also if it is killed
class ContentLock
{
public:
	static constexpr const char* fileName = "Import.lock";

public:
	// creates the folder. Waits for another holder, which log is told about
	ContentLock(const std::filesystem::path& contentFolder, const std::function<void(const std::string&)>& log);
	~ContentLock();

	ContentLock(const ContentLock&) = delete;
	ContentLock& operator=(const ContentLock&) = delete;

private:
	HANDLE m_file = INVALID_HANDLE_VALUE;
};
