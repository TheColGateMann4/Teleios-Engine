#include "EditorAutosave.h"

#include "Assets/AssetFile.h"
#include "Assets/DataFile.h"
#include "Scene/SceneFile.h"
#include "System/Log.h"

#include <algorithm>
#include <format>
#include <fstream>

namespace
{
	constexpr const wchar_t* copyExtension = L".autosave";
	constexpr const wchar_t* aboutExtension = L".txt";
	constexpr const wchar_t* lockExtension = L".lock";
	constexpr const wchar_t* worldExtension = L".world";
	constexpr std::string_view worldLine = "world\t"; // of the file about the copy

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	std::filesystem::path FromText(const std::string& text)
	{
		return std::filesystem::path(std::u8string(text.begin(), text.end()));
	}

	std::filesystem::path With(std::filesystem::path base, const wchar_t* extension)
	{
		base += extension;

		return base;
	}

	// no one else can open it while it is open, also not after the process is gone, which closes it
	HANDLE OpenLocked(const std::filesystem::path& path)
	{
		return CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	}

	void RemoveFiles(const std::filesystem::path& base)
	{
		std::error_code error;

		for (const wchar_t* extension : { copyExtension, aboutExtension, lockExtension, worldExtension })
			std::filesystem::remove(With(base, extension), error);
	}
}

EditorAutosave::EditorAutosave(std::filesystem::path folder)
	:
	m_folder(std::move(folder))
{
	static int count = 0;

	// the time keeps a later process with the same id from taking the place of a copy
	m_base = m_folder / std::format("{}-{}-{}", GetCurrentProcessId(), GetTickCount64(), count++);
}

EditorAutosave::~EditorAutosave()
{
	Wait();

	if (m_lock != nullptr)
		CloseHandle(m_lock);
}

bool EditorAutosave::Lock()
{
	if (m_lock != nullptr)
		return true;

	std::error_code error;
	std::filesystem::create_directories(m_folder, error);

	const HANDLE lock = OpenLocked(With(m_base, lockExtension));

	if (lock == INVALID_HANDLE_VALUE)
		return false;

	m_lock = lock;

	return true;
}

void EditorAutosave::Update(EditorDocument& document, const std::filesystem::path& project, float seconds, bool canWrite,
	const EditorWorldDocument* world)
{
	// a new or opened scene: what was unsaved before was saved or thrown away
	if (document.GetLoadCount() != m_loadCount)
	{
		m_loadCount = document.GetLoadCount();
		m_state = 0;
		m_seconds = 0.0f;
	}

	const bool isWorldModified = world != nullptr && world->IsModified();

	if (!document.IsModified() && !isWorldModified)
	{
		if (m_hasCopy)
			Discard();

		m_seconds = 0.0f;
		return;
	}

	m_seconds += seconds;

	if (m_seconds < interval || !canWrite)
		return;

	m_seconds = 0.0f;

	if (m_hasCopy && m_state == document.GetHistory().GetState() && (world == nullptr || m_worldRevision == world->GetRevision()))
		return;

	Write(document, project, world);
}

