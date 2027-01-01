#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioTypes.h"

// triangles which geometry was made of, constant, so that any number of entities can share them
struct AudioGeometryMesh
{
	std::vector<DirectX::XMFLOAT3> vertices;
	std::vector<unsigned int> indices; // clockwise front faces
};

struct AudioMeshDescription
{
	std::vector<DirectX::XMFLOAT3> vertices;
	std::vector<unsigned int> indices; // triangles, clockwise front faces as in drawn meshes
	AudioMaterial material;
	AudioPose pose;
	bool isMovable = false;
};

// mesh which blocks and reflects sound, created by AudioSystem::CreateGeometry and removed by destroying it
class AudioGeometry
{
public:
	AudioGeometry() = default;
	AudioGeometry(const AudioGeometry&) = delete;
	AudioGeometry& operator=(const AudioGeometry&) = delete;
	virtual ~AudioGeometry() = default;

public:
	virtual void SetPose(const AudioPose& pose) = 0; // only for movable geometry
};
