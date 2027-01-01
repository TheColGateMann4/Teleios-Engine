#include "SecureHandshake.h"

#include <algorithm>

namespace
{
	constexpr std::size_t keysSize = 2 * NetworkPublicKey::size; // in front of the sealed content

	struct Keys
	{
		CryptoKey accept;
		CryptoKey clientToServer;
		CryptoKey serverToClient;
	};

	// the same on both sides, each makes the two exchanges with the secret it has
	Keys DeriveKeys(const CryptoKey& oneTimeExchange, const CryptoKey& serverExchange, std::span<const std::byte> transcript,
		const NetworkPublicKey& clientOneTimeKey, const NetworkPublicKey& serverOneTimeKey, const NetworkPublicKey& serverKey)
	{
		constexpr std::string_view label = "teleios handshake 1";

		// so the transcript can't run into the keys
		std::array<std::byte, sizeof(std::uint64_t)> length{};

		for (std::size_t i = 0; i < length.size(); i++)
			length[i] = static_cast<std::byte>(static_cast<std::uint64_t>(transcript.size()) >> (8 * i));

		const CryptoKey transcriptHash = Crypto::Hash({ std::as_bytes(std::span(label)), length, transcript,
			clientOneTimeKey.bytes, serverOneTimeKey.bytes, serverKey.bytes });
		const CryptoKey master = Crypto::Hash(transcriptHash, { oneTimeExchange.GetBytes(), serverExchange.GetBytes() });

		return { master.Derive("accept"), master.Derive("client to server"), master.Derive("server to client") };
	}

	NetworkPublicKey ReadKey(std::span<const std::byte> data)
	{
		NetworkPublicKey key;
		std::copy_n(data.begin(), NetworkPublicKey::size, key.bytes.begin());

		return key;
	}
}

ClientHandshake::ClientHandshake()
	:
	m_oneTimeKey(NetworkKeyPair::Generate())
{

}

const NetworkPublicKey& ClientHandshake::GetOneTimeKey() const
{
	return m_oneTimeKey.GetPublicKey();
}

std::optional<ClientHandshake::Result> ClientHandshake::OpenAccept(std::span<const std::byte> accept,
	const std::optional<NetworkPublicKey>& expectedKey, std::span<const std::byte> transcript) const
{
	if (accept.size() < ServerHandshake::acceptOverhead)
		return {};

	const NetworkPublicKey serverOneTimeKey = ReadKey(accept);
	const NetworkPublicKey serverKey = ReadKey(accept.subspan(NetworkPublicKey::size));

	if (expectedKey && serverKey != *expectedKey)
		return {};

	const std::optional<CryptoKey> oneTimeExchange = Crypto::Exchange(m_oneTimeKey.GetSecret(), serverOneTimeKey);
	const std::optional<CryptoKey> serverExchange = Crypto::Exchange(m_oneTimeKey.GetSecret(), serverKey);

	if (!oneTimeExchange || !serverExchange)
		return {};

	const Keys keys = DeriveKeys(*oneTimeExchange, *serverExchange, transcript, GetOneTimeKey(), serverOneTimeKey, serverKey);

	// only the owner of the server key can have made something which opens
	std::vector<std::byte> content;

	if (!CryptoChannel(keys.accept, keys.accept).Open(0, accept.first(keysSize), accept.subspan(keysSize), content))
		return {};

	return Result{ CryptoChannel(keys.clientToServer, keys.serverToClient), serverKey, std::move(content) };
}

std::optional<ServerHandshake::Result> ServerHandshake::MakeAccept(const NetworkKeyPair& serverKey, const NetworkPublicKey& clientOneTimeKey,
	std::span<const std::byte> transcript, std::span<const std::byte> content)
{
	// fails for a key which can't be used, before a key pair is made for it
	const std::optional<CryptoKey> serverExchange = Crypto::Exchange(serverKey.GetSecret(), clientOneTimeKey);

	if (!serverExchange)
		return {};

	const NetworkKeyPair oneTimeKey = NetworkKeyPair::Generate();
	const std::optional<CryptoKey> oneTimeExchange = Crypto::Exchange(oneTimeKey.GetSecret(), clientOneTimeKey);

	if (!oneTimeExchange)
		return {};

	const Keys keys = DeriveKeys(*oneTimeExchange, *serverExchange, transcript, clientOneTimeKey, oneTimeKey.GetPublicKey(), serverKey.GetPublicKey());

	std::vector<std::byte> accept;
	accept.reserve(acceptOverhead + content.size());
	accept.insert(accept.end(), oneTimeKey.GetPublicKey().bytes.begin(), oneTimeKey.GetPublicKey().bytes.end());
	accept.insert(accept.end(), serverKey.GetPublicKey().bytes.begin(), serverKey.GetPublicKey().bytes.end());

	// the key is of this accept alone, so the counter is not used twice
	CryptoChannel(keys.accept, keys.accept).Seal(0, accept, content, accept);

	return Result{ CryptoChannel(keys.serverToClient, keys.clientToServer), std::move(accept) };
}
