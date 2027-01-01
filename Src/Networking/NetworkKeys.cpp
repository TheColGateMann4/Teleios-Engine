#include "NetworkKeys.h"
#include "Networking/Socket/Crypto.h"

#include <algorithm>

bool NetworkPublicKey::IsNull() const
{
	return std::all_of(bytes.begin(), bytes.end(), [](std::byte byte) { return byte == std::byte{ 0 }; });
}

std::string NetworkPublicKey::ToString() const
{
	constexpr std::string_view digits = "0123456789abcdef";
	std::string text;
	text.reserve(2 * size);

	for (const std::byte byte : bytes)
	{
		text += digits[std::to_integer<std::size_t>(byte) >> 4];
		text += digits[std::to_integer<std::size_t>(byte) & 0xF];
	}

	return text;
}

std::optional<NetworkPublicKey> NetworkPublicKey::FromString(std::string_view text)
{
	const auto getValue = [](char digit)
		{
			if (digit >= '0' && digit <= '9')
				return digit - '0';

			if (digit >= 'a' && digit <= 'f')
				return digit - 'a' + 10;

			if (digit >= 'A' && digit <= 'F')
				return digit - 'A' + 10;

			return -1;
		};

	if (text.size() != 2 * size)
		return {};

	NetworkPublicKey key;

	for (std::size_t i = 0; i < size; i++)
	{
		const int high = getValue(text[2 * i]);
		const int low = getValue(text[2 * i + 1]);

		if (high < 0 || low < 0)
			return {};

		key.bytes[i] = static_cast<std::byte>(high << 4 | low);
	}

	return key;
}

NetworkKeyPair NetworkKeyPair::Generate()
{
	const CryptoKey secret = CryptoKey::Random();
	return FromSecret(secret.GetBytes());
}

NetworkKeyPair NetworkKeyPair::FromSecret(std::span<const std::byte, secretSize> secret)
{
	NetworkKeyPair keyPair;
	std::copy(secret.begin(), secret.end(), keyPair.m_secret.begin());
	keyPair.m_publicKey = Crypto::GetPublicKey(secret);

	return keyPair;
}

NetworkKeyPair::~NetworkKeyPair()
{
	Crypto::Wipe(m_secret);
}

const NetworkPublicKey& NetworkKeyPair::GetPublicKey() const
{
	return m_publicKey;
}

std::span<const std::byte, NetworkKeyPair::secretSize> NetworkKeyPair::GetSecret() const
{
	return m_secret;
}
