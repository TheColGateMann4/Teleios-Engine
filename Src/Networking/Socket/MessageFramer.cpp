#include "MessageFramer.h"

#include <cstring>

MessageFramer::MessageFramer(std::size_t maxMessageSize)
	:
	m_maxMessageSize(maxMessageSize)
{

}

std::array<std::byte, MessageFramer::headerSize> MessageFramer::MakeHeader(std::size_t size)
{
	const std::uint32_t length = static_cast<std::uint32_t>(size);
	std::array<std::byte, headerSize> header;
	std::memcpy(header.data(), &length, sizeof(length));

	return header;
}

void MessageFramer::Append(std::vector<std::byte>& stream, std::span<const std::byte> message)
{
	const std::array<std::byte, headerSize> header = MakeHeader(message.size());

	stream.insert(stream.end(), header.begin(), header.end());
	stream.insert(stream.end(), message.begin(), message.end());
}

void MessageFramer::Push(std::span<const std::byte> data)
{
	if (m_isBroken)
		return;

	// drop what was already read
	m_buffer.erase(m_buffer.begin(), m_buffer.begin() + static_cast<std::ptrdiff_t>(m_offset));
	m_offset = 0;

	m_buffer.insert(m_buffer.end(), data.begin(), data.end());
}

bool MessageFramer::Next(std::vector<std::byte>& message)
{
	std::uint32_t length = 0;

	if (m_isBroken || GetBufferedSize() < sizeof(length))
		return false;

	std::memcpy(&length, m_buffer.data() + m_offset, sizeof(length));

	// checked as soon as it is known, so the rest of a too large message is never buffered
	if (length == 0 || length > m_maxMessageSize)
	{
		m_isBroken = true;
		m_buffer.clear();
		m_offset = 0;
		return false;
	}

	if (GetBufferedSize() - sizeof(length) < length)
		return false;

	const auto first = m_buffer.begin() + static_cast<std::ptrdiff_t>(m_offset + sizeof(length));
	message.assign(first, first + static_cast<std::ptrdiff_t>(length));
	m_offset += sizeof(length) + length;

	return true;
}

void MessageFramer::SetMaxMessageSize(std::size_t maxMessageSize)
{
	m_maxMessageSize = maxMessageSize;
}

bool MessageFramer::IsBroken() const
{
	return m_isBroken;
}

std::size_t MessageFramer::GetBufferedSize() const
{
	return m_buffer.size() - m_offset;
}
