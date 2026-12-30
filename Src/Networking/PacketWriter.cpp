#include "PacketWriter.h"

void PacketWriter::WriteString(std::string_view text)
{
	Write(static_cast<std::uint32_t>(text.size()));
	WriteBytes(std::as_bytes(std::span<const char>(text.data(), text.size())));
}

void PacketWriter::WriteBytes(std::span<const std::byte> bytes)
{
	m_data.insert(m_data.end(), bytes.begin(), bytes.end());
}

const std::vector<std::byte>& PacketWriter::GetData() const
{
	return m_data;
}

std::vector<std::byte> PacketWriter::TakeData()
{
	return std::move(m_data);
}
