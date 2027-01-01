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

NetworkAdmission::NetworkAdmission(std::weak_ptr<NetworkAdmissionTarget> target, ConnectionId connection, std::string address,
	std::vector<std::byte> credentials)
	:
	m_target(std::move(target)),
	m_connection(connection),
	m_address(std::move(address)),
	m_credentials(std::move(credentials)),
	m_canAnswer(true)
{

}

NetworkAdmission::NetworkAdmission(NetworkAdmission&& other) noexcept
	:
	m_target(std::move(other.m_target)),
	m_connection(other.m_connection),
	m_address(std::move(other.m_address)),
	m_credentials(std::move(other.m_credentials)),
	m_canAnswer(std::exchange(other.m_canAnswer, false))
{

}

NetworkAdmission& NetworkAdmission::operator=(NetworkAdmission&& other) noexcept
{
	if (this != &other)
	{
		Abandon();

		m_target = std::move(other.m_target);
		m_connection = other.m_connection;
		m_address = std::move(other.m_address);
		m_credentials = std::move(other.m_credentials);
		m_canAnswer = std::exchange(other.m_canAnswer, false);
	}

	return *this;
}

NetworkAdmission::~NetworkAdmission()
{
	Abandon();
}

void NetworkAdmission::Accept()
{
	THROW_OBJECT_STATE_ERROR_IF("Network admission was already answered", !m_canAnswer);
	m_canAnswer = false;

	if (const std::shared_ptr<NetworkAdmissionTarget> target = m_target.lock())
		target->Accept(m_connection);
}

void NetworkAdmission::Refuse(const std::string& text)
{
	THROW_OBJECT_STATE_ERROR_IF("Network admission was already answered", !m_canAnswer);
	m_canAnswer = false;

	if (const std::shared_ptr<NetworkAdmissionTarget> target = m_target.lock())
		target->Refuse(m_connection, text);
}

bool NetworkAdmission::CanAnswer() const
{
	if (!m_canAnswer)
		return false;

	const std::shared_ptr<NetworkAdmissionTarget> target = m_target.lock();
	return target && target->IsAwaitingAdmission(m_connection);
}

ConnectionId NetworkAdmission::GetConnection() const
{
	return m_connection;
}

const std::string& NetworkAdmission::GetAddress() const
{
	return m_address;
}

std::span<const std::byte> NetworkAdmission::GetCredentials() const
{
	return m_credentials;
}

void NetworkAdmission::Abandon() noexcept
{
	if (!m_canAnswer)
		return;

	m_canAnswer = false;

	try
	{
		if (const std::shared_ptr<NetworkAdmissionTarget> target = m_target.lock())
			target->Refuse(m_connection, {});
	}
	catch (...)
	{
		// only out of memory gets here, the admission then times out
	}
}
