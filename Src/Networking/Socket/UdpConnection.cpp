#include "UdpConnection.h"
#include "Networking/PacketReader.h"
#include "Networking/Socket/NetworkTransport.h"

#include <cstring>

namespace
{
	constexpr float minWindow = 16.0f;
	constexpr float minResendTime = 0.05f;
	constexpr float maxResendTime = 1.0f;
	constexpr float initialResendTime = 0.25f;
	constexpr float maxBackoff = 16.0f;
	constexpr std::int32_t reorderThreshold = 3;
	constexpr std::uint32_t ackBitCount = 32;
	constexpr std::uint32_t maxOwedAcks = 16; // more would not fit well into the ack bits
	constexpr double lostDatagramAge = 2.0;
	constexpr std::size_t maxRanges = 1024;
	constexpr std::size_t minSplitSize = 256; // smaller pieces are not cut to fill a datagram

	// negative if first is older, works across the wrap
	std::int32_t Compare(std::uint32_t first, std::uint32_t second)
	{
		return static_cast<std::int32_t>(first - second);
	}
}

PacketWriter UdpProtocol::Start(Kind kind)
{
	PacketWriter writer;
	writer.Write(magic);
	writer.Write(kind);
	return writer;
}

UdpConnection::UdpConnection(const Settings& settings, const CryptoChannel& channel)
	:
	m_settings(settings),
	m_channel(channel),
	m_nextCounter(settings.initialSequence),
	m_recoverySequence(static_cast<std::uint32_t>(settings.initialSequence)),
	m_largestAcked(static_cast<std::uint32_t>(settings.initialSequence - 1)),
	m_latestReceived(settings.initialSequence - 1),
	m_framer(settings.maxMessageSize + maxMessageHeaderSize)
{

}

bool UdpConnection::Queue(std::span<const std::byte> message, NetworkDelivery delivery)
{
	const std::size_t streamed = m_stream.size() - static_cast<std::size_t>(GetAckedOffset() - m_streamStart);

	if (streamed + m_unreliableBytes + message.size() + sizeof(std::uint32_t) > m_settings.maxQueuedBytes)
		return false;

	if (delivery == NetworkDelivery::Unreliable && message.size() <= UdpProtocol::maxUnreliableSize)
	{
		m_unreliable.emplace_back(message.begin(), message.end());
		m_unreliableBytes += message.size();
		return true;
	}

	// acknowledged data is dropped here, so the buffer does not grow without end
	const std::size_t consumed = static_cast<std::size_t>(GetAckedOffset() - m_streamStart);

	if (consumed > 0 && consumed >= m_stream.size() / 2)
	{
		m_stream.erase(m_stream.begin(), m_stream.begin() + static_cast<std::ptrdiff_t>(consumed));
		m_streamStart += consumed;
	}

	MessageFramer::Append(m_stream, message);
	return true;
}

void UdpConnection::Advance(float deltaTime)
{
	m_time += deltaTime;
	m_silence += deltaTime;
	m_sinceHeartbeat += deltaTime;
}

void UdpConnection::Ping()
{
	m_sinceHeartbeat = m_settings.heartbeatInterval;
}

