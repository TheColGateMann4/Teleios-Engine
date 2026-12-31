#include "ContentLock.h"
#include "Macros/ErrorMacros.h"

ContentLock::ContentLock(const std::filesystem::path& contentFolder, const std::function<void(const std::string&)>& log)
{
	std::filesystem::create_directories(contentFolder);

	// the file stays, only the lock on it counts
	m_file = CreateFileW((contentFolder / fileName).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
		nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

	THROW_INTERNAL_ERROR_IF(("Could not open the lock of " + contentFolder.string()).c_str(), m_file == INVALID_HANDLE_VALUE);

	OVERLAPPED range = {};

	if (LockFileEx(m_file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &range))
		return;

	if (GetLastError() == ERROR_LOCK_VIOLATION)
	{
		if (log)
			log("waiting for another import into " + contentFolder.string());

		if (LockFileEx(m_file, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &range))
			return;
	}

	CloseHandle(m_file);

	THROW_INTERNAL_ERROR(("Could not lock " + contentFolder.string()).c_str());
}

ContentLock::~ContentLock()
{
	// releases the lock
	CloseHandle(m_file);
}
