#pragma once
#include "Networking/NetworkTypes.h"
#include "Networking/PacketWriter.h"
#include "Networking/Socket/MessageFramer.h"

#include <bitset>
#include <deque>

// wire format, every datagram starts with the magic and its kind
namespace UdpProtocol
{
	inline constexpr std::uint32_t magic = 0x554C4554; // "TELU"
	inline constexpr std::uint16_t version = 1;
	inline constexpr std::size_t maxDatagramSize = 1200;
	inline constexpr std::size_t maxCloseTextSize = 256;

	enum class Kind : std::uint8_t
	{
		ConnectRequest = 1, // version, application version, nonce, padding to the max size
		Challenge,          // nonce, stamp, cookie
		Response,           // version, application version, nonce, stamp, cookie
		Accept,             // nonce, token, machine id of the client
		Deny,               // nonce, reason
		Payload,            // token, sequence, ack, ack bits, stream ack, chunks
		Close,              // token, reason, text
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
	inline constexpr std::size_t payloadHeaderSize = prefixSize + sizeof(std::uint64_t) + 3 * sizeof(std::uint32_t) + sizeof(std::uint64_t);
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

	struct Settings
	{
		std::uint64_t token = 0;
		std::size_t maxMessageSize = 0;
		std::size_t maxQueuedBytes = 0;
		float heartbeatInterval = 1.0f;
		std::uint32_t initialSequence = 0; // both sides need the same one
	};

	static constexpr std::size_t maxWindow = 512; // segments in flight
	static constexpr std::size_t receiveWindow = maxWindow * UdpProtocol::maxSegmentSize;

	explicit UdpConnection(const Settings& settings);

public:
	// false if too much is waiting to be sent
	bool Queue(std::span<const std::byte> message, NetworkDelivery delivery);

	void Advance(float deltaTime);
	void Ping(); // the next Flush sends something, even without data
	// false if the datagram was not accepted, then nothing has changed. Whole messages are appended
	bool Receive(std::span<const std::byte> datagram, Messages& messages);
	// appends what has to be sent now
	void Flush(Datagrams& datagrams);

public:
	std::uint64_t GetToken() const;
	bool HasUnsentData() const; // or data which was not acknowledged yet
	bool IsBroken() const; // the stream has a message of a wrong size
	float GetSilence() const; // since the last accepted datagram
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

	PacketWriter StartPayload() const;
	void Finish(PacketWriter&& writer, bool isAckExpected, bool hasResentData, Datagrams& datagrams);
	std::uint64_t GetAckedOffset() const;

private:
	Settings m_settings;
	double m_time = 0.0;
	float m_silence = 0.0f;
	float m_sinceHeartbeat = 0.0f;

	// sending
	std::uint32_t m_nextSequence = 0;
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
	std::uint32_t m_latestReceived = 0;
	std::bitset<1024> m_received;
	std::uint32_t m_owedAcks = 0;
	std::uint64_t m_receiveBase = 0; // first byte which has not arrived
	std::vector<std::byte> m_ring; // data after a gap, allocated when needed
	std::map<std::uint64_t, std::uint64_t> m_ranges; // start and end of what is in the ring
	MessageFramer m_framer;

	std::uint64_t m_bytesSent = 0;
	std::uint64_t m_bytesReceived = 0;
};