bool UdpConnection::Receive(std::span<const std::byte> datagram, Messages& messages)
{
	if (datagram.size() > UdpProtocol::maxDatagramSize || datagram.size() < UdpProtocol::payloadHeaderSize)
		return false;

	PacketReader header(datagram);

	// old and repeated ones are refused before the work of opening them
	const std::optional<std::uint64_t> counter = ReadClearHeader(header, UdpProtocol::Kind::Payload);

	if (!counter)
		return false;

	// nothing changes before it was opened
	std::vector<std::byte> content;

	if (!m_channel.Open(*counter, datagram.first(UdpProtocol::clearHeaderSize), datagram.subspan(UdpProtocol::clearHeaderSize), content))
		return false;

	PacketReader reader(content);
	const std::uint32_t ack = reader.Read<std::uint32_t>();
	const std::uint32_t ackBits = reader.Read<std::uint32_t>();
	const std::uint64_t streamAck = reader.Read<std::uint64_t>();

	if (!reader.IsValid())
		return false;

	// everything is checked before anything changes, so a refused datagram is not acknowledged
	std::vector<StreamChunk> streamChunks;
	std::vector<std::span<const std::byte>> unreliable;
	bool isAckExpected = false;

	while (!reader.IsAtEnd())
	{
		const UdpProtocol::Chunk chunk = reader.Read<UdpProtocol::Chunk>();
		isAckExpected = true;

		if (chunk == UdpProtocol::Chunk::Stream)
		{
			const std::uint64_t offset = reader.Read<std::uint64_t>();
			const std::uint16_t size = reader.Read<std::uint16_t>();
			const std::span<const std::byte> data = reader.ReadBytes(size);
			const std::uint64_t windowEnd = m_receiveBase + receiveWindow;

			if (!reader.IsValid() || size == 0 || offset > windowEnd || size > windowEnd - offset)
				return false;

			if (offset > m_receiveBase && m_ranges.size() >= maxRanges)
				return false;

			streamChunks.push_back({ offset, data });
		}
		else if (chunk == UdpProtocol::Chunk::Unreliable)
		{
			const std::uint16_t size = reader.Read<std::uint16_t>();
			const std::span<const std::byte> data = reader.ReadBytes(size);

			if (!reader.IsValid() || size == 0)
				return false;

			unreliable.push_back(data);
		}
		else if (chunk != UdpProtocol::Chunk::Ping)
		{
			return false;
		}

		if (!reader.IsValid())
			return false;
	}

	// duplicates were refused above, so nothing is delivered twice
	if (static_cast<std::int64_t>(*counter - m_latestReceived) > 0)
	{
		if (*counter - m_latestReceived >= m_received.size())
			m_received.reset();
		else
			for (std::uint64_t i = m_latestReceived + 1; i != *counter; i++)
				m_received.reset(i % m_received.size());

		m_latestReceived = *counter;
	}

	m_received.set(*counter % m_received.size());
	m_silence = 0.0f;
	m_bytesReceived += datagram.size();

	HandleAcks(ack, ackBits, streamAck);

	for (const std::span<const std::byte> data : unreliable)
		messages.emplace_back(data.begin(), data.end());

	for (const StreamChunk& chunk : streamChunks)
		ReceiveStream(chunk, messages);

	if (isAckExpected && ++m_owedAcks >= maxOwedAcks)
		Finish(StartPayload(), false, false, m_ready);

	return true;
}

void UdpConnection::Flush(Datagrams& datagrams)
{
	for (std::vector<std::byte>& datagram : m_ready)
		datagrams.push_back(std::move(datagram));

	m_ready.clear();

	DetectTimeouts();
	RetireDatagrams();

	std::size_t inFlight = 0;

	for (const Segment& segment : m_segments)
		if (!segment.isAcked && !segment.isLost)
			inFlight++;

	const std::size_t window = static_cast<std::size_t>(m_window);
	const std::uint64_t end = m_streamStart + m_stream.size();
	bool isPingNeeded = m_sinceHeartbeat >= m_settings.heartbeatInterval;
	std::size_t resendIndex = 0;

	for (;;)
	{
		PacketWriter writer = StartPayload();
		bool hasChunk = false;
		bool hasResentData = false;

		// the tag is added when the datagram is sealed
		const auto space = [&writer]() { return UdpProtocol::maxDatagramSize - CryptoChannel::tagSize - writer.GetData().size(); };

		const auto writeSegment = [this, &writer](Segment& segment)
			{
				writer.Write(UdpProtocol::Chunk::Stream);
				writer.Write(segment.offset);
				writer.Write(static_cast<std::uint16_t>(segment.size));
				writer.WriteBytes(std::span(m_stream).subspan(static_cast<std::size_t>(segment.offset - m_streamStart), segment.size));

				segment.sequence = static_cast<std::uint32_t>(m_nextCounter);
				segment.sentAt = m_time;
				segment.isLost = false;
			};

		// not limited by the window, old ones are worth nothing later
		while (!m_unreliable.empty() && m_unreliable.front().size() + UdpProtocol::unreliableHeaderSize <= space())
		{
			const std::vector<std::byte>& message = m_unreliable.front();
			writer.Write(UdpProtocol::Chunk::Unreliable);
			writer.Write(static_cast<std::uint16_t>(message.size()));
			writer.WriteBytes(message);

			m_unreliableBytes -= message.size();
			m_unreliable.pop_front();
			hasChunk = true;
		}

		for (; resendIndex < m_segments.size() && inFlight < window; resendIndex++)
		{
			Segment& segment = m_segments[resendIndex];

			if (!segment.isLost || segment.isAcked)
				continue;

			if (segment.size + UdpProtocol::streamHeaderSize > space())
				break;

			writeSegment(segment);
			inFlight++;
			hasChunk = true;
			hasResentData = true;
		}

		while (inFlight < window && m_sendNext < end && m_sendNext - GetAckedOffset() < receiveWindow && space() > UdpProtocol::streamHeaderSize)
		{
			const std::size_t pending = static_cast<std::size_t>((std::min)(end - m_sendNext, receiveWindow - (m_sendNext - GetAckedOffset())));
			const std::size_t available = space() - UdpProtocol::streamHeaderSize;

			if (available < (std::min)(pending, minSplitSize))
				break;

			Segment& segment = m_segments.emplace_back();
			segment.offset = m_sendNext;
			segment.size = (std::min)(pending, available);
			m_sendNext += segment.size;

			writeSegment(segment);
			inFlight++;
			hasChunk = true;
		}

		if (isPingNeeded && space() >= sizeof(UdpProtocol::Chunk))
		{
			writer.Write(UdpProtocol::Chunk::Ping);
			isPingNeeded = false;
			m_sinceHeartbeat = 0.0f;
			hasChunk = true;
		}

		if (!hasChunk)
			break;

		Finish(std::move(writer), true, hasResentData, datagrams);
	}

	// acks alone are not acknowledged, so there is no ping-pong of them
	if (m_owedAcks > 0)
		Finish(StartPayload(), false, false, datagrams);
}

