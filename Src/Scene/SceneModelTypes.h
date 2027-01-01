#pragma once
#include "Includes/CppIncludes.h"
#include "Animation/AnimationSet.h"
#include "Scene/ModelData.h"
#include "Scene/SceneAssets.h"
#include "Scene/Components/AnimatorComponent.h"

struct ComponentType;

// what scene files hold of models and animations: the model of an entity, the sources of its meshes, its animator,
// and what follows it, which is the skin and the joint attachment
namespace SceneModelTypes
{
	std::vector<ComponentType> Create();

	// a node or joint by its number if the name still fits, otherwise by name if exactly one has it
	std::optional<std::uint32_t> FindNode(const ModelData& model, std::uint32_t node, const std::string& name);
	std::optional<std::uint32_t> FindJoint(const Skeleton& skeleton, std::uint32_t joint, const std::string& name);
	std::optional<std::uint32_t> FindClip(const AnimationSet& animations, std::uint32_t clip, const std::string& name);

	struct SavedClip
	{
		std::uint32_t clip = 0;
		std::string name;
		float time = 0.0f;
		float speed = 1.0f;
		bool loop = true;
		float weight = 1.0f;
		float fadeStartWeight = 0.0f;
	};

	struct SavedPlayback
	{
		std::vector<SavedClip> clips;
		float fadeTime = 0.0f;
		float fadeElapsed = 0.0f;
	};

	struct SavedRamp
	{
		float value = 1.0f;
		float start = 1.0f;
		float target = 1.0f;
		float time = 0.0f;
		float elapsed = 0.0f;
	};

	// of a joint whose weight in a mask isn't 0
	struct SavedJointWeight
	{
		std::uint32_t joint = 0;
		std::string name;
		float weight = 0.0f;
	};

	struct SavedLayer
	{
		std::string name;
		bool hasMask = false;
		std::vector<SavedJointWeight> mask;
		AnimationLayerMode mode = AnimationLayerMode::Override;
		AdditiveReference reference = AdditiveReference::FirstFrame;
		SavedPlayback playback;
		SavedRamp weight;
		SavedRamp presence;
	};

	struct SavedOverride
	{
		std::uint32_t joint = 0;
		std::string jointName;
		JointOverrideType type = JointOverrideType::Rotation;
		JointOverrideSpace space = JointOverrideSpace::Local;
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 axis = { 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 aim = { 0.0f, 0.0f, 1.0f };
		float maxAngle = 0.0f;
		float weight = 1.0f;
	};

	struct SavedAnimator
	{
		AssetPath model; // of the animation set
		float importScale = 1.0f;
		SavedPlayback base;
		std::vector<SavedLayer> layers;
		std::vector<SavedOverride> overrides;
		float speed = 1.0f;
		bool paused = false;
	};

	// without the model and import scale
	SavedAnimator SaveAnimator(const AnimatorComponent::State& state, const AnimationSet& animations);

	// for AnimatorComponent::SetState. Clips and joints which the set doesn't have are left out and named in 'missing'.
	// Throws for values which are no numbers
	AnimatorComponent::State RestoreAnimator(const SavedAnimator& saved, const AnimationSet& animations, std::vector<std::string>& missing);
}
