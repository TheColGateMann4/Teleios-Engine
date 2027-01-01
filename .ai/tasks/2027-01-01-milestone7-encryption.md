# Milestone 7: encryption and admission

Plan from 2027-01-01, all parts are written. What differs from it is under "As built". Facts with lines: [network-encryption.md](../research/network-encryption.md). D1 to D12 are its open decisions. **The user decided D2, D7, D8 and that encryption can't be turned off on 2027-01-01**, all as written here. The others are decisions of the main agent.

## Decisions

| | Decision | Why |
| --- | --- | --- |
| D1 | Against attackers who read, change, inject and replay traffic on the way. Not against the host of a peer session | The realistic case for a game |
| D2 | The server has a key pair. The client gets the public key from the application (`SetServerKey`). Without one it refuses to connect, unless the application allows unknown servers explicitly | Key exchange alone doesn't stop a man in the middle. Where the key comes from (build, server list, backend) is up to the game |
| D3 | Key exchange inside the existing handshake, protocol version 2 | Credentials and machine ids are encrypted from the start |
| D4 | 64-bit counter for each direction as nonce, a key for each direction, existing window of 1024 | Fits loss and reordering, no wrap |
| D5 | TCP frames use the same authenticated encryption with a counter, not `secretstream` | One code path to test. An end without an authenticated Close counts as a lost connection |
| D6 | At the transports: `UdpConnection::Finish` / `Receive`, `TcpTransport::Queue` / `Receive` | Acks, heartbeats and Close are covered, and the network simulation sees encrypted data |
| D7 | Peers trust their host, which hands out a secret for each pair | The host is the introducer already. End to end would need identities of members |
| D8 | The connection is encrypted first, then the client sends its credentials, and the application accepts or refuses, also later. The connected handlers run after that | A database can be asked. No state before the address is proven |
| D9 | New `DisconnectReason::Refused`, with the text of the application | Smallest change for games |
| D10 | A connection stays bound to its address | As today |
| D11 | Tests inject raw datagrams, no new options in `NetworkSimulation` | As the existing ones |
| D12 | The DLL of libsodium from vcpkg | As the other libraries |

There is no switch to turn encryption off. A second, unencrypted path would be one more thing to get wrong.

## Handshake

Modelled on Noise NK. Primitives only from libsodium: X25519 (`crypto_scalarmult`, which fails on weak keys), BLAKE2b (`crypto_generichash`) and XChaCha20-Poly1305.

1. Client, `ConnectRequest` (stays 1200 bytes) and TCP Hello: its one-time public key.
2. Server, `Challenge`: as today without state. The cookie also covers the key of the client.
3. Client, `Response`: as today, with the key again.
4. Server, `Accept`: its one-time public key, then encrypted the token and the machine id.

Both sides derive the two keys from: one-time with one-time, one-time of the client with the long-term key of the server, and a hash of everything both sent before (versions, nonces, public keys). Only the owner of the long-term key can write an `Accept` which opens, so the client knows the server before it sends credentials.

- The part of a datagram which stays readable (magic, kind, a public connection id, counter) goes in as additional data. The secret token isn't sent in clear anymore.
- Decrypt first. Duplicates, acks and timeouts only change after that, otherwise a forged counter moves the window.
- A resend is a new datagram with a new counter. A repeated `Accept` is the stored one, never encrypted again under the same nonce.
- `Deny` can't be authenticated before keys exist. The client treats it as a hint and keeps trying until its timeout.
- One-time secrets are wiped with `sodium_memzero` as soon as the keys are derived.

## Parts, each a commit

1. libsodium behind `Src/Networking/Socket/Crypto.{h,cpp}`: key pair, derivation, seal and open with a counter. Tests with fixed values, changed bytes, a wrong counter and a wrong direction.
2. UDP: handshake, payload and Close. Smaller `GetMaxUnreliableSize`. Tests with changed, replayed, injected and truncated datagrams, also with delay and loss.
3. TCP with the same.
4. Peers: keys from the secret of each pair, which `Introduction` carries over the encrypted connection to the host. Also fixes `UdpTransport::HandlePayload`, which binds a punching connection to an address by the token alone.
5. Admission: `SetCredentials` on the client, a handler with an answer object like `NetworkResponder` on the server, a timeout, a limit for waiting clients and for the size of the credentials.
6. Sample, `ARCHITECTURE.md` (section "Networking", "Network security" in the known traps), `ROADMAP.md`.

## As built

- UDP and peers are one commit, as they share `UdpTransport`.
- The accept also holds the public key of the server, so a client can say that it met another one. It repeats stamp and cookie in clear, as the server may answer an earlier response than the last.
- A deny ends the attempt after 1 s without an accept, not only at the timeout: otherwise a full server would take 10 s to tell.
- Admission is in `MessageLayer`, as two reliable messages. 16 places for waiting connections, 4096 bytes of credentials. The client gives up after twice its timeout.
- The security review led to: several connections of one address with a probe of the older ones, an answer to every different challenge, and punched connections which follow authentic datagrams.
- Left: the secret of a pair passes through message buffers which are not wiped.

Voice comes after this. Have part 1 and 2 reviewed by a second agent with fresh eyes: errors here don't show in tests.
