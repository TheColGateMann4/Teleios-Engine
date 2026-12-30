#pragma once
#include "Networking/NetworkTypes.h"
#include "Networking/PacketReader.h"
#include "Networking/PacketWriter.h"

// of a replicated entity, the same on every machine of a session
struct NetworkEntityId
{
	MachineId machine; // of the owner
	std::uint32_t index = 0; // of the owner, 0 is none

	bool IsNull() const { return index == 0; }
	auto operator<=>(const NetworkEntityId&) const = default;

	void Write(PacketWriter& writer) const
	{
		writer.Write(machine.value);
		writer.Write(index);
	}

	void Read(PacketReader& reader)
	{
		machine.value = reader.Read<std::uint32_t>();
		index = reader.Read<std::uint32_t>();
	}
};

template<>
struct std::hash<NetworkEntityId>
{
	size_t operator()(const NetworkEntityId& id) const noexcept
	{
		return std::hash<std::uint64_t>{}((static_cast<std::uint64_t>(id.machine.value) << 32) | id.index);
	}
};