std::vector<std::byte> UdpConnection::MakeClose(DisconnectReason reason, std::string_view text)
{
	PacketWriter writer = Start(UdpProtocol::Kind::Close);
	writer.Write(reason);
	writer.WriteString(text.substr(0, UdpProtocol::maxCloseTextSize));

	std::vector<std::byte> datagram = Protect(writer.GetData(), false, false);
	m_bytesSent += datagram.size();

	return datagram;
}

std::optional<UdpConnection::CloseNotice> UdpConnection::ReadClose(std::span<const std::byte> datagram) const
{
	if (datagram.size() > UdpProtocol::maxDatagramSize || datagram.size() < UdpProtocol::clearHeaderSize + CryptoChannel::tagSize)
		return std::nullopt;

	PacketReader header(datagram);
	const std::optional<std::uint64_t> counter = ReadClearHeader(header, UdpProtocol::Kind::Close);

	if (!counter)
		return std::nullopt;

	std::vector<std::byte> content;

	if (!m_channel.Open(*counter, datagram.first(UdpProtocol::clearHeaderSize), datagram.subspan(UdpProtocol::clearHeaderSize), content))
		return std::nullopt;

	PacketReader reader(content);
	CloseNotice notice;
	notice.reason = reader.Read<DisconnectReason>();
	notice.text = reader.ReadString();

	if (!reader.IsValid() || !reader.IsAtEnd() || notice.text.size() > UdpProtocol::maxCloseTextSize)
		return std::nullopt;

	return notice;
}

std::uint64_t UdpConnection::GetConnectionId() const
{
	return m_settings.connectionId;
}

bool UdpConnection::HasUnsentData() const
{
	return !m_segments.empty() || !m_unreliable.empty() || m_sendNext < m_streamStart + m_stream.size();
}

bool UdpConnection::IsBroken() const
{
	return m_framer.IsBroken();
}

std::uint64_t UdpConnection::GetLatestCounter() const
{
	return m_latestReceived;
}

float UdpConnection::GetSilence() const
{
	return m_silence;
}

NetworkStatistics UdpConnection::GetStatistics() const
{
	return { m_roundTrip, m_loss, m_bytesSent, m_bytesReceived };
}

std::size_t UdpConnection::GetBufferedSize() const
{
	std::size_t size = m_framer.GetBufferedSize();

	for (const auto& [start, end] : m_ranges)
		size += static_cast<std::size_t>(end - start);

	return size;
}

void UdpConnection::HandleAcks(std::uint32_t ack, std::uint32_t ackBits, std::uint64_t streamAck)
{
	// acks of datagrams which were never sent match nothing
	AckDatagram(ack, true);

	for (std::uint32_t i = 0; i < ackBitCount; i++)
		if ((ackBits >> i) & 1)
			AckDatagram(ack - 1 - i, false);

	// data which was never sent can't have arrived
	if (streamAck <= m_sendNext)
	{
		for (Segment& segment : m_segments)
		{
			if (segment.offset + segment.size > streamAck)
				break;

			AckSegment(segment);
		}
	}

	DropAckedSegments();

	// datagrams sent well before an acknowledged one are taken as lost
	for (Segment& segment : m_segments)
	{
		if (!segment.isAcked && !segment.isLost && Compare(m_largestAcked, segment.sequence) >= reorderThreshold)
		{
			segment.isLost = true;
			ReduceWindow(segment.sequence, false);
		}
	}
}

