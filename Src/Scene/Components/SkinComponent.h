#pragma once
#include "Animation/SkinData.h"
#include "Ecs/Entity.h"

// on an entity with a skinned mesh, which is a child of the animator entity with an identity transform
struct SkinComponent
{
	// set by whoever creates the entity, from SkinData
	Entity animator;
	std::vector<SkinPaletteEntry> palette;
	std::vector<BoundingBox> jointBounds; // one for each palette entry

	// runtime data, written by AnimationSystem
	std::vector<DirectX::XMMATRIX> matrices; // skinning matrices (row vectors), one for each palette entry
	BoundingBox boundingBox; // of the posed skin, in the space of the animator entity
	std::uint64_t revision = 0; // changes whenever the matrices do
	std::uint64_t appliedPoseRevision = 0; // set to 0 after changing the data above
};
