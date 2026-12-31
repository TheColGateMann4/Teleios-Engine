#pragma once
#include "Scene/ModelData.h"

#include <string>

namespace ModelReader
{
	// reads a .obj, .gltf or .fbx file. The path is resolved like the ones of other assets. Needs no GPU, throws on failure
	ModelData Read(const std::string& path);
}
