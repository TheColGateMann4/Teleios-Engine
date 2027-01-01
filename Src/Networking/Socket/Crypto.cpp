#include "Crypto.h"
#include "Macros/ErrorMacros.h"

#include <sodium.h>

namespace
{
	static_assert(CryptoKey::size == crypto_scalarmult_BYTES && CryptoKey::size == crypto_scalarmult_SCALARBYTES);
	static_assert(CryptoKey::size == crypto_generichash_BYTES && CryptoKey::size <= crypto_generichash_KEYBYTES_MAX);
	static_assert(CryptoKey::size == crypto_aead_xchacha20poly1305_ietf_KEYBYTES);
	static_assert(Crypto::nonceSize == crypto_aead_xchacha20poly1305_ietf_NPUBBYTES);
	static_assert(CryptoChannel::tagSize == crypto_aead_xchacha20poly1305_ietf_ABYTES);
	static_assert(NetworkPublicKey::size == crypto_scalarmult_BYTES);

	// the first byte of what is hashed, so none of the three can give the result of another
	enum class Purpose : std::uint8_t
	{
		Derive = 1,
		DeriveNumber,
		Authenticate
	};

	void Initialize()
	{
		// once, other threads wait for it
		static const bool isInitialized = sodium_init() >= 0;
		THROW_INTERNAL_ERROR_IF("Failed to initialize libsodium", !isInitialized);
	}

	const unsigned char* ToUnsigned(const std::byte* pData)
	{
		return reinterpret_cast<const unsigned char*>(pData);
	}

	unsigned char* ToUnsigned(std::byte* pData)
	{
		return reinterpret_cast<unsigned char*>(pData);
	}

	CryptoKey HashParts(const CryptoKey* pKey, std::initializer_list<std::span<const std::byte>> parts)
	{
		Initialize();

		crypto_generichash_state state;
		crypto_generichash_init(&state, pKey ? ToUnsigned(pKey->GetBytes().data()) : nullptr, pKey ? CryptoKey::size : 0, CryptoKey::size);

		for (const std::span<const std::byte> part : parts)
			crypto_generichash_update(&state, ToUnsigned(part.data()), part.size());

		CryptoKey hash;
		crypto_generichash_final(&state, ToUnsigned(hash.GetBytes().data()), CryptoKey::size);
		sodium_memzero(&state, sizeof(state)); // holds the key

		return hash;
	}

	CryptoKey HashFor(const CryptoKey& key, Purpose purpose, std::span<const std::byte> data)
	{
		const std::byte prefix = static_cast<std::byte>(purpose);
		return HashParts(&key, { std::span(&prefix, 1), data });
	}

	std::uint64_t ToNumber(const CryptoKey& hash)
	{
		std::uint64_t number = 0;

		for (std::size_t i = 0; i < sizeof(number); i++)
			number |= std::to_integer<std::uint64_t>(hash.GetBytes()[i]) << (8 * i);

		return number;
	}

	// where a span starts in the buffer, if it lies in it
	std::optional<std::size_t> FindIn(const std::vector<std::byte>& buffer, std::span<const std::byte> span)
	{
		const auto start = reinterpret_cast<std::uintptr_t>(buffer.data());
		const auto address = reinterpret_cast<std::uintptr_t>(span.data());

		if (span.empty() || address < start || address >= start + buffer.size())
			return {};

		return address - start;
	}

	// makes room at the end of the output, the spans stay good if they lie in it. Returns the old size
	std::size_t Grow(std::vector<std::byte>& output, std::size_t size, std::span<const std::byte>& first, std::span<const std::byte>& second)
	{
		const std::size_t oldSize = output.size();
		const std::optional<std::size_t> firstOffset = FindIn(output, first);
		const std::optional<std::size_t> secondOffset = FindIn(output, second);

		output.resize(oldSize + size);

		if (firstOffset)
			first = std::span<const std::byte>(output.data() + *firstOffset, first.size());

		if (secondOffset)
			second = std::span<const std::byte>(output.data() + *secondOffset, second.size());

		return oldSize;
	}

	std::array<std::byte, Crypto::nonceSize> MakeNonce(std::uint64_t counter)
	{
		std::array<std::byte, Crypto::nonceSize> nonce{};

		for (std::size_t i = 0; i < sizeof(counter); i++)
			nonce[i] = static_cast<std::byte>(counter >> (8 * i));

		return nonce;
	}
}

CryptoKey::CryptoKey(std::span<const std::byte, size> bytes)
{
	std::copy(bytes.begin(), bytes.end(), m_bytes.begin());
}

CryptoKey CryptoKey::Random()
{
	CryptoKey key;
	Crypto::RandomBytes(key.m_bytes);

	return key;
}

