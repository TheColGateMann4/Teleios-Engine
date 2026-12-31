#pragma once
#include <memory>
#include <string>

struct aiScene;

class FbxImporter
{
public:
	// reads an FBX file with ufbx into a scene in the convention of AnimationImporter::ReadScene: left handed, Y up,
	// clockwise front faces, UV origin at the top left, in metres. Lights, cameras and embedded textures are left out.
	// Every vertex array has one zeroed element past the end, which ModelMesh reads. Throws on failure
	static std::unique_ptr<aiScene> Read(const std::string& file);
};
