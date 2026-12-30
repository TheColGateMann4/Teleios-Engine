#include "NetworkEndpoint.h"
#include "Macros/ErrorMacros.h"

NetworkResponder::NetworkResponder(std::weak_ptr<NetworkResponderTarget> target, ConnectionId connection, std::uint32_t requestId, std::uint16_t requestPacketId)
	:
	m_target(std::move(target)),
	m_connection(connection),
	m_requestId(requestId),
	m_requestPacketId(requestPacketId),
	m_canAnswer(true)
{

}

NetworkResponder::NetworkResponder(NetworkResponder&& other) noexcept
	:
	m_target(std::move(other.m_target)),
	m_connection(other.m_connection),
	m_requestId(other.m_requestId),
	m_requestPacketId(other.m_requestPacketId),
	m_canAnswer(std::exchange(other.m_canAnswer, false))
{

}

NetworkResponder& NetworkResponder::operator=(NetworkResponder&& other) noexcept
{
	if (this != &other)
	{
		Abandon();

		m_target = std::move(other.m_target);
		m_connection = other.m_connection;
		m_requestId = other.m_requestId;
		m_requestPacketId = other.m_requestPacketId;
		m_canAnswer = std::exchange(other.m_canAnswer, false);
	}

	return *this;
}

NetworkResponder::~NetworkResponder()
{
	Abandon();
}

void NetworkResponder::Reject(std::uint32_t code, const std::string& text)
{
	THROW_OBJECT_STATE_ERROR_IF("Network request was already answered", !m_canAnswer);

	if (const std::shared_ptr<NetworkResponderTarget> target = m_target.lock())
		target->Reject(m_connection, m_requestId, m_requestPacketId, code, text);

	m_canAnswer = false;
}

bool NetworkResponder::CanAnswer() const
{
	return m_canAnswer;
}

ConnectionId NetworkResponder::GetConnection() const
{
	return m_connection;
}

void NetworkResponder::ConfirmBytes(std::uint16_t packetId, std::span<const std::byte> body)
{
	THROW_OBJECT_STATE_ERROR_IF("Network request was already answered", !m_canAnswer);

	// throws if the packet is too large, the request can still be answered then
	if (const std::shared_ptr<NetworkResponderTarget> target = m_target.lock())
		target->Confirm(m_connection, m_requestId, packetId, body);

	m_canAnswer = false;
}

void NetworkResponder::Abandon() noexcept
{
	if (!m_canAnswer)
		return;

	m_canAnswer = false;

	try
	{
		if (const std::shared_ptr<NetworkResponderTarget> target = m_target.lock())
			target->Reject(m_connection, m_requestId, m_requestPacketId, NetworkRejection::NotAnswered, "request was not answered");
	}
	catch (...)
	{
		// only out of memory gets here, the request then times out
	}
}
