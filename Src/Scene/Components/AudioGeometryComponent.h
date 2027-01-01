#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioGeometry.h"

// added with Scene::AddAudioGeometry. Movable geometry follows the world transform of its entity, without its scale
struct AudioGeometryComponent
{
	AudioGeometryComponent() = default;
	AudioGeometryComponent(AudioGeometryComponent&&) noexcept = default;
	AudioGeometryComponent& operator=(AudioGeometryComponent&&) noexcept = default;
	AudioGeometryComponent(const AudioGeometryComponent&) = delete;
	AudioGeometryComponent& operator=(const AudioGeometryComponent&) = delete;

	// saved data
	AudioMaterial material;
	bool isMovable = false;
	std::shared_ptr<const AudioGeometryMesh> mesh; // in the space of the entity, without its scale

	// runtime data
	std::unique_ptr<AudioGeometry> geometry;
	AudioPose appliedPose;
};
