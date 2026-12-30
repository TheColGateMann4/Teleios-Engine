#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Networking/NetworkTypes.h"
#include "Networking/PacketReader.h"
#include "Networking/PacketWriter.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Replication/NetworkEntityId.h"

// packets and spawn data of the networking sample
// values are only read here, handlers have to check them since they come from another machine

inline constexpr std::uint32_t networkSampleVersion = 1;

inline constexpr std::size_t maxSampleNameLength = 32;
inline constexpr std::size_t maxSampleChatLength = 256;
inline constexpr std::size_t maxSampleBlobSize = 1024 * 1024;
inline constexpr std::size_t maxSampleMessageSize = maxSampleBlobSize + 4096;
inline constexpr float maxSampleCoordinate = 200.0f;

// rejection codes of requests
namespace NetworkSampleRejection
{
	inline constexpr std::uint32_t BadRequest = 1;
	inline constexpr std::uint32_t ObjectLimit = 2;
	inline constexpr std::uint32_t RateLimited = 3;
	inline constexpr std::uint32_t NotJoined = 4;
	inline constexpr std::uint32_t NotAllowed = 5; // not the sender's object, or not owned here
	inline constexpr std::uint32_t LampLimit = 6;
}

enum class NetworkSampleObjectKind : std::uint8_t
{
	Ground,
	Wall,
	Ramp,
	Lift,
	Player,
	Prop,
	Lamp,
	Speaker,
	Projectile,
	Count
};

enum class NetworkSampleSound : std::uint8_t
{
	Beep,
	Clap,
	Chime,
	Count
};

enum class NetworkSampleEffectKind : std::uint8_t
{
	Marker, // any machine
	Emote, // any machine
	Sound, // any machine, one shot
	Shot, // only the owner of the shooter
	Hit, // only the owner of the projectile
	Count
};

namespace NetworkSampleButtons
{
	inline constexpr std::uint8_t Jump = 1;
	inline constexpr std::uint8_t Shoot = 2;
}

namespace NetworkSamplePacketIds
{
	enum : std::uint16_t
	{
		PlayerInput = 1, Chat, Effect, Highlight, Blob, BlobReceipt, Impulse, ScoreUpdate,
		JoinRequest, JoinConfirmation, SpawnRequest, SpawnConfirmation, RemoveRequest, RemoveConfirmation,
		PushRequest, PushConfirmation, TeleportRequest, TeleportConfirmation, EchoRequest, EchoConfirmation,
		SlowRequest, SlowConfirmation, UnansweredRequest, UnhandledRequest
	};
}

inline void WriteFloat3(PacketWriter& writer, const DirectX::XMFLOAT3& value)
{
	writer.Write(value.x);
	writer.Write(value.y);
	writer.Write(value.z);
}

inline DirectX::XMFLOAT3 ReadFloat3(PacketReader& reader)
{
	const float x = reader.Read<float>();
	const float y = reader.Read<float>();
	const float z = reader.Read<float>();

	return { x, y, z };
}

// finite and inside of the world
inline bool IsValidSamplePosition(const DirectX::XMFLOAT3& position)
{
	return std::abs(position.x) <= maxSampleCoordinate && std::abs(position.y) <= maxSampleCoordinate && std::abs(position.z) <= maxSampleCoordinate;
}

inline bool IsValidSampleColor(const DirectX::XMFLOAT3& color)
{
	return color.x >= 0.0f && color.x <= 1.0f && color.y >= 0.0f && color.y <= 1.0f && color.z >= 0.0f && color.z <= 1.0f;
}

inline bool IsValidSampleText(const std::string& text, std::size_t maxLength)
{
	return !text.empty() && text.size() <= maxLength
		&& std::none_of(text.begin(), text.end(), [](char character) { return static_cast<unsigned char>(character) < 32; });
}

// FNV-1a
inline std::uint32_t GetSampleChecksum(std::span<const std::byte> data)
{
	std::uint32_t hash = 2166136261u;

	for (const std::byte value : data)
	{
		hash ^= static_cast<std::uint32_t>(value);
		hash *= 16777619u;
	}

	return hash;
}

// spawn data of all prefabs
struct NetworkSampleSpawnData
{
	NetworkSampleObjectKind kind = NetworkSampleObjectKind::Prop;
	std::uint8_t shape = 0; // PrimitiveType
	DirectX::XMFLOAT3 size = { 0.5f, 0.5f, 0.5f };
	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
	NetworkSampleSound sound = NetworkSampleSound::Beep;
	MachineId creator;
	std::string name;

