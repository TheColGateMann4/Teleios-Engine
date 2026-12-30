#pragma once
#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"
#include "Ecs/Entity.h"

// the only place that includes EnTT, everything else uses Entity and Registry
#include <entt/entity/registry.hpp>

#include <tuple>
#include <type_traits>
#include <typeinfo>
#include <utility>

class Registry
{
	static_assert(std::is_same_v<std::underlying_type_t<entt::entity>, std::uint32_t>, "Entity handle has to have 32 bits");
	static_assert(static_cast<std::uint32_t>(static_cast<entt::entity>(entt::null)) == Entity::nullHandle, "Null handles have to match");

public:
	Registry() = default;
	Registry(const Registry&) = delete;
	Registry& operator=(const Registry&) = delete;

public: // entities
	Entity Create()
	{
		const entt::entity handle = m_registry.create();
		m_entityCount++;

		return ToEntity(handle);
	}

	void Destroy(Entity entity)
	{
		m_registry.destroy(GetValidHandle(entity));
		m_entityCount--;
	}

	bool IsValid(Entity entity) const
	{
		return !entity.IsNull() && m_registry.valid(ToHandle(entity));
	}

	size_t GetEntityCount() const
	{
		return m_entityCount;
	}

public: // components
	// returns a reference to the new component, nothing for empty tag types
	template<class T, class ...Args>
	decltype(auto) Add(Entity entity, Args&& ...args)
	{
		const entt::entity handle = GetValidHandle(entity);
		const bool alreadyAdded = m_registry.all_of<T>(handle);

		THROW_INTERNAL_ERROR_IF((std::string("Entity already has component ") + typeid(T).name()).c_str(), alreadyAdded);

		return m_registry.emplace<T>(handle, std::forward<Args>(args)...);
	}

	// does nothing if the entity doesn't have the component
	template<class T>
	void Remove(Entity entity)
	{
		m_registry.remove<T>(GetValidHandle(entity));
	}

	template<class T>
	T& Get(Entity entity)
	{
		T* component = TryGet<T>(entity);

		THROW_INTERNAL_ERROR_IF((std::string("Entity has no component ") + typeid(T).name()).c_str(), component == nullptr);

		return *component;
	}

	template<class T>
	const T& Get(Entity entity) const
	{
		const T* component = TryGet<T>(entity);

		THROW_INTERNAL_ERROR_IF((std::string("Entity has no component ") + typeid(T).name()).c_str(), component == nullptr);

		return *component;
	}

	// nullptr if the entity is invalid or doesn't have the component
	template<class T>
	T* TryGet(Entity entity)
	{
		static_assert(!std::is_empty_v<T>, "Tags have no data, use Has");

		return IsValid(entity) ? m_registry.try_get<T>(ToHandle(entity)) : nullptr;
	}

	template<class T>
	const T* TryGet(Entity entity) const
	{
		static_assert(!std::is_empty_v<T>, "Tags have no data, use Has");

		return IsValid(entity) ? m_registry.try_get<T>(ToHandle(entity)) : nullptr;
	}

	template<class ...T>
	bool Has(Entity entity) const
	{
		return IsValid(entity) && m_registry.all_of<T...>(ToHandle(entity));
	}

	template<class T>
	size_t Count() const
	{
		size_t count = 0;

		for ([[maybe_unused]] const entt::entity handle : m_registry.view<T>())
			count++;

		return count;
	}

public: // iteration
	// calls function(Entity, T&...) for every entity with all of the components. Empty tag types are not passed
	// allowed inside: creating entities, and adding or removing components of the current entity
	// entities have to be destroyed with Scene::DestroyEntity
	template<class ...T, class Function>
	void ForEach(Function&& function)
	{
		auto view = m_registry.view<T...>();

		for (const entt::entity handle : view)
			std::apply([&](auto&& ...components) { function(ToEntity(handle), components...); }, view.get(handle));
	}

	template<class ...T, class Function>
	void ForEach(Function&& function) const
	{
		auto view = m_registry.view<T...>();

		for (const entt::entity handle : view)
			std::apply([&](auto&& ...components) { function(ToEntity(handle), components...); }, view.get(handle));
	}

private:
	static entt::entity ToHandle(Entity entity)
	{
		return static_cast<entt::entity>(entity.GetHandle());
	}

	static Entity ToEntity(entt::entity handle)
	{
		return Entity(static_cast<std::uint32_t>(handle));
	}

	entt::entity GetValidHandle(Entity entity) const
	{
		THROW_INTERNAL_ERROR_IF("Tried to use an invalid entity", !IsValid(entity));

		return ToHandle(entity);
	}

private:
	entt::registry m_registry;
	size_t m_entityCount = 0;
};
