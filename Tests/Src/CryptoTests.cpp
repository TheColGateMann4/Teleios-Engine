// keys, encryption and the key exchange. The fixed values were computed without libsodium, with Python
// (hashlib.blake2b, and an own X25519 and XChaCha20-Poly1305 which give the published vectors too)
#include "Networking/NetworkKeys.h"
#include "Networking/Socket/Crypto.h"
#include "Networking/Socket/SecureHandshake.h"

#include <doctest/doctest.h>

namespace
{
	using Bytes = std::vector<std::byte>;

	Bytes FromHex(std::string_view text)
	{
		const auto getValue = [](char digit) { return digit <= '9' ? digit - '0' : digit - 'a' + 10; };
		Bytes bytes;

		for (std::size_t i = 0; i + 1 < text.size(); i += 2)
			bytes.push_back(static_cast<std::byte>(getValue(text[i]) << 4 | getValue(text[i + 1])));

		return bytes;
	}

	Bytes ToBytes(std::string_view text)
	{
		const auto bytes = std::as_bytes(std::span(text));

		return Bytes(bytes.begin(), bytes.end());
	}

	Bytes Copy(std::span<const std::byte> data)
	{
		return Bytes(data.begin(), data.end());
	}

	// first, first + 1 and so on
	Bytes Counting(std::size_t size, unsigned int first)
	{
		Bytes bytes(size);

		for (std::size_t i = 0; i < size; i++)
			bytes[i] = static_cast<std::byte>(first + i);

		return bytes;
	}

	CryptoKey ToKey(const Bytes& bytes)
	{
		REQUIRE(bytes.size() == CryptoKey::size);

		return CryptoKey(std::span<const std::byte, CryptoKey::size>(bytes.data(), CryptoKey::size));
	}

	NetworkPublicKey ToPublicKey(const Bytes& bytes)
	{
		NetworkPublicKey key;
		REQUIRE(bytes.size() == key.bytes.size());
		std::copy(bytes.begin(), bytes.end(), key.bytes.begin());

		return key;
	}

	NetworkKeyPair ToKeyPair(const Bytes& bytes)
	{
		REQUIRE(bytes.size() == NetworkKeyPair::secretSize);

		return NetworkKeyPair::FromSecret(std::span<const std::byte, NetworkKeyPair::secretSize>(bytes.data(), NetworkKeyPair::secretSize));
	}

	bool AreEqual(const CryptoKey& key, const Bytes& bytes)
	{
		return std::equal(bytes.begin(), bytes.end(), key.GetBytes().begin(), key.GetBytes().end());
	}

	// points of low order, as libsodium lists them, also with the unused bit set
	std::vector<NetworkPublicKey> GetWeakKeys()
	{
		const std::string_view texts[] = {
			"0000000000000000000000000000000000000000000000000000000000000000",
			"0100000000000000000000000000000000000000000000000000000000000000",
			"e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800",
			"5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157",
			"ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
			"edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
			"eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f" };

		std::vector<NetworkPublicKey> keys;

		for (const std::string_view text : texts)
		{
			NetworkPublicKey key = ToPublicKey(FromHex(text));
			keys.push_back(key);
			key.bytes.back() |= std::byte{ 0x80 };
			keys.push_back(key);
		}

		return keys;
	}

	// the accept as the description of the handshake says it, not as the code makes it
	struct ByHand
	{
		Bytes accept;
		CryptoKey clientToServer;
		CryptoKey serverToClient;
	};

