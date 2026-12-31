#pragma once
#include "AnimationSet.h"
#include "SkinData.h"

#include <memory>
#include <span>
#include <string>

struct aiScene;
struct aiNode;
struct aiMesh;

namespace Assimp
{
	class Importer;
}

// a model file, read by the importer of its extension: .obj and .gltf with assimp, .fbx with ufbx. Extensions are compared
// without case. Owns the scene, throws if it can't be read
class ModelFile
{
public:
	ModelFile(const std::string& file);
	~ModelFile();

	ModelFile(const ModelFile&) = delete;
	ModelFile& operator=(const ModelFile&) = delete;

	const aiScene& GetScene() const;

	// lower case, with the dot
	static std::string GetExtension(const std::string& path);

private:
	std::unique_ptr<Assimp::Importer> m_importer;
	std::unique_ptr<aiScene> m_ownScene;
	const aiScene* m_pScene = nullptr;
};

class AnimationImporter
{
public:
	// reads a file with the flags of ModelImporter, limited to 4 bone weights. Skinned files have to be read with this:
	// assimp loses bone weights when it generates normals for indexed meshes. nullptr on failure, the importer has the message
	static const aiScene* ReadScene(Assimp::Importer& importer, const std::string& file);

	// cached by path and scale while someone holds the set. The path is handled like in ModelImporter.
	// A scene which was already read from the file with ReadScene can be passed to not read it again. Main thread only
	static std::shared_ptr<const AnimationSet> LoadAnimationSet(const std::string& path, float scale, const aiScene* scene = nullptr);

	// assimp loses STEP and CUBICSPLINE of glTF, so here all keys are linear. LoadAnimationSet restores them
	static AnimationSet Import(const aiScene& scene, float scale);

	// all nodes of the scene, at the index of their joint (depth first, parents first)
	static std::vector<const aiNode*> GetJointNodes(const aiScene& scene);

	// skin of the meshes of the node with the joint nodeJoint. Scale has to be the one of the skeleton.
	// Vertices without weights follow the joint of their node
	static SkinData BuildSkin(std::span<const aiMesh* const> meshes, const Skeleton& skeleton, std::uint32_t nodeJoint, float scale);
};
