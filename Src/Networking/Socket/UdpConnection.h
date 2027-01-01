#pragma once
#include "Networking/NetworkTypes.h"
#include "Networking/PacketWriter.h"
#include "Networking/Socket/Crypto.h"
#include "Networking/Socket/MessageFramer.h"

#include <bitset>
#include <deque>

class PacketReader;

// wire format, every datagram starts with the magic and its kind
// connections are encrypted: 'sealed' parts are encrypted and authenticated (SecureHandshake.h, Crypto.h),
// and what stands in front of them can't be changed either
namespace UdpProtocol
{
	inline constexpr std::uint32_t magic = 0x554C4554; // "TELU"
	inline constexpr std::uint16_t version = 2;
	inline constexpr std::size_t maxDatagramSize = 1200;
	inline constexpr std::size_t maxCloseTextSize = 256;

	enum class Kind : std::uint8_t
	{
		ConnectRequest = 1, // version, application version, nonce, one-time key of the client, padding to the max size
		Challenge,          // nonce, stamp, cookie
		Response,           // version, application version, nonce, stamp, cookie, one-time key of the client
		Accept,             // nonce, stamp, cookie, accept of the server. Sealed in it: connection id, machine id of the client
		Deny,               // nonce, reason. Not authenticated, so only a hint
		Payload,            // connection id, counter, sealed: ack, ack bits, stream ack, chunks
		Close,              // connection id, counter, sealed: reason, text
		Punch,              // pair id, machine id of the sender, hash of all of it
		PunchAck,           // the same, answer to a punch
		Select              // the same, the path which the sender has chosen
	};

	enum class Chunk : std::uint8_t
	{
		Stream = 1, // offset, length, bytes
		Unreliable, // length, bytes
		Ping
	};

	inline constexpr std::size_t prefixSize = sizeof(magic) + sizeof(Kind);
	// of payloads and closes, what is sent in clear: prefix, connection id and counter
	inline constexpr std::size_t clearHeaderSize = prefixSize + 2 * sizeof(std::uint64_t);
	// everything of a payload besides its chunks
	inline constexpr std::size_t payloadHeaderSize = clearHeaderSize + 2 * sizeof(std::uint32_t) + sizeof(std::uint64_t) + CryptoChannel::tagSize;
	inline constexpr std::size_t streamHeaderSize = sizeof(Chunk) + sizeof(std::uint64_t) + sizeof(std::uint16_t);
	inline constexpr std::size_t unreliableHeaderSize = sizeof(Chunk) + sizeof(std::uint16_t);
	inline constexpr std::size_t maxSegmentSize = maxDatagramSize - payloadHeaderSize - streamHeaderSize;
	inline constexpr std::size_t maxUnreliableSize = maxDatagramSize - payloadHeaderSize - unreliableHeaderSize;

	PacketWriter Start(Kind kind);
}

// protocol state of one established connection. Has no socket: datagrams go in and come out
class UdpConnection
{
public:
	using Datagrams = std::vector<std::vector<std::byte>>;
	using Messages = std::vector<std::vector<std::byte>>;

	struct CloseNotice
	{
		DisconnectReason reason = DisconnectReason::RemoteRequest;
		std::string text;
	};

	struct Settings
	{
		std::uint64_t connectionId = 0; // public, tells the connections of one address apart
		std::size_t maxMessageSize = 0;
		std::size_t maxQueuedBytes = 0;
		float heartbeatInterval = 1.0f;
		// of the counters of both directions, both sides need the same one. Datagrams carry the counter,
		// acks its low 32 bits, which are called the sequence
		std::uint64_t initialSequence = 0;
	};

	static constexpr std::size_t maxWindow = 512; // segments in flight
	static constexpr std::size_t receiveWindow = maxWindow * UdpProtocol::maxSegmentSize;

	UdpConnection(const Settings& settings, const CryptoChannel& channel);

public:
	// false if too much is waiting to be sent
	bool Queue(std::span<const std::byte> message, NetworkDelivery delivery);