void UdpConnection::AckDatagram(std::uint32_t sequence, bool isNewest)
{
	if (m_sent.empty())
		return;

	const std::uint32_t index = sequence - m_sent.front().sequence;

	if (index >= m_sent.size() || m_sent[index].isAcked)
		return;

	SentDatagram& datagram = m_sent[index];
	datagram.isAcked = true;

	if (Compare(sequence, m_largestAcked) > 0)
		m_largestAcked = sequence;

	if (!datagram.isAckExpected)
		return;

	SampleLoss(false);

	// resent data is never sampled, and neither are older acks, which may have waited long
	if (isNewest && !datagram.hasResentData)
		SampleRoundTrip(m_time - datagram.sentAt);

	for (Segment& segment : m_segments)
		if (segment.sequence == sequence)
			AckSegment(segment);
}

void UdpConnection::AckSegment(Segment& segment)
{
	if (segment.isAcked)
		return;

	segment.isAcked = true;
	m_backoff = 1.0f;

	const float growth = m_window < m_slowStartEnd ? 1.0f : 1.0f / m_window;
	m_window = (std::min)(m_window + growth, static_cast<float>(maxWindow));
}

void UdpConnection::SampleRoundTrip(double sample)
{
	// RFC 6298
	const float value = static_cast<float>(sample);

	if (!m_hasRoundTrip)
	{
		m_roundTrip = value;
		m_roundTripVariation = value * 0.5f;
		m_hasRoundTrip = true;
		return;
	}

	m_roundTripVariation += (std::abs(m_roundTrip - value) - m_roundTripVariation) * 0.25f;
	m_roundTrip += (value - m_roundTrip) * 0.125f;
}

void UdpConnection::SampleLoss(bool isLost)
{
	// an average of all at the start, then of about the last hundred
	m_lossSamples = (std::min)(m_lossSamples + 1, 100u);
	m_loss += ((isLost ? 1.0f : 0.0f) - m_loss) / static_cast<float>(m_lossSamples);
}

void UdpConnection::ReduceWindow(std::uint32_t lostSequence, bool isTimeout)
{
	// once for all losses of one window
	if (Compare(lostSequence, m_recoverySequence) < 0)
		return;

	m_slowStartEnd = (std::max)(m_window * 0.5f, minWindow);
	m_window = isTimeout ? minWindow : m_slowStartEnd;
	m_recoverySequence = static_cast<std::uint32_t>(m_nextCounter);

	if (isTimeout)
		m_backoff = (std::min)(m_backoff * 2.0f, maxBackoff);
}

void UdpConnection::DropAckedSegments()
{
	while (!m_segments.empty() && m_segments.front().isAcked)
		m_segments.pop_front();
}

void UdpConnection::DetectTimeouts()
{
	const float estimate = m_hasRoundTrip ? m_roundTrip + (std::max)(4.0f * m_roundTripVariation, 0.025f) : initialResendTime;
	const float resendTime = (std::min)((std::max)(estimate, minResendTime) * m_backoff, maxResendTime);

	for (Segment& segment : m_segments)
	{
		if (!segment.isAcked && !segment.isLost && m_time - segment.sentAt >= resendTime)
		{
			segment.isLost = true;
			ReduceWindow(segment.sequence, true);
		}
	}
}

void UdpConnection::RetireDatagrams()
{
	while (!m_sent.empty())
	{
		const SentDatagram& datagram = m_sent.front();

		if (datagram.isAckExpected && !datagram.isAcked)
		{
			const bool isOutOfBits = Compare(m_largestAcked, datagram.sequence) > static_cast<std::int32_t>(ackBitCount);

			if (!isOutOfBits && m_time - datagram.sentAt < lostDatagramAge)
				return;

			SampleLoss(true);
		}

		m_sent.pop_front();
	}
}

