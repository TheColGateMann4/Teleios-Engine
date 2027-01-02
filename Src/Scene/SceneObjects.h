#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Assets/AssetId.h"
#include "Ecs/Entity.h"
#include "Scene/ComponentTypes.h"

class Graphics;
class Scene;

// what a level designer can put into a scene, for the menu of an editor
namespace SceneObjects
{
	struct Entry
	{
		std::string_view name; // for Create, and of the new entity
		std::string_view category; // for a sub menu
		std::optional<AssetType> asset; // of the asset which Options names
	};

	struct Options
	{
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		std::string asset; // path of the source of a model or prefab
	};

	struct Result
	{
		Entity root; // null if nothing was made
		std::vector<std::string> issues; // why, or what was left out
	};

	std::span<const Entry> GetEntries();

	// meshes need the Graphics of the context, sounds its audio system, bodies its physics world. Without them an entry
	// which is nothing without them makes nothing, the others leave that part out. Throws for a name which isn't there
	Result Create(Scene& scene, std::string_view name, const SceneLoadContext& context, const Options& options = {});

	// the material of new basic shapes, which is added to the scene if it isn't there. Returns its name
	std::string AddDefaultMaterial(Scene& scene, Graphics* graphics);
}
