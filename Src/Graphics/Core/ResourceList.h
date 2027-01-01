#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Core/Graphics.h"

class ResourceList
{
public:
	template<class T, class ...Params>
	static std::shared_ptr<T> GetResource(Graphics& graphics, Params&& ...creationParams)
	{
		std::string identifier = T::GetIdentifier(creationParams...);
		return GetResourceByID<T>(identifier, graphics, std::forward<Params>(creationParams)...);
	}

	template<class T, class ...Params>
	static std::shared_ptr<T> GetResource(Params&& ...creationParams)
	{
		std::string identifier = T::GetIdentifier(creationParams...);
		return GetResourceByID<T>(identifier, std::forward<Params>(creationParams)...);
	}

	// null if there is none, for what is costly to prepare
	template<class T>
	static std::shared_ptr<T> FindResourceByID(const std::string& identifier)
	{
		const auto found = GetMap().find(ResourceKey{typeid(T), identifier});

		return found == GetMap().end() ? nullptr : std::static_pointer_cast<T>(found->second);
	}

	template<class T, class ...Params>
	static std::shared_ptr<T> GetResourceByID(const std::string& identifier, Params&& ...creationParams)
	{
		auto& map = GetMap();

		auto key = ResourceKey{typeid(T), identifier};

		auto [iterator, inserted] = map.try_emplace(key);

		// stays valid also if the constructor adds other resources
		std::shared_ptr<void>& resource = iterator->second;

		if (inserted)
		{
			// an empty entry would be given out for a resource which could not be created
			try
			{
				resource = std::make_shared<T>(std::forward<Params>(creationParams)...);
			}
			catch (...)
			{
				map.erase(key);
				throw;
			}
		}

		return std::static_pointer_cast<T>(resource);
	}

	template<class T>
	static bool Contains(const std::string& identifier)
	{
		return GetMap().contains(ResourceKey{typeid(T), identifier});
	}

	static void ClearUnusedResources(Graphics& graphics)
	{
		auto& map = GetMap();

		for (auto it = map.begin(); it != map.end(); )
		{
			if (it->second.use_count() == 1)
			{
				graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(it->second));
				it = map.erase(it);
			}
			else
			{
				it++;
			}
		}
	}

private:
	using ResourceKey = std::pair<std::type_index, std::string>;

	struct ResourceKeyHash
	{
		size_t operator()(const ResourceKey& key) const
		{
			return std::hash<std::type_index>{}(key.first) ^
				std::hash<std::string>{}(key.second);
		}
	};

	static auto& GetMap()
	{
		static std::unordered_map<ResourceKey, std::shared_ptr<void>, ResourceKeyHash> resources;
		return resources;
	}
};