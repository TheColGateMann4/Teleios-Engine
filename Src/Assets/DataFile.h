#pragma once
#include "Assets/AssetLibrary.h"
#include "Assets/DataTypes.h"
#include "Serialization/TypeDescription.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// definitions: objects of described structs in .data files, such as a weapon or a wave of a game.
// The content is the name of the type, then the object. Entities in them are not kept
namespace DataFile
{
	// of the layout, raise it when the content changes
	constexpr std::uint32_t version = 1;

	std::vector<std::byte> Write(const TypeDescription& type, const void* object);

	template<class T>
	std::vector<std::byte> Write(const T& object)
	{
		return Write(GetType<T>(), &object);
	}

	// the name of the type. Throws if the content can't be read to its end, which needs no type
	std::string ReadTypeName(std::span<const std::byte> content);

	// Reading throws with the reason for damaged data and for another type than the expected one.
	// Fields whose content can't be used keep their values and are added to issues, without it they throw too.
	// The object may be changed in part when it throws
	void ReadInto(std::span<const std::byte> content, const TypeDescription& type, void* object, std::vector<std::string>* issues = nullptr);

	template<class T>
	T Read(std::span<const std::byte> content, std::vector<std::string>* issues = nullptr)
	{
		T object = {};
		ReadInto(content, GetType<T>(), &object, issues);

		return object;
	}

	// an object of a type of the table
	struct Object
	{
		const DataTypes::Type* type = nullptr;
		std::shared_ptr<void> value;
	};

	// of whichever type the content names, which has to be registered
	Object ReadAny(std::span<const std::byte> content, std::vector<std::string>* issues = nullptr);

	// the file in the source tree, which the importer reads. Written beside it and renamed
	void Save(const std::filesystem::path& path, const TypeDescription& type, const void* object);

	template<class T>
	void Save(const std::filesystem::path& path, const T& object)
	{
		Save(path, GetType<T>(), &object);
	}

	// like ReadInto and ReadAny for such a file, the errors name it
	void ReadSourceInto(const std::filesystem::path& path, const TypeDescription& type, void* object, std::vector<std::string>* issues = nullptr);

	template<class T>
	T ReadSource(const std::filesystem::path& path, std::vector<std::string>* issues = nullptr)
	{
		T object = {};
		ReadSourceInto(path, GetType<T>(), &object, issues);

		return object;
	}

	Object ReadAnySource(const std::filesystem::path& path, std::vector<std::string>* issues = nullptr);

	// the function behind Load: the object of an imported definition, which is shared while someone holds it.
	// Main thread only
	std::shared_ptr<const void> Share(const AssetLibrary& library, AssetId id, const TypeDescription& type, std::shared_ptr<void> (*create)());

	// for the running game: shared and constant. There are no issues to look at, so they throw
	template<class T>
	std::shared_ptr<const T> Load(const AssetLibrary& library, AssetId id)
	{
		return std::static_pointer_cast<const T>(Share(library, id, GetType<T>(), []() -> std::shared_ptr<void> { return std::make_shared<T>(); }));
	}

	template<class T>
	std::shared_ptr<const T> Load(const AssetLibrary& library, std::string_view path)
	{
		return Load<T>(library, library.Require(path, AssetType::Data));
	}

	// from the shared library, by the path of the source or by id
	template<class T>
	std::shared_ptr<const T> Load(std::string_view path)
	{
		return Load<T>(AssetLibrary::GetShared(), path);
	}

	template<class T>
	std::shared_ptr<const T> Load(AssetId id)
	{
		return Load<T>(AssetLibrary::GetShared(), id);
	}
}
