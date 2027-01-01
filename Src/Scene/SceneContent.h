#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/SceneFile.h"

#include <memory>
#include <span>

struct PrefabPlacement;

// the content of scene and prefab files, read once and then added to scenes any number of times. What is costly to make,
// such as models, physics shapes and the objects of the tables, is made once and shared by all of them.
// Implemented in SceneFile.cpp, next to the writing of the format
class SceneContent
{
public:
	// reads and checks what needs no scene, throws for damaged data. The data has to outlive this
	explicit SceneContent(std::span<const std::byte> data);
	~SceneContent();

	SceneContent(const SceneContent&) = delete;
	SceneContent& operator=(const SceneContent&) = delete;

public:
	// false for the content of a prefab
	bool HasSettings() const;

	// of the entities without parent
	size_t GetRootCount() const;

	// adds the entities to the scene. With a placement everything gets new ids and neither settings nor camera change,
	// and its only root is put there before anything is made at the place of an entity.
	// Throws for damaged data, what was created until then is in the result
	void Create(Scene& scene, const SceneLoadContext& context, const PrefabPlacement* placement, SceneLoadResult& result);

	// what the exception which is being handled says
	static std::string GetExceptionReason();

private:
	struct Data;

private:
	std::unique_ptr<Data> m_data;
};
