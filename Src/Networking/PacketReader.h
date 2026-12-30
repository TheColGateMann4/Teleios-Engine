#pragma once
#include "Networking/PacketWriter.h"

// reads data from another machine: never throws for bad content and never reads past the end
// after a bad read it is invalid and returns default values
class PacketReader
{
public:
	explicit PacketReader(std::span<const std::byte> data);

public:
	template<PacketValue T>
	T Read()
	{
		const std::span<const std::byte> bytes = ReadBytes(sizeof(T));

		if (bytes.size() != sizeof(T))
			return T{};

		if constexpr (std::is_same_v<T, bool>)
		{
			const std::uint8_t value = static_cast<std::uint8_t>(bytes[0]);

			if (value > 1)
				Invalidate();

			return value == 1;
		}
		else
		{
			T value;
			std::memcpy(&value, bytes.data(), sizeof(T));
			return value;
		}
	}

	template<PacketValue T>
	std::vector<T> ReadArray()
	{
		const std::uint32_t count = ReadCount(sizeof(T));
		std::vector<T> values;
		values.reserve(count);

		for (std::uint32_t i = 0; i < count; i++)
			values.push_back(Read<T>());

		return values;
	}

	// count of an array written by hand. Returns 0 if that many elements can't be left
	std::uint32_t ReadCount(std::size_t minElementSize);
	std::string ReadString();
	std::span<const std::byte> ReadBytes(std::size_t size);

public:
	void Invalidate(); // for values which are not acceptable
	bool IsValid() const;
	bool IsAtEnd() const;
	std::size_t GetRemaining() const;

private:
	std::span<const std::byte> m_data;
	std::size_t m_offset = 0;
	bool m_isValid = true;
};
