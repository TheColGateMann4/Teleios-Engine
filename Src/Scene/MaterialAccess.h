#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/ComponentAccess.h"

// shows and changes the materials of a scene, for the panels and the undo of an editor, like ComponentAccess does it for
// components. Changes go through Scene::ReplaceMaterial, so all meshes show them from the next update on, and they need
// the Graphics in the context if the scene has one. Functions throw for a material which the scene doesn't have.
//
// Materials of models come with their model and are not saved, so they can't be changed: MakeSceneMaterial makes one of
// the scene of it, which the entities use from then on
namespace MaterialAccess
{
	enum class Origin
	{
		Scene, // saved with it
		Model
	};

	struct Info
	{
		std::string name;
		Origin origin = Origin::Scene;
		bool isSkinned = false; // only fits meshes whose vertices have bones, and they only fit such ones
		size_t userCount = 0; // entities
	};

	// as of components. Fields of depth 0 are groups, which only have the fields of the group as parts
	using Field = ComponentAccess::Field;

	// sorted by name
	std::vector<Info> GetMaterials(const Scene& scene);
	std::vector<Entity> GetUsers(const Scene& scene, std::string_view name);

	// a plain grey one. Returns its name, which is 'name' or 'name' with a number if that is taken
	std::string Add(Scene& scene, std::string_view name, const SceneLoadContext& context = {});
	std::string Duplicate(Scene& scene, std::string_view name, std::string_view newName, const SceneLoadContext& context = {});

	// of a material of a model: a copy which the scene saves, and which every entity uses instead from now on. Returns
	// its name. To undo it, remove the copy with the old name as replacement
	std::string MakeSceneMaterial(Scene& scene, std::string_view name, const SceneLoadContext& context = {});

	// the entities follow. Names with '@' are those of models, and ones starting with '$' those of the engine
	void Rename(Scene& scene, std::string_view name, std::string_view newName);

	// one which is used only goes with a replacement, which its entities use then. Returns why it stays
	std::vector<std::string> Remove(Scene& scene, std::string_view name, const SceneLoadContext& context = {}, std::string_view replacement = {});

	// which fields there are follows from the workflow and the surface shader. Maps are paths of textures, empty for none
	std::vector<Field> GetFields(const Scene& scene, std::string_view name);
	std::optional<DynamicValue> Get(const Scene& scene, std::string_view name, std::string_view path);

	// returns why the material stayed as it was, such as a texture which is missing
	std::vector<std::string> Set(Scene& scene, std::string_view name, std::string_view path, DynamicValue value, const SceneLoadContext& context = {});

	// the whole material as bytes, for undo. They are only good while the program runs
	std::vector<std::byte> Save(const Scene& scene, std::string_view name);
	// adds it if the scene has none of the name
	std::vector<std::string> Load(Scene& scene, std::string_view name, std::span<const std::byte> data, const SceneLoadContext& context = {});
}
