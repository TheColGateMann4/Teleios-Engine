#include "GltfInterpolation.h"
#include "GltfFile.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

using GltfJson::GetElement;
using GltfJson::GetMember;
using GltfJson::GetStringOr;
using GltfJson::GetUnsigned;

namespace
{
	// the same mirroring as aiProcess_ConvertToLeftHanded
	DirectX::XMFLOAT3 ToPosition(const float* v, float scale)
	{
		return { v[0] * scale, v[1] * scale, -v[2] * scale };
	}

	DirectX::XMFLOAT3 ToScale(const float* v, float)
	{
		return { v[0], v[1], v[2] };
	}

	DirectX::XMFLOAT4 ToRotation(const float* v, float)
	{
		return { -v[0], -v[1], v[2], v[3] };
	}

	template<class T, class Convert>
	void ReadKeys(GltfFile& file, const rapidjson::Value& sampler, AnimationInterpolation interpolation,
		size_t componentCount, float scale, Convert convert, AnimationKeys<T>& keys)
	{
		const std::vector<float> times = file.ReadAccessor(GetUnsigned(GetMember(sampler, "input")), 1);
		const std::vector<float> values = file.ReadAccessor(GetUnsigned(GetMember(sampler, "output")), componentCount);

		// cubic splines have in-tangent, value and out-tangent for each key
		const size_t perKey = interpolation == AnimationInterpolation::Cubic ? 3 : 1;

		THROW_INTERNAL_ERROR_IF("Animation sampler has mismatched keys and values", values.size() != times.size() * perKey * componentCount);

		keys = {};
		keys.interpolation = interpolation;
		keys.times = times;

		for (size_t i = 0; i < times.size(); i++)
		{
			const float* key = values.data() + i * perKey * componentCount;

			if (interpolation == AnimationInterpolation::Cubic)
			{
				keys.inTangents.push_back(convert(key, scale));
				keys.values.push_back(convert(key + componentCount, scale));
				keys.outTangents.push_back(convert(key + 2 * componentCount, scale));
			}
			else
				keys.values.push_back(convert(key, scale));
		}
	}
}

void GltfInterpolation::Apply(AnimationSet& set, const std::string& path)
{
	GltfFile file(path);

	if (!file.GetRoot().HasMember("animations"))
		return;

	const rapidjson::Value& animations = GetMember(file.GetRoot(), "animations");

	THROW_INTERNAL_ERROR_IF("Number of animations differs from the imported one", !animations.IsArray() || animations.Size() != set.clips.size());

	for (size_t clipIndex = 0; clipIndex < set.clips.size(); clipIndex++)
	{
		const rapidjson::Value& animation = GetElement(animations, clipIndex);
		const rapidjson::Value& channels = GetMember(animation, "channels");

		THROW_INTERNAL_ERROR_IF("Invalid glTF file, channels are not an array", !channels.IsArray());

		for (const rapidjson::Value& channel : channels.GetArray())
		{
			const rapidjson::Value& sampler = GetElement(GetMember(animation, "samplers"), GetUnsigned(GetMember(channel, "sampler")));
			const std::string name = GetStringOr(sampler, "interpolation", "LINEAR");
			const rapidjson::Value& target = GetMember(channel, "target");

			if (name == "LINEAR" || !target.HasMember("node"))
				continue;

			const AnimationInterpolation interpolation = name == "STEP" ? AnimationInterpolation::Step : AnimationInterpolation::Cubic;

			const size_t node = GetUnsigned(target["node"]);
			std::string nodeName = GetStringOr(GetElement(GetMember(file.GetRoot(), "nodes"), node), "name", "");

			// the name assimp gives to unnamed nodes
			if (nodeName.empty())
				nodeName = "nodes[" + std::to_string(node) + "]";

			const std::uint32_t joint = set.skeleton.FindJoint(nodeName);

			const auto track = std::ranges::find(set.clips[clipIndex].tracks, joint, &JointTrack::joint);

			if (track == set.clips[clipIndex].tracks.end())
				continue;

			const std::string targetPath = GetStringOr(target, "path", "");

			if (targetPath == "translation")
				ReadKeys(file, sampler, interpolation, 3, set.scale, ToPosition, track->positions);
			else if (targetPath == "rotation")
				ReadKeys(file, sampler, interpolation, 4, set.scale, ToRotation, track->rotations);
			else if (targetPath == "scale")
				ReadKeys(file, sampler, interpolation, 3, set.scale, ToScale, track->scales);
		}
	}
}
