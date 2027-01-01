#pragma once
#include "Includes/DirectXIncludes.h"
#include "Networking/NetworkTypes.h"
#include "Scene/Replication/NetworkEntityId.h"

// packets between entity replicators, with reserved ids
namespace ReplicationProtocol
{
	struct Transform
	{
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	};

	inline void Write(PacketWriter& writer, const DirectX::XMFLOAT3& value)
	{
		writer.Write(value.x);
		writer.Write(value.y);
		writer.Write(value.z);
	}

	inline void Write(PacketWriter& writer, const DirectX::XMFLOAT4& value)
	{
		writer.Write(value.x);
		writer.Write(value.y);
		writer.Write(value.z);
		writer.Write(value.w);
	}

	inline void Read(PacketReader& reader, DirectX::XMFLOAT3& value)
	{
		value.x = reader.Read<float>();
		value.y = reader.Read<float>();
		value.z = reader.Read<float>();
	}

	inline void Read(PacketReader& reader, DirectX::XMFLOAT4& value)
	{
		value.x = reader.Read<float>();
		value.y = reader.Read<float>();
		value.z = reader.Read<float>();
		value.w = reader.Read<float>();
	}

	// reliable
	struct Spawn
	{
		static constexpr std::uint16_t packetId = firstReservedPacketId + 0x10;

		NetworkEntityId id;
		std::uint32_t prefab = 0; // hash of the name
		std::uint32_t sequence = 0;
		double time = 0.0; // of the sender
		bool isResting = true;
		Transform transform;
		std::vector<std::byte> data;

		void Write(PacketWriter& writer) const
		{
			id.Write(writer);
			writer.Write(prefab);
			writer.Write(sequence);
			writer.Write(time);
			writer.Write(isResting);
			ReplicationProtocol::Write(writer, transform.position);
			ReplicationProtocol::Write(writer, transform.rotation);
			ReplicationProtocol::Write(writer, transform.scale);
			writer.Write(static_cast<std::uint32_t>(data.size()));
			writer.WriteBytes(data);
		}

		void Read(PacketReader& reader)
		{
			id.Read(reader);
			prefab = reader.Read<std::uint32_t>();
			sequence = reader.Read<std::uint32_t>();
			time = reader.Read<double>();
			isResting = reader.Read<bool>();
			ReplicationProtocol::Read(reader, transform.position);
			ReplicationProtocol::Read(reader, transform.rotation);
			ReplicationProtocol::Read(reader, transform.scale);

			const std::span<const std::byte> bytes = reader.ReadBytes(reader.ReadCount(1));
			data.assign(bytes.begin(), bytes.end());
		}
	};

	// reliable
	struct Despawn
	{
		static constexpr std::uint16_t packetId = firstReservedPacketId + 0x11;

		NetworkEntityId id;

		void Write(PacketWriter& writer) const { id.Write(writer); }
		void Read(PacketReader& reader) { id.Read(reader); }
	};

	struct State
	{
		std::uint32_t index = 0;
		std::uint32_t sequence = 0;
		bool isResting = false;
		bool hasScale = false;
		Transform transform; // scale only if hasScale
	};

	// transforms of entities of one owner. Unreliable while they move, reliable once they rest
	struct States
	{
		static constexpr std::uint16_t packetId = firstReservedPacketId + 0x12;
		static constexpr std::size_t headerSize = 4 + 8 + 2;
		static constexpr std::size_t maxStateSize = 4 + 4 + 1 + 12 + 16 + 12;

		MachineId machine;
		double time = 0.0; // of the sender
		std::vector<State> states;

		static void WriteHeader(PacketWriter& writer, MachineId machine, double time, std::size_t count)
		{
			writer.Write(machine.value);
			writer.Write(time);
			writer.Write(static_cast<std::uint16_t>(count));
		}

		static void WriteState(PacketWriter& writer, const State& state)
		{
			writer.Write(state.index);
			writer.Write(state.sequence);
			writer.Write(static_cast<std::uint8_t>((state.isResting ? 1 : 0) | (state.hasScale ? 2 : 0)));
			ReplicationProtocol::Write(writer, state.transform.position);
			ReplicationProtocol::Write(writer, state.transform.rotation);

			if (state.hasScale)
				ReplicationProtocol::Write(writer, state.transform.scale);
		}

		void Write(PacketWriter& writer) const
		{
			WriteHeader(writer, machine, time, states.size());

			for (const State& state : states)
				WriteState(writer, state);
		}

		void Read(PacketReader& reader)
		{
			machine.value = reader.Read<std::uint32_t>();
			time = reader.Read<double>();

			const std::uint16_t count = reader.Read<std::uint16_t>();

			for (std::uint16_t i = 0; i < count && reader.IsValid(); i++)
			{
				State& state = states.emplace_back();
				state.index = reader.Read<std::uint32_t>();
				state.sequence = reader.Read<std::uint32_t>();

				const std::uint8_t flags = reader.Read<std::uint8_t>();

				if (flags > 3)
					reader.Invalidate();

				state.isResting = (flags & 1) != 0;
				state.hasScale = (flags & 2) != 0;
				ReplicationProtocol::Read(reader, state.transform.position);
				ReplicationProtocol::Read(reader, state.transform.rotation);

				if (state.hasScale)
					ReplicationProtocol::Read(reader, state.transform.scale);
			}
		}
	};
}