	void Advance(float deltaTime);
	void Ping(); // the next Flush sends something, even without data
	// false if the datagram was not accepted, then nothing has changed. Whole messages are appended
	bool Receive(std::span<const std::byte> datagram, Messages& messages);
	// appends what has to be sent now
	void Flush(Datagrams& datagrams);

public: // end of the connection
	std::vector<std::byte> MakeClose(DisconnectReason reason, std::string_view text);
	// nothing if it was not sent by the other side of this connection
	std::optional<CloseNotice> ReadClose(std::span<const std::byte> datagram) const;

public:
	std::uint64_t GetConnectionId() const;
	bool HasUnsentData() const; // or data which was not acknowledged yet
	bool IsBroken() const; // the stream has a message of a wrong size
	float GetSilence() const; // since the last accepted datagram
	std::uint64_t GetLatestCounter() const; // the highest of those, only grows
	NetworkStatistics GetStatistics() const;
	std::size_t GetBufferedSize() const; // of received data which is not a whole message yet

private:
	struct Segment
	{
		std::uint64_t offset = 0;
		std::size_t size = 0;
		std::uint32_t sequence = 0; // of the datagram it was last sent in
		double sentAt = 0.0;
		bool isAcked = false;
		bool isLost = false;
	};

	struct SentDatagram
	{
		std::uint32_t sequence = 0;
		double sentAt = 0.0;
		bool isAckExpected = false;
		bool hasResentData = false;
		bool isAcked = false;
	};

	struct StreamChunk
	{
		std::uint64_t offset = 0;
		std::span<const std::byte> data;
	};

private:
	void HandleAcks(std::uint32_t ack, std::uint32_t ackBits, std::uint64_t streamAck);
	void AckDatagram(std::uint32_t sequence, bool isNewest);
	void AckSegment(Segment& segment);
	void SampleRoundTrip(double sample);
	void SampleLoss(bool isLost);
	void ReduceWindow(std::uint32_t lostSequence, bool isTimeout);
	void DropAckedSegments();
	void DetectTimeouts();
	void RetireDatagrams();

	void ReceiveStream(const StreamChunk& chunk, Messages& messages);
	void DrainFramer(Messages& messages);

	// header of a datagram, if it is of the kind and of this connection and its counter may still be used
	std::optional<std::uint64_t> ReadClearHeader(PacketReader& reader, UdpProtocol::Kind kind) const;
	bool IsNew(std::uint64_t counter) const;

	PacketWriter Start(UdpProtocol::Kind kind) const; // the clear header, with the next counter
	PacketWriter StartPayload() const;
	// seals everything after the clear header and takes the counter
	std::vector<std::byte> Protect(std::span<const std::byte> datagram, bool isAckExpected, bool hasResentData);
	void Finish(PacketWriter&& writer, bool isAckExpected, bool hasResentData, Datagrams& datagrams);
	std::uint64_t GetAckedOffset() const;

private:
	Settings m_settings;
	CryptoChannel m_channel;
	double m_time = 0.0;
	float m_silence = 0.0f;
	float m_sinceHeartbeat = 0.0f;

	// sending
	std::uint64_t m_nextCounter = 0;
	std::vector<std::byte> m_stream; // bytes from m_streamStart on
	std::uint64_t m_streamStart = 0;
	std::uint64_t m_sendNext = 0; // first byte which was never sent
	std::deque<Segment> m_segments; // in order of offsets
	std::deque<SentDatagram> m_sent; // with consecutive sequences
	std::deque<std::vector<std::byte>> m_unreliable;
	std::size_t m_unreliableBytes = 0;
	Datagrams m_ready; // acks which could not wait for Flush

	// congestion and timing
	float m_window = 32.0f;
	float m_slowStartEnd = static_cast<float>(maxWindow);
	std::uint32_t m_recoverySequence = 0; // losses of earlier datagrams were already reacted to
	std::uint32_t m_largestAcked = 0;
	float m_roundTrip = 0.0f;
	float m_roundTripVariation = 0.0f;
	bool m_hasRoundTrip = false;
	float m_backoff = 1.0f;
	float m_loss = 0.0f;
	std::uint32_t m_lossSamples = 0;

	// receiving
	std::uint64_t m_latestReceived = 0;
	std::bitset<1024> m_received;
	std::uint32_t m_owedAcks = 0;
	std::uint64_t m_receiveBase = 0; // first byte which has not arrived
	std::vector<std::byte> m_ring; // data after a gap, allocated when needed
	std::map<std::uint64_t, std::uint64_t> m_ranges; // start and end of what is in the ring
	MessageFramer m_framer;

	std::uint64_t m_bytesSent = 0;
	std::uint64_t m_bytesReceived = 0;
};
