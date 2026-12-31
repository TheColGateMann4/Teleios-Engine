#pragma once

#include <compare>
#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <string_view>

// id of an asset, which it keeps when its file is moved or changed. 0 is no asset
class AssetId
{
public:
	static constexpr size_t textLength = 16;

public:
	constexpr AssetId() = default;

	constexpr explicit AssetId(std::uint64_t value)
		:
		m_value(value)
	{

	}

public:
	// a random id, never 0
	static AssetId Create()
	{
		// takes its numbers from the random generator of Windows
		std::random_device device;
		std::uniform_int_distribution<std::uint64_t> distribution(1);

		return AssetId(distribution(device));
	}

	// exactly 16 lower case hexadecimal digits
	static std::optional<AssetId> FromString(std::string_view text)
	{
		if (text.size() != textLength)
			return std::nullopt;

		std::uint64_t value = 0;

		for (const char digit : text)
		{
			if (digit >= '0' && digit <= '9')
				value = value << 4 | static_cast<std::uint64_t>(digit - '0');
			else if (digit >= 'a' && digit <= 'f')
				value = value << 4 | static_cast<std::uint64_t>(digit - 'a' + 10);
			else
				return std::nullopt;
		}

		return AssetId(value);
	}

	std::string ToString() const
	{
		std::string text(textLength, '0');
		std::uint64_t value = m_value;

		for (size_t i = textLength; i > 0; i--, value >>= 4)
			text[i - 1] = "0123456789abcdef"[value & 0xF];

		return text;
	}

	constexpr std::uint64_t GetValue() const
	{
		return m_value;
	}

	constexpr bool IsValid() const
	{
		return m_value != 0;
	}

	constexpr auto operator<=>(const AssetId&) const = default;

private:
	std::uint64_t m_value = 0;
};

template<>
struct std::hash<AssetId>
{
	size_t operator()(const AssetId& id) const noexcept
	{
		return std::hash<std::uint64_t>()(id.GetValue());
	}
};