CryptoKey::~CryptoKey()
{
	Crypto::Wipe(m_bytes);
}

CryptoKey CryptoKey::Derive(std::string_view label) const
{
	return HashFor(*this, Purpose::Derive, std::as_bytes(std::span(label)));
}

std::uint64_t CryptoKey::DeriveNumber(std::string_view label) const
{
	return ToNumber(HashFor(*this, Purpose::DeriveNumber, std::as_bytes(std::span(label))));
}

std::uint64_t CryptoKey::Authenticate(std::span<const std::byte> data) const
{
	return ToNumber(HashFor(*this, Purpose::Authenticate, data));
}

std::span<const std::byte, CryptoKey::size> CryptoKey::GetBytes() const
{
	return m_bytes;
}

std::span<std::byte, CryptoKey::size> CryptoKey::GetBytes()
{
	return m_bytes;
}

void Crypto::RandomBytes(std::span<std::byte> data)
{
	Initialize();
	randombytes_buf(data.data(), data.size());
}

void Crypto::Wipe(std::span<std::byte> data)
{
	// needs no initialization, and is called by destructors
	sodium_memzero(data.data(), data.size());
}

NetworkPublicKey Crypto::GetPublicKey(std::span<const std::byte, CryptoKey::size> secret)
{
	Initialize();

	NetworkPublicKey publicKey;
	const int result = crypto_scalarmult_base(ToUnsigned(publicKey.bytes.data()), ToUnsigned(secret.data()));
	THROW_INTERNAL_ERROR_IF("Failed to compute a public key", result != 0);

	return publicKey;
}

std::optional<CryptoKey> Crypto::Exchange(std::span<const std::byte, CryptoKey::size> secret, const NetworkPublicKey& publicKey)
{
	Initialize();

	CryptoKey shared;

	if (crypto_scalarmult(ToUnsigned(shared.GetBytes().data()), ToUnsigned(secret.data()), ToUnsigned(publicKey.bytes.data())) != 0)
		return {};

	return shared;
}

CryptoKey Crypto::Hash(std::initializer_list<std::span<const std::byte>> parts)
{
	return HashParts(nullptr, parts);
}

CryptoKey Crypto::Hash(const CryptoKey& key, std::initializer_list<std::span<const std::byte>> parts)
{
	return HashParts(&key, parts);
}

void Crypto::Encrypt(const CryptoKey& key, std::span<const std::byte, nonceSize> nonce, std::span<const std::byte> visible,
	std::span<const std::byte> content, std::vector<std::byte>& output)
{
	Initialize();

	const std::size_t oldSize = Grow(output, content.size() + CryptoChannel::tagSize, visible, content);

	crypto_aead_xchacha20poly1305_ietf_encrypt(ToUnsigned(output.data() + oldSize), nullptr, ToUnsigned(content.data()), content.size(),
		ToUnsigned(visible.data()), visible.size(), nullptr, ToUnsigned(nonce.data()), ToUnsigned(key.GetBytes().data()));
}

bool Crypto::Decrypt(const CryptoKey& key, std::span<const std::byte, nonceSize> nonce, std::span<const std::byte> visible,
	std::span<const std::byte> sealed, std::vector<std::byte>& output)
{
	Initialize();

	if (sealed.size() < CryptoChannel::tagSize)
		return false;

	const std::size_t oldSize = Grow(output, sealed.size() - CryptoChannel::tagSize, visible, sealed);

	// compares the tag in constant time
	if (crypto_aead_xchacha20poly1305_ietf_decrypt(ToUnsigned(output.data() + oldSize), nullptr, nullptr, ToUnsigned(sealed.data()), sealed.size(),
		ToUnsigned(visible.data()), visible.size(), ToUnsigned(nonce.data()), ToUnsigned(key.GetBytes().data())) != 0)
	{
		output.resize(oldSize);
		return false;
	}

	return true;
}

CryptoChannel::CryptoChannel(const CryptoKey& sendKey, const CryptoKey& receiveKey)
	:
	m_sendKey(sendKey),
	m_receiveKey(receiveKey)
{

}

void CryptoChannel::Seal(std::uint64_t counter, std::span<const std::byte> visible, std::span<const std::byte> content, std::vector<std::byte>& output) const
{
	Crypto::Encrypt(m_sendKey, MakeNonce(counter), visible, content, output);
}

bool CryptoChannel::Open(std::uint64_t counter, std::span<const std::byte> visible, std::span<const std::byte> sealed, std::vector<std::byte>& output) const
{
	return Crypto::Decrypt(m_receiveKey, MakeNonce(counter), visible, sealed, output);
}
