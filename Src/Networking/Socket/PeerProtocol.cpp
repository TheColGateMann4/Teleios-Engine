#include "PeerProtocol.h"

namespace
{
	// more than is ever used, the rest is dropped by the filter
	constexpr std::uint8_t maxReadAddresses = 16;

	void WriteAddress(PacketWriter& writer, const IpAddress& address)
	{
		writer.Write(static_cast<std::uint8_t>(address.isIpv6 ? 6 : 4));

		for (std::size_t i = 0; i < (address.isIpv6 ? 16u : 4u); i++)
			writer.Write(address.bytes[i]);

		writer.Write(address.port);
	}

	// an unknown family reads as an address which can't be used
	IpAddress ReadAddress(PacketReader& reader)
	{
		IpAddress address;
		const std::uint8_t family = reader.Read<std::uint8_t>();
		address.isIpv6 = family == 6;

		for (std::size_t i = 0; i < (address.isIpv6 ? 16u : 4u); i++)
			address.bytes[i] = reader.Read<std::uint8_t>();

		address.port = reader.Read<std::uint16_t>();

		if (family != 4 && family != 6)
			address.port = 0;

		return address;
	}

	void WriteAddresses(PacketWriter& writer, const std::vector<IpAddress>& addresses)
	{
		const std::size_t count = (std::min)(addresses.size(), std::size_t{ maxReadAddresses });
		writer.Write(static_cast<std::uint8_t>(count));

		for (std::size_t i = 0; i < count; i++)
			WriteAddress(writer, addresses[i]);
	}

	std::vector<IpAddress> ReadAddresses(PacketReader& reader)
	{
		const std::uint8_t count = reader.Read<std::uint8_t>();
		std::vector<IpAddress> addresses;

		// a count which is too large leaves bytes behind, so the message is refused
		for (std::uint8_t i = 0; i < (std::min)(count, maxReadAddresses); i++)
			addresses.push_back(ReadAddress(reader));

		return addresses;
	}
}

void PeerProtocol::Join::Write(PacketWriter& writer) const
{
	WriteAddresses(writer, localAddresses);
}

void PeerProtocol::Join::Read(PacketReader& reader)
{
	localAddresses = ReadAddresses(reader);
}

void PeerProtocol::SessionInfo::Write(PacketWriter& writer) const
{
	writer.Write(static_cast<std::uint8_t>(isIntroducerOnly));
}

void PeerProtocol::SessionInfo::Read(PacketReader& reader)
{
	isIntroducerOnly = reader.Read<std::uint8_t>() != 0;
}

void PeerProtocol::Introduction::Write(PacketWriter& writer) const
{
	writer.Write(machine.value);
	WriteAddress(writer, observedAddress);
	WriteAddresses(writer, localAddresses);
	writer.WriteBytes(secret.GetBytes());
}

void PeerProtocol::Introduction::Read(PacketReader& reader)
{
	machine = { reader.Read<std::uint32_t>() };
	observedAddress = ReadAddress(reader);
	localAddresses = ReadAddresses(reader);

	const std::span<const std::byte> bytes = reader.ReadBytes(CryptoKey::size);

	if (bytes.size() == CryptoKey::size)
		std::copy(bytes.begin(), bytes.end(), secret.GetBytes().begin());
}

std::vector<IpAddress> PeerProtocol::FilterLocalAddresses(const std::vector<IpAddress>& addresses, bool isLoopbackAllowed)
{
	std::vector<IpAddress> result;
	std::vector<SocketAddress> accepted;

	for (const IpAddress& address : addresses)
	{
		if (result.size() == maxLocalAddresses)
			break;

		// an IPv4 address inside of an IPv6 one is judged as what it is
		const SocketAddress native = SocketAddress::FromIp(address);
		const AddressScope scope = native.GetScope();

		if (address.port == 0 || (scope != AddressScope::Private && !(scope == AddressScope::Loopback && isLoopbackAllowed)))
			continue;

		if (std::find(accepted.begin(), accepted.end(), native) != accepted.end())
			continue;

		accepted.push_back(native);
		result.push_back(native.GetIp());
	}

	return result;
}