	ByHand MakeAcceptByHand(const NetworkKeyPair& serverKey, const NetworkKeyPair& oneTimeKey, const NetworkPublicKey& client,
		const Bytes& transcript, const Bytes& content)
	{
		const std::optional<CryptoKey> first = Crypto::Exchange(oneTimeKey.GetSecret(), client);
		const std::optional<CryptoKey> second = Crypto::Exchange(serverKey.GetSecret(), client);
		REQUIRE(first);
		REQUIRE(second);

		Bytes length(8);
		length[0] = static_cast<std::byte>(transcript.size());

		const CryptoKey transcriptHash = Crypto::Hash({ ToBytes("teleios handshake 1"), length, transcript, client.bytes,
			oneTimeKey.GetPublicKey().bytes, serverKey.GetPublicKey().bytes });
		const CryptoKey master = Crypto::Hash(transcriptHash, { first->GetBytes(), second->GetBytes() });
		const CryptoKey acceptKey = master.Derive("accept");

		ByHand result{ Copy(oneTimeKey.GetPublicKey().bytes), master.Derive("client to server"), master.Derive("server to client") };
		result.accept.insert(result.accept.end(), serverKey.GetPublicKey().bytes.begin(), serverKey.GetPublicKey().bytes.end());
		CryptoChannel(acceptKey, acceptKey).Seal(0, result.accept, content, result.accept);

		return result;
	}

	// what one side seals, the other one opens
	bool CanTalk(const CryptoChannel& sender, const CryptoChannel& receiver)
	{
		const Bytes content = ToBytes("hello");
		Bytes sealed;
		sender.Seal(5, {}, content, sealed);

		Bytes opened;
		return receiver.Open(5, {}, sealed, opened) && opened == content;
	}
}