void UdpConnection::ReceiveStream(const StreamChunk& chunk, Messages& messages)
{
	std::uint64_t start = chunk.offset;
	const std::uint64_t end = start + chunk.data.size();
	std::span<const std::byte> data = chunk.data;

	if (end <= m_receiveBase)
		return;

	if (start < m_receiveBase)
	{
		data = data.subspan(static_cast<std::size_t>(m_receiveBase - start));
		start = m_receiveBase;
	}

	if (start == m_receiveBase && m_ranges.empty())
	{
		m_framer.Push(data);
		m_receiveBase = end;
		DrainFramer(messages);
		return;
	}

	if (m_ring.empty())
		m_ring.resize(receiveWindow);

	{
		const std::size_t position = static_cast<std::size_t>(start % receiveWindow);
		const std::size_t first = (std::min)(data.size(), receiveWindow - position);
		std::memcpy(m_ring.data() + position, data.data(), first);
		std::memcpy(m_ring.data(), data.data() + first, data.size() - first);
	}

	// merge with the ranges which it touches
	{
		std::uint64_t mergedStart = start;
		std::uint64_t mergedEnd = end;
		auto iterator = m_ranges.upper_bound(start);

		if (iterator != m_ranges.begin() && std::prev(iterator)->second >= start)
			--iterator;

		while (iterator != m_ranges.end() && iterator->first <= mergedEnd)
		{
			mergedStart = (std::min)(mergedStart, iterator->first);
			mergedEnd = (std::max)(mergedEnd, iterator->second);
			iterator = m_ranges.erase(iterator);
		}

		m_ranges.emplace(mergedStart, mergedEnd);
	}

	while (!m_ranges.empty() && m_ranges.begin()->first <= m_receiveBase)
	{
		const std::uint64_t rangeEnd = m_ranges.begin()->second;
		m_ranges.erase(m_ranges.begin());

		while (m_receiveBase < rangeEnd)
		{
			const std::size_t position = static_cast<std::size_t>(m_receiveBase % receiveWindow);
			const std::size_t size = static_cast<std::size_t>((std::min)(rangeEnd - m_receiveBase, std::uint64_t{ receiveWindow - position }));

			m_framer.Push(std::span(m_ring).subspan(position, size));
			m_receiveBase += size;
			DrainFramer(messages);
		}
	}
}

void UdpConnection::DrainFramer(Messages& messages)
{
	std::vector<std::byte> message;

	while (m_framer.Next(message))
		messages.push_back(std::move(message));
}

std::optional<std::uint64_t> UdpConnection::ReadClearHeader(PacketReader& reader, UdpProtocol::Kind kind) const
{
	const std::uint32_t magic = reader.Read<std::uint32_t>();
	const UdpProtocol::Kind found = reader.Read<UdpProtocol::Kind>();
	const std::uint64_t connectionId = reader.Read<std::uint64_t>();
	const std::uint64_t counter = reader.Read<std::uint64_t>();

	if (!reader.IsValid() || magic != UdpProtocol::magic || found != kind || connectionId != m_settings.connectionId || !IsNew(counter))
		return std::nullopt;

	return counter;
}

bool UdpConnection::IsNew(std::uint64_t counter) const
{
	const std::int64_t distance = static_cast<std::int64_t>(counter - m_latestReceived);

	if (distance > 0)
		return true;

	return distance > -static_cast<std::int64_t>(m_received.size()) && !m_received.test(counter % m_received.size());
}

PacketWriter UdpConnection::Start(UdpProtocol::Kind kind) const
{
	PacketWriter writer = UdpProtocol::Start(kind);
	writer.Write(m_settings.connectionId);
	writer.Write(m_nextCounter);
	return writer;
}

PacketWriter UdpConnection::StartPayload() const
{
	std::uint32_t ackBits = 0;

	for (std::uint32_t i = 0; i < ackBitCount; i++)
		if (m_received.test((m_latestReceived - 1 - i) % m_received.size()))
			ackBits |= std::uint32_t{ 1 } << i;

	PacketWriter writer = Start(UdpProtocol::Kind::Payload);
	writer.Write(static_cast<std::uint32_t>(m_latestReceived));
	writer.Write(ackBits);
	writer.Write(m_receiveBase);
	return writer;
}

std::vector<std::byte> UdpConnection::Protect(std::span<const std::byte> datagram, bool isAckExpected, bool hasResentData)
{
	const std::span<const std::byte> visible = datagram.first(UdpProtocol::clearHeaderSize);

	std::vector<std::byte> result;
	result.reserve(datagram.size() + CryptoChannel::tagSize);
	result.assign(visible.begin(), visible.end());
	m_channel.Seal(m_nextCounter, visible, datagram.subspan(UdpProtocol::clearHeaderSize), result);

	// closes are listed too, so the sequences stay consecutive
	m_sent.push_back({ static_cast<std::uint32_t>(m_nextCounter), m_time, isAckExpected, hasResentData, false });
	m_nextCounter++;

	return result;
}

void UdpConnection::Finish(PacketWriter&& writer, bool isAckExpected, bool hasResentData, Datagrams& datagrams)
{
	datagrams.push_back(Protect(writer.GetData(), isAckExpected, hasResentData));
	m_owedAcks = 0;
	m_bytesSent += datagrams.back().size();
}

std::uint64_t UdpConnection::GetAckedOffset() const
{
	return m_segments.empty() ? m_sendNext : m_segments.front().offset;
}
