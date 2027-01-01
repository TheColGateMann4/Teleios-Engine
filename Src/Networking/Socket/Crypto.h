#pragma once
#include "Includes/CppIncludes.h"
#include "Networking/NetworkKeys.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// a secret of 32 bytes, wiped when it is destroyed
class CryptoKey
{
public:
	static constexpr std::size_t size = 32;

	CryptoKey() = default;
	explicit CryptoKey(std::span<const std::byte, size> bytes);
	static CryptoKey Random();

	CryptoKey(const CryptoKey&) = default;
	CryptoKey& operator=(const CryptoKey&) = default;
	~CryptoKey();

public:
	// another key which tells nothing about this one. The label says what it is for
	CryptoKey Derive(std::string_view label) const;
	std::uint64_t DeriveNumber(std::string_view label) const; // may be sent in clear
	std::uint64_t Authenticate(std::span<const std::byte> data) const; // a short keyed hash

	std::span<const std::byte, size> GetBytes() const;
	std::span<std::byte, size> GetBytes();

private:
	std::array<std::byte, size> m_bytes{};
};

// the primitives of libsodium. Only Crypto.cpp includes it
namespace Crypto
{
	inline constexpr std::size_t nonceSize = 24;

	void RandomBytes(std::span<std::byte> data);
	void Wipe(std::span<std::byte> data); // can't be left out by the compiler

	// X25519
	NetworkPublicKey GetPublicKey(std::span<const std::byte, CryptoKey::size> secret);
	// nothing for a weak public key
	std::optional<CryptoKey> Exchange(std::span<const std::byte, CryptoKey::size> secret, const NetworkPublicKey& publicKey);

	// BLAKE2b of the parts as if they were one
	CryptoKey Hash(std::initializer_list<std::span<const std::byte>> parts);
	CryptoKey Hash(const CryptoKey& key, std::initializer_list<std::span<const std::byte>> parts);

	// XChaCha20-Poly1305. Both append to the output, which the inputs may lie in
	void Encrypt(const CryptoKey& key, std::span<const std::byte, nonceSize> nonce, std::span<const std::byte> visible,
		std::span<const std::byte> content, std::vector<std::byte>& output);
	// false if anything was changed, then the output is as before
	bool Decrypt(const CryptoKey& key, std::span<const std::byte, nonceSize> nonce, std::span<const std::byte> visible,
		std::span<const std::byte> sealed, std::vector<std::byte>& output);
}

// encrypts and authenticates one connection, with a key for each direction
class CryptoChannel
{
public:
	static constexpr std::size_t tagSize = 16; // what sealing adds

	CryptoChannel(const CryptoKey& sendKey, const CryptoKey& receiveKey);

public:
	// appends to the output. Each counter may only be used once
	// the spans may lie in the output, also if it has to grow
	// 'visible' is sent in clear by the caller, but can't be changed on the way either
	void Seal(std::uint64_t counter, std::span<const std::byte> visible, std::span<const std::byte> content, std::vector<std::byte>& output) const;
	// false if anything was changed, then the output is as before. Otherwise the content is appended
	bool Open(std::uint64_t counter, std::span<const std::byte> visible, std::span<const std::byte> sealed, std::vector<std::byte>& output) const;

private:
	CryptoKey m_sendKey;
	CryptoKey m_receiveKey;
};
