#pragma once
#include "Scene/MaterialProperties.h"
#include "Animation/AnimationSet.h"
#include "Animation/SkinData.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

// contents of a model file as plain data, without GPU or importer types. Nothing is scaled by the import scale,
// which is applied when entities are built

// geometry of one material. Vectors of vertex data which the mesh does not have are empty, the others
// have one element for each position
struct MeshData
{
	std::string name;
	std::uint32_t material = 0; // of the model

	std::vector<DirectX::XMFLOAT3> positions;
	std::vector<DirectX::XMFLOAT3> normals;
	std::vector<DirectX::XMFLOAT3> tangents;
	std::vector<DirectX::XMFLOAT3> bitangents;
	std::vector<DirectX::XMFLOAT2> textureCoords;
	std::vector<DirectX::XMFLOAT4> colors;

	std::vector<std::uint32_t> indices; // triangles, empty for meshes of points or lines
};

struct ModelMaterialData
{
	std::string name; // unique within the model
	MaterialProperties::MaterialProperties properties;
};

struct ModelNodeData
{
	static constexpr std::uint32_t noParent = 0xFFFFFFFF;

	std::string name;
	std::uint32_t parent = noParent; // parents come before their children
	DirectX::XMFLOAT4X4 transform = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }; // local, row vectors
	std::vector<std::uint32_t> meshes; // of the model, only ones with triangles
};

struct ModelPointLightData
{
	DirectX::XMFLOAT3 position = {};
	DirectX::XMFLOAT3 color = {};
};

struct ModelCameraData
{
	DirectX::XMFLOAT3 position = {};
	DirectX::XMFLOAT3 rotation = {};
	float fovAngleY = 0.0f;
	float aspectRatio = 1.0f;
	float nearZ = 0.0f;
	float farZ = 0.0f;
};

struct ModelData
{
	std::vector<MeshData> meshes;
	std::vector<ModelMaterialData> materials;
	std::vector<ModelNodeData> nodes; // depth first, so the index of a node is the one of its joint
	std::vector<ModelPointLightData> pointLights; // the import scale is not applied to lights and cameras
	std::vector<ModelCameraData> cameras;

	// null for a static model, one without bones and animations
	std::shared_ptr<const AnimationSet> animations;
	std::map<std::uint32_t, SkinData> skins; // by node, only skinned ones. One entry of influences for each mesh of the node
};
