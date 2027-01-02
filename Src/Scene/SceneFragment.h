#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/SceneFile.h"

#include <cstddef>
#include <memory>
#include <span>

class AssetLibrary;
class Scene;

// the id stays with an entity also when it is destroyed and restored, which its handle doesn't
std::uint64_t GetEntityId(const Scene& scene, Entity entity); // throws for a destroyed one

// null if no living entity has the id. Looks through all entities
Entity FindEntityById(const Scene& scene, std::uint64_t id);

// some entities of a scene with everything below them, for undo and for copies. It has their components as a scene file
// does, so what SceneFile can't save is not in it, which the issues tell. The objects which components share, such as
// decal materials, physics shapes and render textures, are kept themselves. Components without a registered type are
// always kept, whatever keepsUnknownComponents of the context says. Main thread only
class SceneFragment
{
public:
	// children come with their parents, an entity below another one of the list counts once. Throws for a destroyed one
	static SceneFragment Capture(const Scene& scene, std::span<const Entity> entities, const AssetLibrary* library = nullptr);

	~SceneFragment();
	SceneFragment(const SceneFragment&) = delete;
	SceneFragment& operator=(const SceneFragment&) = delete;
	SceneFragment(SceneFragment&&) noexcept;
	SceneFragment& operator=(SceneFragment&&) noexcept;

public:
	// the entities with their ids and names, below their parents at the same places among the children. References to and
	// from the entities which stayed are set again, and the camera which was the active one is it again.
	// Works also before the scene removed the destroyed ones. Throws if a living entity has one of the ids, and for what
	// the context lacks, the scene then has none of the entities after its next update.
	// The roots of the result are the captured entities which had no captured one above them
	SceneLoadResult Restore(Scene& scene, const SceneLoadContext& context = {}) const;

	// a copy with new ids and names, beside the originals. References inside of it point to the copy, others stay
	SceneLoadResult Duplicate(Scene& scene, const SceneLoadContext& context = {}) const;

	// what was left out
	const std::vector<std::string>& GetIssues() const;

	// bytes of the content, without the shared objects which are kept
	size_t GetSize() const;

private:
	struct Data;

	explicit SceneFragment(std::unique_ptr<Data> data);

	SceneLoadResult Add(Scene& scene, const SceneLoadContext& context, bool keepsIds) const;

private:
	std::unique_ptr<Data> m_data;
};
