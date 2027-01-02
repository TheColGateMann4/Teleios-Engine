#include "RmlUiInternal.h"
#include "System/ContentPaths.h"
#include "System/Log.h"
#include "Macros/ErrorMacros.h"

#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/SystemInterface.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace
{
	UiSystem::Impl* s_active = nullptr;
	int s_users = 0;
	std::vector<UiMessage> s_messages;
	size_t s_messageCount = 0;

	// what a document may include as "engine:base.rcss": looks for the elements, which have none of their own
	constexpr const char* baseStyleSheet = R"rcss(
body { font-family: ui; font-size: 20dp; color: #e8e8ec; }
div, p, h1, h2, h3, h4, form, tabset, panels, panel, ul, li { display: block; }
h1 { font-size: 40dp; margin: 0 0 16dp 0; font-weight: bold; }
h2 { font-size: 28dp; margin: 0 0 12dp 0; font-weight: bold; }
h3 { font-size: 22dp; margin: 0 0 8dp 0; font-weight: bold; }
p { margin: 0 0 8dp 0; }
em { font-style: italic; }
strong { font-weight: bold; }
br { display: block; }

body, button, input, select, textarea, .focusable { nav: auto; }
button, input, select, textarea, .focusable { tab-index: auto; focus: auto; }

button {
	display: inline-block; padding: 8dp 20dp; background-color: #33415c; border: 1dp #5a6b8c; border-radius: 6dp;
	text-align: center; cursor: pointer;
}
button:hover { background-color: #44557a; }
button:active { background-color: #26314a; }
button:focus-visible, .focusable:focus-visible { border-color: #ffd166; }
button:disabled { opacity: 0.4; }

input.text, input.password, textarea {
	display: inline-block; width: 220dp; padding: 6dp 8dp; background-color: #101522; border: 1dp #5a6b8c;
	border-radius: 4dp; cursor: text; overflow: hidden auto;
}
input.text:focus, textarea:focus { border-color: #ffd166; }
textarea { height: 100dp; }

input.range { display: inline-block; width: 220dp; height: 24dp; }
input.range slidertrack { height: 8dp; margin-top: 8dp; background-color: #101522; border-radius: 4dp; }
input.range sliderbar { width: 16dp; height: 24dp; background-color: #8fa3cc; border-radius: 4dp; }
input.range:focus-visible sliderbar { background-color: #ffd166; }
input.range sliderarrowdec, input.range sliderarrowinc { width: 0; height: 0; }

input.checkbox, input.radio {
	display: inline-block; width: 22dp; height: 22dp; background-color: #101522; border: 2dp #5a6b8c; border-radius: 4dp;
	cursor: pointer;
}
input.radio { border-radius: 13dp; }
input.checkbox:checked, input.radio:checked { background-color: #6fbf73; }
input.checkbox:focus-visible, input.radio:focus-visible { border-color: #ffd166; }

select { display: inline-block; width: 220dp; height: 34dp; background-color: #101522; border: 1dp #5a6b8c; border-radius: 4dp; cursor: pointer; }
select:focus-visible { border-color: #ffd166; }
select selectvalue { width: auto; margin-right: 30dp; padding: 6dp 8dp; }
select selectarrow { width: 30dp; height: 34dp; background-color: #33415c; }
select selectbox { max-height: 240dp; background-color: #101522; border: 1dp #5a6b8c; overflow: hidden auto; }
select selectbox option { padding: 6dp 8dp; width: auto; }
select selectbox option:hover, select selectbox option:checked { background-color: #33415c; }

scrollbarvertical { width: 12dp; }
scrollbarvertical slidertrack { background-color: #00000060; }
scrollbarvertical sliderbar { width: 12dp; min-height: 30dp; background-color: #5a6b8c; border-radius: 6dp; }
scrollbarhorizontal { height: 12dp; }
scrollbarhorizontal slidertrack { background-color: #00000060; }
scrollbarhorizontal sliderbar { height: 12dp; min-width: 30dp; background-color: #5a6b8c; border-radius: 6dp; }
)rcss";

	const char* FindEngineFile(const std::string& path)
	{
		return path == "engine:base.rcss" ? baseStyleSheet : nullptr;
	}

	void AddMessage(UiMessageSeverity severity, const std::string& text)
	{
		const LogLevel level = severity == UiMessageSeverity::Error ? LogLevel::Error : severity == UiMessageSeverity::Warning ? LogLevel::Warning : LogLevel::Info;
		Log::Write(level, "ui", text);

		if (severity != UiMessageSeverity::Info)
			std::printf("[ui] %s\n", text.c_str());

		// a game which never takes them must not collect without end
		constexpr size_t maxKept = 200;

		if (s_messages.size() >= maxKept)
			s_messages.erase(s_messages.begin());

		s_messages.push_back({ severity, text });
		s_messageCount++;
	}

	class SystemInterface : public Rml::SystemInterface
	{
	public:
		virtual double GetElapsedTime() override
		{
			return s_active ? s_active->time : 0.0;
		}

		// the logger of the library opens message boxes, this one never does
		virtual bool LogMessage(Rml::Log::Type type, const Rml::String& message) override
		{
			UiMessageSeverity severity = UiMessageSeverity::Info;

			if (type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT)
				severity = UiMessageSeverity::Error;
			else if (type == Rml::Log::LT_WARNING)
				severity = UiMessageSeverity::Warning;

			AddMessage(severity, message);

			return true;
		}

		virtual void JoinPath(Rml::String& translatedPath, const Rml::String& documentPath, const Rml::String& path) override
		{
			if (path.starts_with("image:") || path.starts_with("engine:"))
			{
				translatedPath = path;
				return;
			}

			Rml::SystemInterface::JoinPath(translatedPath, documentPath, path);
		}

		virtual void SetClipboardText(const Rml::String& text) override
		{
			const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);

			if (size <= 0 || !OpenClipboard(nullptr))
				return;

			EmptyClipboard();

			if (const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, static_cast<size_t>(size) * sizeof(wchar_t)))
			{
				if (wchar_t* data = static_cast<wchar_t*>(GlobalLock(memory)))
				{
					MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, data, size);
					GlobalUnlock(memory);

					if (!SetClipboardData(CF_UNICODETEXT, memory))
						GlobalFree(memory);
				}
				else
					GlobalFree(memory);
			}

			CloseClipboard();
		}

		virtual void GetClipboardText(Rml::String& text) override
		{
			text.clear();

			if (!OpenClipboard(nullptr))
				return;

			if (const HANDLE data = GetClipboardData(CF_UNICODETEXT))
				if (const wchar_t* clipboard = static_cast<const wchar_t*>(GlobalLock(data)))
				{
					const int size = WideCharToMultiByte(CP_UTF8, 0, clipboard, -1, nullptr, 0, nullptr, nullptr);

					if (size > 1)
					{
						text.resize(static_cast<size_t>(size));
						WideCharToMultiByte(CP_UTF8, 0, clipboard, -1, text.data(), size, nullptr, nullptr);
						text.pop_back();
					}

					GlobalUnlock(data);
				}

			CloseClipboard();
		}

		virtual void ActivateKeyboard(Rml::Vector2f caretPosition, float lineHeight) override
		{
			if (!s_active)
				return;

			s_active->caret = caretPosition;
			s_active->caretHeight = lineHeight;
			s_active->hasCaret = true;
		}

		virtual void DeactivateKeyboard() override
		{
			if (s_active)
				s_active->hasCaret = false;
		}
	};

	class FileInterface : public Rml::FileInterface
	{
		// the whole file is read at once, the files of an interface are small and fonts are kept by the library anyway
		struct File
		{
			std::string data;
			size_t position = 0;
		};

	public:
		virtual Rml::FileHandle Open(const Rml::String& path) override
		{
			auto file = std::make_unique<File>();

			// content which an editor set stands in for the file
			const std::string* content = nullptr;

			if (s_active && !s_active->fileContents.empty())
				if (const auto found = s_active->fileContents.find(s_active->GetContentKey(path)); found != s_active->fileContents.end())
					content = &found->second;

			if (const char* embedded = FindEngineFile(path))
			{
				file->data = embedded;
			}
			else if (content)
			{
				file->data = *content;
			}
			else
			{
				const std::string found = s_active ? s_active->FindFile(path) : std::string();

				if (found.empty())
					return 0;

				FILE* stream = nullptr;

				if (_wfopen_s(&stream, std::filesystem::path(reinterpret_cast<const char8_t*>(found.c_str())).c_str(), L"rb") != 0 || !stream)
					return 0;

				std::fseek(stream, 0, SEEK_END);
				const long size = std::ftell(stream);
				std::fseek(stream, 0, SEEK_SET);

				file->data.resize(size > 0 ? static_cast<size_t>(size) : 0);
				file->data.resize(std::fread(file->data.data(), 1, file->data.size(), stream));
				std::fclose(stream);
			}

			return reinterpret_cast<Rml::FileHandle>(file.release());
		}

		virtual void Close(Rml::FileHandle file) override
		{
			delete reinterpret_cast<File*>(file);
		}

		virtual size_t Read(void* buffer, size_t size, Rml::FileHandle handle) override
		{
			File& file = *reinterpret_cast<File*>(handle);
			const size_t count = std::min(size, file.data.size() - file.position);

			std::memcpy(buffer, file.data.data() + file.position, count);
			file.position += count;

			return count;
		}

		virtual bool Seek(Rml::FileHandle handle, long offset, int origin) override
		{
			File& file = *reinterpret_cast<File*>(handle);
			const long long base = origin == SEEK_SET ? 0 : (origin == SEEK_CUR ? static_cast<long long>(file.position) : static_cast<long long>(file.data.size()));
			const long long position = base + offset;

			if (position < 0 || position > static_cast<long long>(file.data.size()))
				return false;

			file.position = static_cast<size_t>(position);

			return true;
		}

		virtual size_t Tell(Rml::FileHandle handle) override
		{
			return reinterpret_cast<File*>(handle)->position;
		}
	};

	// they have to live until the library has ended
	SystemInterface& GetSystemInterface()
	{
		static SystemInterface systemInterface;
		return systemInterface;
	}

	FileInterface& GetFileInterface()
	{
		static FileInterface fileInterface;
		return fileInterface;
	}
}

UiRml::CodeScope::CodeScope(UiSystem::Impl* impl)
	:
	m_impl(impl)
{
	if (m_impl != nullptr)
		m_impl->codeDepth++;
}

UiRml::CodeScope::~CodeScope()
{
	if (m_impl != nullptr)
		m_impl->codeDepth--;
}

UiSystem::Impl* UiRml::GetActiveSystem()
{
	return s_active;
}

UiRml::ActiveSystem::ActiveSystem(UiSystem::Impl* impl)
	:
	m_previous(s_active)
{
	s_active = impl;
}

UiRml::ActiveSystem::~ActiveSystem()
{
	s_active = m_previous;
}

void UiRml::StoreException()
{
	// the first one is kept, it is likely the cause of the others
	if (s_active && !s_active->exception)
		s_active->exception = std::current_exception();
}

bool UiRml::IsClosing()
{
	return s_active && s_active->isClosing;
}

void UiRml::AddLibraryUser()
{
	if (s_users == 0)
	{
		Rml::SetSystemInterface(&GetSystemInterface());
		Rml::SetFileInterface(&GetFileInterface());

		THROW_INTERNAL_ERROR_IF("RmlUi could not be started", !Rml::Initialise());
	}

	s_users++;
}

void UiRml::RemoveLibraryUser()
{
	if (--s_users == 0)
		Rml::Shutdown();
}

std::vector<UiMessage> UiRml::TakeMessages()
{
	return std::exchange(s_messages, {});
}

size_t UiRml::GetMessageCount()
{
	return s_messageCount;
}

std::string UiRml::JoinMessages(size_t first)
{
	std::string result;
	const size_t count = std::min(s_messageCount - first, s_messages.size());

	for (size_t i = s_messages.size() - count; i < s_messages.size(); i++)
		result += '\n' + s_messages[i].text;

	return result;
}

std::string UiRml::EscapeText(std::string_view text)
{
	std::string result;
	result.reserve(text.size());

	for (const char character : text)
	{
		switch (character)
		{
			case '&': result += "&amp;"; break;
			case '<': result += "&lt;"; break;
			case '>': result += "&gt;"; break;
			// braces would start a data expression
			default: result += character; break;
		}
	}

	return result;
}
