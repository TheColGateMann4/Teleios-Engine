#pragma once
#include "Includes/CppIncludes.h"

#include <cstdint>
#include <cstring>

// types which are written as their bytes. Little endian, as on every supported machine
template<typename T>
concept PacketValue = std::is_arithmetic_v<T> || std::is_enum_v<T>;

class PacketWriter
{
public:
	template<PacketValue T>
	void Write(T value)
	{
		std::array<std::byte, sizeof(T)> bytes;
		std::memcpy(bytes.data(), &value, sizeof(T));
		WriteBytes(bytes);
	}

	template<PacketValue T>
	void WriteArray(const std::vector<T>& values)
	{
		Write(static_cast<std::uint32_t>(values.size()));

		for (const T value : values)
			Write(value);
	}

	void WriteString(std::string_view text);
	void WriteBytes(std::span<const std::byte> bytes); // without a length

public:
	const std::vector<std::byte>& GetData() const;
	std::vector<std::byte> TakeData();

private:
	std::vector<std::byte> m_data;
};