void EditorAutosave::Write(EditorDocument& document, const std::filesystem::path& project, const EditorWorldDocument* world)
{
	Wait();

	if (!Lock())
	{
		document.Report(std::format("No autosave: {} can't be written to", ToText(m_folder)));
		return;
	}

	SceneSaveResult saved;

	try
	{
		// on this thread, since the scene must not change meanwhile
		saved = document.Serialize();
	}
	catch (const ErrorHandler::Exception& exception)
	{
		document.Report(std::format("No autosave: {}", exception.what()));
		return;
	}
	catch (const std::exception& exception)
	{
		document.Report(std::format("No autosave: {}", exception.what()));
		return;
	}

	std::string about = ToText(document.GetPath()) + '\n' + ToText(project) + '\n';

	for (const std::string& loss : document.GetSaveLosses())
	{
		std::string line = loss;
		std::ranges::replace(line, '\n', ' ');
		about += line + '\n';
	}

	std::vector<std::byte> description;

	if (world != nullptr && world->IsOpen())
	{
		about += std::string(worldLine) + ToText(world->GetPath()) + '\n';
		m_worldRevision = world->GetRevision();

		if (world->IsModified())
			description = DataFile::Write(world->GetDescription());
	}

	m_hasCopy = true;
	m_state = document.GetHistory().GetState();

	m_writer = std::jthread([base = m_base, data = std::move(saved.data), about = std::move(about), description = std::move(description)]()
		{
			try
			{
				// the copy last, it is what is looked for
				AssetFile::WriteAtomically(With(base, aboutExtension), std::as_bytes(std::span(about)));

				if (!description.empty())
					AssetFile::Write(With(base, worldExtension), AssetType::Data, DataFile::version, description);
				else
				{
					std::error_code error;
					std::filesystem::remove(With(base, worldExtension), error);
				}
				AssetFile::Write(With(base, copyExtension), AssetType::Scene, SceneFile::version, data);
			}
			catch (const ErrorHandler::Exception& exception)
			{
				Log::Write(LogLevel::Warning, "editor", std::format("The autosave could not be written: {}", exception.what()));
			}
			catch (const std::exception& exception)
			{
				Log::Write(LogLevel::Warning, "editor", std::format("The autosave could not be written: {}", exception.what()));
			}
		});
}

void EditorAutosave::Discard()
{
	Wait();

	std::error_code error;
	std::filesystem::remove(With(m_base, copyExtension), error);
	std::filesystem::remove(With(m_base, aboutExtension), error);
	std::filesystem::remove(With(m_base, worldExtension), error);

	if (m_lock != nullptr)
	{
		CloseHandle(m_lock);
		m_lock = nullptr;
		std::filesystem::remove(With(m_base, lockExtension), error);
	}

	m_hasCopy = false;
}

void EditorAutosave::Wait()
{
	if (m_writer.joinable())
		m_writer.join();
}

std::filesystem::path EditorAutosave::GetCopy() const
{
	return m_hasCopy ? With(m_base, copyExtension) : std::filesystem::path();
}

std::vector<EditorRecovery> EditorAutosave::FindRecoveries(const std::filesystem::path& folder)
{
	std::vector<EditorRecovery> result;
	std::vector<std::filesystem::path> locks;

	std::error_code error;

	for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error))
		if (entry->path().extension() == lockExtension)
			locks.push_back(entry->path());

	for (std::filesystem::path base : locks)
	{
		base.replace_extension();

		// an editor which runs holds it
		const HANDLE lock = OpenLocked(With(base, lockExtension));

		if (lock == INVALID_HANDLE_VALUE)
			continue;

		CloseHandle(lock);

		EditorRecovery recovery;
		recovery.copy = With(base, copyExtension);
		recovery.time = std::filesystem::last_write_time(recovery.copy, error);

		// without a copy, or an old one
		if (error || std::filesystem::file_time_type::clock::now() - recovery.time > maxAge)
		{
			RemoveFiles(base);
			continue;
		}

		std::ifstream about(With(base, aboutExtension));
		std::string line;

		if (std::getline(about, line))
			recovery.original = FromText(line);

		if (std::getline(about, line))
			recovery.project = FromText(line);

		while (std::getline(about, line))
			if (line.starts_with(worldLine))
				recovery.world = FromText(line.substr(worldLine.size()));
			else if (!line.empty())
				recovery.losses.push_back(line);

		if (const std::filesystem::path copy = With(base, worldExtension); std::filesystem::exists(copy, error))
			recovery.worldCopy = copy;

		result.push_back(std::move(recovery));
	}

	std::ranges::sort(result, std::ranges::greater{}, &EditorRecovery::time);

	while (result.size() > maxKept)
	{
		Remove(result.back());
		result.pop_back();
	}

	return result;
}

void EditorAutosave::Remove(const EditorRecovery& recovery)
{
	std::filesystem::path base = recovery.copy;
	base.replace_extension();

	RemoveFiles(base);
}
