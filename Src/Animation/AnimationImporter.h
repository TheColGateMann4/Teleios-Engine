#pragma once
#include "AnimationSet.h"
#include "SkinData.h"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>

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

// skin of a node as its file has it, for a mesh whose bones assimp took from the skin of another node
struct NodeSkin
{
	// both for each joint of the skin, which is also the order of the bones of the meshes
	std::vector<std::uint32_t> joints; // of the skeleton
	std::vector<DirectX::XMFLOAT4X4> inverseBinds; // left handed and scaled like the imported ones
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

	// the set of LoadAnimationSet, made by create if nothing holds one for the path and scale. Main thread only
	static std::shared_ptr<const AnimationSet> ShareAnimationSet(const std::string& path, float scale, const std::function<AnimationSet()>& create);

	// unscaled set of a scene which was read from the file at the path, with the STEP and CUBICSPLINE keys of glTF
	static AnimationSet ReadAnimationSet(const aiScene& scene, const std::string& path);

	// assimp loses STEP and CUBICSPLINE of glTF, so here all keys are linear. LoadAnimationSet restores them
	static AnimationSet Import(const aiScene& scene, float scale);

	// all nodes of the scene, at the index of their joint (depth first, parents first)
	static std::vector<const aiNode*> GetJointNodes(const aiScene& scene);

	// assimp gives a mesh only one set of bones. For .gltf files with meshes which are used by nodes with different
	// skins, returns the skins of those nodes by their joint. Empty for all other files
	static std::unordered_map<std::uint32_t, NodeSkin> LoadSharedSkins(const std::string& path, const Skeleton& skeleton, float scale);

	// skin of the meshes of the node with the joint nodeJoint. Scale has to be the one of the skeleton.
	// Vertices without weights follow the joint of their node. nodeSkin replaces the joints and matrices of the bones
	static SkinData BuildSkin(std::span<const aiMesh* const> meshes, const Skeleton& skeleton, std::uint32_t nodeJoint, float scale,
		const NodeSkin* nodeSkin = nullptr);
};