TEST_SUITE("Crypto")
{
	TEST_CASE("X25519 gives the vectors of RFC 7748")
	{
		const Bytes alice = FromHex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
		const Bytes bob = FromHex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb");
		const NetworkKeyPair aliceKey = ToKeyPair(alice);
		const NetworkKeyPair bobKey = ToKeyPair(bob);

		CHECK(aliceKey.GetPublicKey().ToString() == "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");
		CHECK(bobKey.GetPublicKey().ToString() == "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");

		const Bytes shared = FromHex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
		const std::optional<CryptoKey> first = Crypto::Exchange(aliceKey.GetSecret(), bobKey.GetPublicKey());
		const std::optional<CryptoKey> second = Crypto::Exchange(bobKey.GetSecret(), aliceKey.GetPublicKey());
		REQUIRE(first);
		REQUIRE(second);
		CHECK(AreEqual(*first, shared));
		CHECK(AreEqual(*second, shared));

		const Bytes scalar = FromHex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4");
		const std::optional<CryptoKey> result = Crypto::Exchange(ToKeyPair(scalar).GetSecret(),
			ToPublicKey(FromHex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c")));
		REQUIRE(result);
		CHECK(AreEqual(*result, FromHex("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552")));

		for (const NetworkPublicKey& weak : GetWeakKeys())
			CHECK_FALSE(Crypto::Exchange(aliceKey.GetSecret(), weak));
	}

	TEST_CASE("XChaCha20-Poly1305 gives the vector of the draft")
	{
		// draft-irtf-cfrg-xchacha, A.3
		const CryptoKey key = ToKey(Counting(32, 0x80));
		const Bytes nonceBytes = Counting(Crypto::nonceSize, 0x40);
		const std::span<const std::byte, Crypto::nonceSize> nonce(nonceBytes.data(), Crypto::nonceSize);
		const Bytes visible = FromHex("50515253c0c1c2c3c4c5c6c7");
		const Bytes content = ToBytes("Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.");
		const Bytes expected = FromHex(
			"bd6d179d3e83d43b9576579493c0e939572a1700252bfaccbed2902c21396cbb731c7f1b0b4aa6440bf3a82f4eda7e39ae64c6708c54c216cb96b72e1213b452"
			"2f8c9ba40db5d945b11b69b982c1bb9e3f3fac2bc369488f76b2383565d3fff921f9664c97637da9768812f615c68b13b52e"
			"c0875924c1c7987947deafd8780acf49");

		Bytes sealed;
		Crypto::Encrypt(key, nonce, visible, content, sealed);
		CHECK(sealed == expected);

		Bytes opened;
		CHECK(Crypto::Decrypt(key, nonce, visible, expected, opened));
		CHECK(opened == content);
	}

	TEST_CASE("Derived keys and hashes")
	{
		const CryptoKey key = ToKey(Counting(32, 0));

		CHECK(AreEqual(key.Derive("accept"), FromHex("24ee1901aee7c012cb25d39ec9d1da9daf8ce0a5bbb8585de86ca2da5b3e4eb0")));
		CHECK(key.DeriveNumber("accept") == 0xee11b0981fd6d305ull);
		CHECK(key.Authenticate(ToBytes("accept")) == 0xb1100bc2469c20c0ull);

		const Bytes label = ToBytes("teleios handshake 1");
		const std::span<const std::byte> first = std::span(label).first(7);
		const std::span<const std::byte> rest = std::span(label).subspan(7);
		CHECK(AreEqual(Crypto::Hash({ first, rest }), FromHex("8d5b24d071405b2ec53fb7d153b85a9d2f0086c6177c75c4011b918cf54c75b0")));
		CHECK(AreEqual(Crypto::Hash(key, { first, rest }), FromHex("8af8d0da34cee221ca0a422e3485227e144cd95987cef15267d34674f166153a")));

		CHECK_FALSE(AreEqual(CryptoKey::Random(), Copy(CryptoKey::Random().GetBytes())));
	}

	TEST_CASE("Channel seals with its counter and refuses every change")
	{
		const CryptoKey key = ToKey(Counting(32, 0));
		const CryptoKey other = ToKey(Counting(32, 1));
		const CryptoChannel client(key, other);
		const CryptoChannel server(other, key);
		const Bytes visible = ToBytes("head");
		const Bytes content = ToBytes("content");
		constexpr std::uint64_t counter = 0x0102030405060708ull;

		// appended to what is there
		Bytes sealed = ToBytes("x");
		client.Seal(counter, visible, content, sealed);
		CHECK(Copy(std::span(sealed).subspan(1)) == FromHex("332b9f1bf5577320b2aaa70891a42d93d3e5153878c0cc"));
		sealed.erase(sealed.begin());

		const Bytes before = ToBytes("before");
		Bytes output = before;
		REQUIRE(server.Open(counter, visible, sealed, output));
		CHECK(Copy(std::span(output).first(before.size())) == before);
		CHECK(Copy(std::span(output).subspan(before.size())) == content);

		const auto isRefused = [&](const CryptoChannel& receiver, std::uint64_t number, const Bytes& seen, std::span<const std::byte> data)
			{
				Bytes opened = before;
				return !receiver.Open(number, seen, data, opened) && opened == before;
			};

		for (std::size_t i = 0; i < sealed.size(); i++)
		{
			Bytes changed = sealed;
			changed[i] ^= std::byte{ 1 };
			CHECK(isRefused(server, counter, visible, changed));
		}

		for (std::size_t i = 0; i < visible.size(); i++)
		{
			Bytes changed = visible;
			changed[i] ^= std::byte{ 1 };
			CHECK(isRefused(server, counter, changed, sealed));
		}

		for (std::size_t size = 0; size < sealed.size(); size++)
			CHECK(isRefused(server, counter, visible, std::span(sealed).first(size)));

		CHECK(isRefused(server, counter + 1, visible, sealed));
		CHECK(isRefused(server, counter ^ (1ull << 63), visible, sealed));
		CHECK(isRefused(server, counter, {}, sealed));

		// its own message sent back, and the direction of another connection
		CHECK(isRefused(client, counter, visible, sealed));
		CHECK(isRefused(CryptoChannel(key, ToKey(Counting(32, 2))), counter, visible, sealed));

		// nothing but the tag
		Bytes empty;
		client.Seal(1, {}, {}, empty);
		CHECK(empty.size() == CryptoChannel::tagSize);

		Bytes nothing;
		CHECK(server.Open(1, {}, empty, nothing));
		CHECK(nothing.empty());
		empty[0] ^= std::byte{ 1 };
		CHECK_FALSE(server.Open(1, {}, empty, nothing));
	}

	TEST_CASE("Channel takes spans of its own output")
	{
		const CryptoKey key = CryptoKey::Random();
		const CryptoChannel channel(key, key);

		Bytes buffer = Counting(100, 0);
		buffer.shrink_to_fit(); // so it has to move
		const std::span<const std::byte> visible = std::span(buffer).first(20);
		const std::span<const std::byte> content = std::span(buffer).subspan(20);
		channel.Seal(3, visible, content, buffer);
		REQUIRE(buffer.size() == 100 + 80 + CryptoChannel::tagSize);
		CHECK(Copy(std::span(buffer).first(100)) == Counting(100, 0));

		buffer.shrink_to_fit();
		REQUIRE(channel.Open(3, std::span(buffer).first(20), std::span(buffer).subspan(100), buffer));
		CHECK(Copy(std::span(buffer).last(80)) == Counting(80, 20));
	}

	TEST_CASE("Public keys as text")
	{
		const NetworkPublicKey key = NetworkKeyPair::Generate().GetPublicKey();
		CHECK_FALSE(key.IsNull());
		CHECK(NetworkPublicKey{}.IsNull());
		CHECK(NetworkPublicKey{}.ToString() == std::string(64, '0'));

		const std::string text = key.ToString();
		CHECK(text.size() == 64);
		CHECK(NetworkPublicKey::FromString(text) == key);

		const NetworkPublicKey counting = ToPublicKey(Counting(32, 0xA0));
		CHECK(NetworkPublicKey::FromString("A0A1A2A3A4A5A6A7A8A9AAABACADAEAFB0B1B2B3B4B5B6B7B8B9BABBBCBDBEBF") == counting);
		CHECK(counting.ToString() == "a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf");

		CHECK_FALSE(NetworkPublicKey::FromString(""));
		CHECK_FALSE(NetworkPublicKey::FromString(text.substr(1)));
		CHECK_FALSE(NetworkPublicKey::FromString(text + "0"));
		CHECK_FALSE(NetworkPublicKey::FromString(" " + text.substr(1)));

		for (const char bad : { 'g', 'G', '-', ' ', '\0' })
		{
			std::string changed = text;
			changed.back() = bad;
			CHECK_FALSE(NetworkPublicKey::FromString(changed));
		}
	}

	TEST_CASE("Key pair from its secret")
	{
		const NetworkKeyPair keyPair = NetworkKeyPair::Generate();
		const NetworkKeyPair again = NetworkKeyPair::FromSecret(keyPair.GetSecret());

		CHECK(again.GetPublicKey() == keyPair.GetPublicKey());
		CHECK(Copy(again.GetSecret()) == Copy(keyPair.GetSecret()));
		CHECK_FALSE(NetworkKeyPair::Generate().GetPublicKey() == keyPair.GetPublicKey());
	}

	TEST_CASE("Handshake gives both sides the same keys")
	{
		const NetworkKeyPair serverKey = NetworkKeyPair::Generate();
		const Bytes transcript = ToBytes("teleios udp 2 and what was sent");
		const Bytes content = ToBytes("token and machine");

		const ClientHandshake client;
		const std::optional<ServerHandshake::Result> server = ServerHandshake::MakeAccept(serverKey, client.GetOneTimeKey(), transcript, content);
		REQUIRE(server);
		CHECK(server->accept.size() == ServerHandshake::acceptOverhead + content.size());

		// with the key of the server, and without knowing it
		for (const std::optional<NetworkPublicKey>& expected : { std::optional(serverKey.GetPublicKey()), std::optional<NetworkPublicKey>() })
		{
			const std::optional<ClientHandshake::Result> result = client.OpenAccept(server->accept, expected, transcript);
			REQUIRE(result);
			CHECK(result->content == content);
			CHECK(result->serverKey == serverKey.GetPublicKey());
			CHECK(CanTalk(result->channel, server->channel));
			CHECK(CanTalk(server->channel, result->channel));
			CHECK_FALSE(CanTalk(server->channel, server->channel));
			CHECK_FALSE(CanTalk(result->channel, result->channel));
		}

		// another connection has other keys
		const std::optional<ServerHandshake::Result> second = ServerHandshake::MakeAccept(serverKey, client.GetOneTimeKey(), transcript, content);
		REQUIRE(second);
		CHECK_FALSE(second->accept == server->accept);
		CHECK_FALSE(CanTalk(second->channel, client.OpenAccept(server->accept, {}, transcript)->channel));

		// empty content
		const std::optional<ServerHandshake::Result> empty = ServerHandshake::MakeAccept(serverKey, client.GetOneTimeKey(), {}, {});
		REQUIRE(empty);
		CHECK(empty->accept.size() == ServerHandshake::acceptOverhead);
		CHECK(client.OpenAccept(empty->accept, serverKey.GetPublicKey(), {}));
	}

	TEST_CASE("Handshake follows its description")
	{
		const NetworkKeyPair serverKey = NetworkKeyPair::Generate();
		const ClientHandshake client;
		const Bytes transcript = ToBytes("teleios tcp 2");
		const Bytes content = ToBytes("content");
		const ByHand server = MakeAcceptByHand(serverKey, NetworkKeyPair::Generate(), client.GetOneTimeKey(), transcript, content);

		const std::optional<ClientHandshake::Result> result = client.OpenAccept(server.accept, serverKey.GetPublicKey(), transcript);
		REQUIRE(result);
		CHECK(result->content == content);

		const CryptoChannel channel(server.serverToClient, server.clientToServer);
		CHECK(CanTalk(result->channel, channel));
		CHECK(CanTalk(channel, result->channel));
	}

	TEST_CASE("Handshake refuses other servers and changes")
	{
		const NetworkKeyPair serverKey = NetworkKeyPair::Generate();
		const NetworkKeyPair impostorKey = NetworkKeyPair::Generate();
		const Bytes transcript = ToBytes("teleios udp 2");
		const Bytes content = ToBytes("content");

		const ClientHandshake client;
		const std::optional<ServerHandshake::Result> server = ServerHandshake::MakeAccept(serverKey, client.GetOneTimeKey(), transcript, content);
		const std::optional<ServerHandshake::Result> impostor = ServerHandshake::MakeAccept(impostorKey, client.GetOneTimeKey(), transcript, content);
		REQUIRE(server);
		REQUIRE(impostor);

		const std::optional<NetworkPublicKey> expected = serverKey.GetPublicKey();
		CHECK_FALSE(client.OpenAccept(server->accept, impostorKey.GetPublicKey(), transcript));
		CHECK_FALSE(client.OpenAccept(impostor->accept, expected, transcript));

		// claims to be the server without having its secret
		Bytes claimed = impostor->accept;
		std::copy(expected->bytes.begin(), expected->bytes.end(), claimed.begin() + NetworkPublicKey::size);
		CHECK_FALSE(client.OpenAccept(claimed, expected, transcript));
		CHECK_FALSE(client.OpenAccept(claimed, {}, transcript));

		for (std::size_t i = 0; i < server->accept.size(); i++)
		{
			Bytes changed = server->accept;
			changed[i] ^= std::byte{ 1 };
			CHECK_FALSE(client.OpenAccept(changed, expected, transcript));
			CHECK_FALSE(client.OpenAccept(changed, {}, transcript));
		}

		for (std::size_t size = 0; size < server->accept.size(); size++)
			CHECK_FALSE(client.OpenAccept(std::span(server->accept).first(size), expected, transcript));

		Bytes longer = server->accept;
		longer.push_back(std::byte{ 0 });
		CHECK_FALSE(client.OpenAccept(longer, expected, transcript));

		CHECK_FALSE(client.OpenAccept(server->accept, expected, ToBytes("teleios tcp 2")));
		CHECK_FALSE(client.OpenAccept(server->accept, expected, {}));
		CHECK_FALSE(ClientHandshake().OpenAccept(server->accept, expected, transcript));

		// weak keys in either direction
		for (const NetworkPublicKey& weak : GetWeakKeys())
		{
			CHECK_FALSE(ServerHandshake::MakeAccept(serverKey, weak, transcript, content));

			for (const std::size_t offset : { std::size_t{ 0 }, NetworkPublicKey::size })
			{
				Bytes changed = server->accept;
				std::copy(weak.bytes.begin(), weak.bytes.end(), changed.begin() + offset);
				CHECK_FALSE(client.OpenAccept(changed, {}, transcript));
			}
		}

		// none of that spoiled the handshake
		CHECK(client.OpenAccept(server->accept, expected, transcript));
	}
}
