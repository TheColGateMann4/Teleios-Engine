#pragma once
#include "Includes/CppIncludes.h"

#include <cstdint>

// length-prefixed messages over a byte stream
class MessageFramer
{
public:
	explicit MessageFramer(std::size_t maxMessageSize);

public:
	static constexpr std::size_t headerSize = sizeof(std::uint32_t);

	// what stands in front of a message of this size
	static std::array<std::byte, headerSize> MakeHeader(std::size_t size);
	static void Append(std::vector<std::byte>& stream, std::span<const std::byte> message);

	void Push(std::span<const std::byte> data);

	// false if no whole message is there or the stream is broken
	bool Next(std::vector<std::byte>& message);

	void SetMaxMessageSize(std::size_t maxMessageSize);
	bool IsBroken() const; // a length was 0 or above the limit
	std::size_t GetBufferedSize() const;

private:
	std::vector<std::byte> m_buffer;
	std::size_t m_offset = 0;
	std::size_t m_maxMessageSize = 0;
	bool m_isBroken = false;
};