	void Write(PacketWriter& writer) const
	{
		writer.Write(kind);
		writer.Write(shape);
		WriteFloat3(writer, size);
		WriteFloat3(writer, color);
		writer.Write(sound);
		writer.Write(creator.value);
		writer.WriteString(name);
	}

	void Read(PacketReader& reader)
	{
		kind = reader.Read<NetworkSampleObjectKind>();
		shape = reader.Read<std::uint8_t>();
		size = ReadFloat3(reader);
		color = ReadFloat3(reader);
		sound = reader.Read<NetworkSampleSound>();
		creator.value = reader.Read<std::uint32_t>();
		name = reader.ReadString();
	}
};

struct PlayerInputPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::PlayerInput;

	std::uint32_t sequence = 0;
	float moveX = 0.0f;
	float moveZ = 0.0f;
	float yaw = 0.0f;
	std::uint8_t buttons = 0;

	void Write(PacketWriter& writer) const
	{
		writer.Write(sequence);
		writer.Write(moveX);
		writer.Write(moveZ);
		writer.Write(yaw);
		writer.Write(buttons);
	}

	void Read(PacketReader& reader)
	{
		sequence = reader.Read<std::uint32_t>();
		moveX = reader.Read<float>();
		moveZ = reader.Read<float>();
		yaw = reader.Read<float>();
		buttons = reader.Read<std::uint8_t>();
	}
};

struct ChatPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::Chat;

	MachineId sender; // set by the receiver or the relaying server
	std::string text;

	void Write(PacketWriter& writer) const
	{
		writer.Write(sender.value);
		writer.WriteString(text);
	}

	void Read(PacketReader& reader)
	{
		sender.value = reader.Read<std::uint32_t>();
		text = reader.ReadString();
	}
};

struct EffectPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::Effect;

	NetworkSampleEffectKind kind = NetworkSampleEffectKind::Marker;
	NetworkSampleSound sound = NetworkSampleSound::Beep;
	MachineId sender;
	DirectX::XMFLOAT3 position = {};

	void Write(PacketWriter& writer) const
	{
		writer.Write(kind);
		writer.Write(sound);
		writer.Write(sender.value);
		WriteFloat3(writer, position);
	}

	void Read(PacketReader& reader)
	{
		kind = reader.Read<NetworkSampleEffectKind>();
		sound = reader.Read<NetworkSampleSound>();
		sender.value = reader.Read<std::uint32_t>();
		position = ReadFloat3(reader);
	}
};

struct HighlightPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::Highlight;

	NetworkEntityId id;

	void Write(PacketWriter& writer) const { id.Write(writer); }
	void Read(PacketReader& reader) { id.Read(reader); }
};

struct BlobPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::Blob;

	std::uint32_t number = 0;
	std::uint32_t checksum = 0;
	std::vector<std::byte> data;

	void Write(PacketWriter& writer) const
	{
		writer.Write(number);
		writer.Write(checksum);
		writer.Write(static_cast<std::uint32_t>(data.size()));
		writer.WriteBytes(data);
	}

	void Read(PacketReader& reader)
	{
		number = reader.Read<std::uint32_t>();
		checksum = reader.Read<std::uint32_t>();

		const std::span<const std::byte> bytes = reader.ReadBytes(reader.ReadCount(1));
		data.assign(bytes.begin(), bytes.end());
	}
};

struct BlobReceiptPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::BlobReceipt;

	std::uint32_t number = 0;
	std::uint32_t size = 0;
	bool isIntact = false;

	void Write(PacketWriter& writer) const
	{
		writer.Write(number);
		writer.Write(size);
		writer.Write(isIntact);
	}

	void Read(PacketReader& reader)
	{
		number = reader.Read<std::uint32_t>();
		size = reader.Read<std::uint32_t>();
		isIntact = reader.Read<bool>();
	}
};

// peer to peer, to the owner of a prop which was hit
struct ImpulsePacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::Impulse;

	NetworkEntityId id;
	DirectX::XMFLOAT3 impulse = {};

	void Write(PacketWriter& writer) const
	{
		id.Write(writer);
		WriteFloat3(writer, impulse);
	}

	void Read(PacketReader& reader)
	{
		id.Read(reader);
		impulse = ReadFloat3(reader);
	}
};

