#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include <thread>

#ifdef _DEBUG
class InfoQueue
{
public:
	InfoQueue(class Graphics& graphics);

public:
	// 0 on other threads than the one of Graphics: messages which jobs cause are read and thrown by that one,
	// since reading and clearing them from several threads would lose some
	size_t GetNumMessages() const;

 	std::vector<std::string> GetMessages() const;

	void SetMuteInfoMessages(bool mute);

private:
	std::string ProcessMessage(struct D3D12_MESSAGE* message) const;

private:
	Microsoft::WRL::ComPtr<ID3D12InfoQueue> pInfoQueue;
	const std::thread::id m_thread = std::this_thread::get_id();

	static const std::map<D3D12_MESSAGE_CATEGORY, const char*> messageCategoryNames;
	static const std::map<D3D12_MESSAGE_SEVERITY, const char*> messageSeverityNames;
	static const std::map<D3D12_MESSAGE_ID, const char*> messageIDNames;
};
#endif

