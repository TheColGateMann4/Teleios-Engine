#pragma once
#include "Networking/NetworkKeys.h"
#include "Networking/Socket/Crypto.h"

// key exchange modelled on Noise NK: one-time keys of both sides, and the long-term key of the server
// 'transcript' is everything both sides sent before, in any fixed order. It has to be the same on both sides
// accept: one-time key of the server, its public key, sealed content

// of the client. Kept until an accept was opened, then destroyed
class ClientHandshake
{
public:
	struct Result
	{
		CryptoChannel channel;
		NetworkPublicKey serverKey;
		std::vector<std::byte> content;
	};

	ClientHandshake();

public:
	const NetworkPublicKey& GetOneTimeKey() const;
	// nothing if it isn't from the owner of the expected key, or was changed. Another one can be tried after that
	// without an expected key every server is taken
	std::optional<Result> OpenAccept(std::span<const std::byte> accept, const std::optional<NetworkPublicKey>& expectedKey, std::span<const std::byte> transcript) const;

private:
	NetworkKeyPair m_oneTimeKey;
};

// of the server, without state
namespace ServerHandshake
{
	inline constexpr std::size_t acceptOverhead = 2 * NetworkPublicKey::size + CryptoChannel::tagSize;

	struct Result
	{
		CryptoChannel channel;
		std::vector<std::byte> accept; // to be sent again as it is
	};

	// nothing if the key of the client can't be used
	std::optional<Result> MakeAccept(const NetworkKeyPair& serverKey, const NetworkPublicKey& clientOneTimeKey, std::span<const std::byte> transcript, std::span<const std::byte> content);
}
