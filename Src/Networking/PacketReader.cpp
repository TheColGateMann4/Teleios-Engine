#include "PacketReader.h"

PacketReader::PacketReader(std::span<const std::byte> data)
	:
	m_data(data)
{

}

std::uint32_t PacketReader::ReadCount(std::size_t minElementSize)
{
	const std::uint32_t count = Read<std::uint32_t>();

	// checked before anything is allocated
	if (count > GetRemaining() / (minElementSize == 0 ? 1 : minElementSize))
	{
		Invalidate();
		return 0;
	}

	return count;
}

std::string PacketReader::ReadString()
{
	const std::uint32_t size = ReadCount(1);
	const std::span<const std::byte> bytes = ReadBytes(size);

	return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::span<const std::byte> PacketReader::ReadBytes(std::size_t size)
{
	if (!m_isValid || size > GetRemaining())
	{
		Invalidate();
		return {};
	}

	const std::span<const std::byte> bytes = m_data.subspan(m_offset, size);
	m_offset += size;

	return bytes;
}

void PacketReader::Invalidate()
{
	m_isValid = false;
}

bool PacketReader::IsValid() const
{
	return m_isValid;
}

bool PacketReader::IsAtEnd() const
{
	return m_offset == m_data.size();
}

std::size_t PacketReader::GetRemaining() const
{
	return m_data.size() - m_offset;
}
