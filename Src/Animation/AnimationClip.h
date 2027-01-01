#pragma once
#include "AnimationEvents.h"

#include <DirectXMath.h>

#include <cstdint>
#include <string>
#include <vector>

enum class AnimationInterpolation
{
	Step,
	Linear,
	Cubic // cubic Hermite spline with tangents, as in glTF
};

// keys of one property of a joint. Times are in seconds and ascending
template<class T>
struct AnimationKeys
{
	AnimationInterpolation interpolation = AnimationInterpolation::Linear;
	std::vector<float> times;
	std::vector<T> values;
	std::vector<T> inTangents; // only for Cubic, one for each key
	std::vector<T> outTangents;
};

// properties without keys stay in the bind pose
struct JointTrack
{
	std::uint32_t joint = 0;
	AnimationKeys<DirectX::XMFLOAT3> positions;
	AnimationKeys<DirectX::XMFLOAT4> rotations;
	AnimationKeys<DirectX::XMFLOAT3> scales;
};

struct AnimationClip
{
	std::string name; // may be empty
	float duration = 0.0f; // in seconds
	std::vector<JointTrack> tracks;
	std::vector<AnimationEvent> events; // sorted by time, see AnimationEvents::Add
};