struct ScoreUpdatePacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::ScoreUpdate;

	MachineId machine;
	std::uint32_t score = 0;

	void Write(PacketWriter& writer) const
	{
		writer.Write(machine.value);
		writer.Write(score);
	}

	void Read(PacketReader& reader)
	{
		machine.value = reader.Read<std::uint32_t>();
		score = reader.Read<std::uint32_t>();
	}
};

struct JoinRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::JoinRequest;

	std::string name;
	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };

	void Write(PacketWriter& writer) const
	{
		writer.WriteString(name);
		WriteFloat3(writer, color);
	}

	void Read(PacketReader& reader)
	{
		name = reader.ReadString();
		color = ReadFloat3(reader);
	}
};

struct JoinConfirmationPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::JoinConfirmation;

	MachineId machine; // of the one who joined
	NetworkEntityId player; // null in peer to peer
	std::string motd;

	void Write(PacketWriter& writer) const
	{
		writer.Write(machine.value);
		player.Write(writer);
		writer.WriteString(motd);
	}

	void Read(PacketReader& reader)
	{
		machine.value = reader.Read<std::uint32_t>();
		player.Read(reader);
		motd = reader.ReadString();
	}
};

struct SpawnRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::SpawnRequest;

	NetworkSampleSpawnData data; // creator and name are not used
	DirectX::XMFLOAT3 position = {};

	void Write(PacketWriter& writer) const
	{
		data.Write(writer);
		WriteFloat3(writer, position);
	}

	void Read(PacketReader& reader)
	{
		data.Read(reader);
		position = ReadFloat3(reader);
	}
};

struct SpawnConfirmationPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::SpawnConfirmation;

	NetworkEntityId id;

	void Write(PacketWriter& writer) const { id.Write(writer); }
	void Read(PacketReader& reader) { id.Read(reader); }
};

struct RemoveRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::RemoveRequest;

	NetworkEntityId id;

	void Write(PacketWriter& writer) const { id.Write(writer); }
	void Read(PacketReader& reader) { id.Read(reader); }
};

struct RemoveConfirmationPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::RemoveConfirmation;

	void Write(PacketWriter&) const {}
	void Read(PacketReader&) {}
};

struct PushRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::PushRequest;

	DirectX::XMFLOAT3 direction = {};

	void Write(PacketWriter& writer) const { WriteFloat3(writer, direction); }
	void Read(PacketReader& reader) { direction = ReadFloat3(reader); }
};

struct PushConfirmationPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::PushConfirmation;

	bool isHit = false;
	NetworkEntityId id; // null if the hit object is not replicated
	float distance = 0.0f;

	void Write(PacketWriter& writer) const
	{
		writer.Write(isHit);
		id.Write(writer);
		writer.Write(distance);
	}

	void Read(PacketReader& reader)
	{
		isHit = reader.Read<bool>();
		id.Read(reader);
		distance = reader.Read<float>();
	}
};

struct TeleportRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::TeleportRequest;

	DirectX::XMFLOAT3 position = {};

	void Write(PacketWriter& writer) const { WriteFloat3(writer, position); }
	void Read(PacketReader& reader) { position = ReadFloat3(reader); }
};

struct TeleportConfirmationPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::TeleportConfirmation;

	void Write(PacketWriter&) const {}
	void Read(PacketReader&) {}
};

struct EchoRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::EchoRequest;

	double timestamp = 0.0;

	void Write(PacketWriter& writer) const { writer.Write(timestamp); }
	void Read(PacketReader& reader) { timestamp = reader.Read<double>(); }
};

struct EchoConfirmationPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::EchoConfirmation;

	double timestamp = 0.0;

	void Write(PacketWriter& writer) const { writer.Write(timestamp); }
	void Read(PacketReader& reader) { timestamp = reader.Read<double>(); }
};

struct SlowRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::SlowRequest;

	float delay = 0.0f; // in seconds

	void Write(PacketWriter& writer) const { writer.Write(delay); }
	void Read(PacketReader& reader) { delay = reader.Read<float>(); }
};

struct SlowConfirmationPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::SlowConfirmation;

	void Write(PacketWriter&) const {}
	void Read(PacketReader&) {}
};

// its responder is dropped
struct UnansweredRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::UnansweredRequest;

	void Write(PacketWriter&) const {}
	void Read(PacketReader&) {}
};

// no machine has a handler for it
struct UnhandledRequestPacket
{
	static constexpr std::uint16_t packetId = NetworkSamplePacketIds::UnhandledRequest;

	void Write(PacketWriter&) const {}
	void Read(PacketReader&) {}
};
