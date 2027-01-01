#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Bindables/TextureSettings.h"
#include "Scene/ModelShapes.h"
#include "Scene/SceneAssets.h"

#include <set>

// what the content of a scene or prefab file needs, collected before it is loaded so that jobs can prepare it.
// Components and table entries add what they refer to, see ComponentType::collect. Used by one thread at a time
struct PreparationNeeds
{
	struct Mesh
	{
		std::string model; // path of the source
		float importScale = 1.0f;
		std::uint32_t node = 0;
		std::string nodeName;
		std::uint32_t mesh = 0; // of the node
	};

	// the assets of the load, nullptr: the shared library
	explicit PreparationNeeds(const AssetLibrary* library = nullptr)
		:
		assets(library)
	{}

	SceneAssets assets; // for the current paths of saved assets

	std::vector<Mesh> meshes;
	std::set<std::pair<std::string, float>> animations; // model and import scale
	std::vector<ModelShapeDescription> modelShapes;
	std::set<std::pair<std::string, TextureType>> textures; // which no material has, such as those of decals
	std::set<std::pair<std::string, bool>> clips; // path and whether they are streamed
	std::set<std::string> terrains; // imported tiles, by the path of their source
};
