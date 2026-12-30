#pragma once
#include <cstdint>
#include <functional>

// handle of an entity. Keep this instead of references to components, which move when entities or components are added or removed
class Entity
{
public:
	static constexpr std::uint32_t nullHandle = 0xFFFFFFFF;

	constexpr Entity() = default;

	constexpr explicit Entity(std::uint32_t handle)
		:
		m_handle(handle)
	{}

public:
	constexpr bool IsNull() const
	{
		return m_handle == nullHandle;
	}

	constexpr std::uint32_t GetHandle() const
	{
		return m_handle;
	}

	constexpr bool operator==(const Entity& other) const = default;

public: // user data of physics bodies
	// offset by one, so nullptr stays "no entity"
	void* ToUserData() const
	{
		return IsNull() ? nullptr : reinterpret_cast<void*>(static_cast<std::uintptr_t>(m_handle) + 1);
	}

	static Entity FromUserData(void* userData)
	{
		return userData == nullptr ? Entity{} : Entity(static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(userData) - 1));
	}

private:
	std::uint32_t m_handle = nullHandle;
};

template<>
struct std::hash<Entity>
{
	size_t operator()(const Entity& entity) const noexcept
	{
		return std::hash<std::uint32_t>{}(entity.GetHandle());
	}
};
