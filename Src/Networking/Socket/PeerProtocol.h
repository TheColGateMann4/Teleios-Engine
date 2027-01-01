#pragma once
#include "Networking/PacketReader.h"
#include "Networking/PacketWriter.h"
#include "Networking/Socket/Socket.h"
#include "Networking/Socket/UdpTransport.h"

// messages between the host of a session and its members, sent through the message layer
namespace PeerProtocol
{
	inline constexpr std::size_t maxLocalAddresses = 8;
	// enough for the largest of these messages
	inline constexpr std::size_t minMessageSize = 256;

	// from a joining peer to the host
	struct Join
	{
		static constexpr std::uint16_t packetId = firstReservedPacketId;

		std::vector<IpAddress> localAddresses;

		void Write(PacketWriter& writer) const;
		void Read(PacketReader& reader);
	};

	// the answer
	struct SessionInfo
	{
		static constexpr std::uint16_t packetId = firstReservedPacketId + 1;

		bool isIntroducerOnly = false;

		void Write(PacketWriter& writer) const;
		void Read(PacketReader& reader);
	};

	// from the host to both members of a pair
	struct Introduction
	{
		static constexpr std::uint16_t packetId = firstReservedPacketId + 2;

		MachineId machine; // of the other one
		IpAddress observedAddress; // as the host sees it
		std::vector<IpAddress> localAddresses;
		CryptoKey secret; // of the pair, from which both derive their keys

		void Write(PacketWriter& writer) const;
		void Read(PacketReader& reader);
	};

	// only addresses of local networks, so nobody can be made to send anywhere else
	std::vector<IpAddress> FilterLocalAddresses(const std::vector<IpAddress>& addresses, bool isLoopbackAllowed);
}
