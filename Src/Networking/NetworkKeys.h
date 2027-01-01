#pragma once
#include "Includes/CppIncludes.h"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// tells who a server is. Not secret, so it can be part of a build or of a server list
struct NetworkPublicKey
{
	static constexpr std::size_t size = 32;

	std::array<std::byte, size> bytes{};

	bool IsNull() const;
	std::string ToString() const; // 64 hexadecimal digits
	static std::optional<NetworkPublicKey> FromString(std::string_view text); // nothing if it is no key

	bool operator==(const NetworkPublicKey&) const = default;
};

// of a server. Whoever has the secret part can pretend to be that server
class NetworkKeyPair
{
public:
	static constexpr std::size_t secretSize = 32;

	static NetworkKeyPair Generate();
	static NetworkKeyPair FromSecret(std::span<const std::byte, secretSize> secret);

	NetworkKeyPair(const NetworkKeyPair&) = default;
	NetworkKeyPair& operator=(const NetworkKeyPair&) = default;
	~NetworkKeyPair(); // wipes the secret

public:
	const NetworkPublicKey& GetPublicKey() const;
	std::span<const std::byte, secretSize> GetSecret() const; // to be stored by the application

private:
	NetworkKeyPair() = default;

private:
	std::array<std::byte, secretSize> m_secret{};
	NetworkPublicKey m_publicKey;
};
