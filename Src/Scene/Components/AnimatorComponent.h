#pragma once
#include "Animation/AnimationPose.h"
#include "Animation/AnimationSet.h"
#include "Animation/BoneMask.h"
#include "Animation/ClipPlayback.h"
#include "Animation/JointOverrides.h"

#include <memory>

enum class AnimationLayerMode
{
	Override, // replaces the pose below it
	Additive // adds the difference between its clips and their reference
};

enum class AdditiveReference
{
	FirstFrame, // of each clip of the layer
	BindPose
};

// plays clips of an animation set, on the root entity of a model. Updated by AnimationSystem.
// The pose is the base layer, then the further layers in their order, then the joint overrides
class AnimatorComponent
{
public:
	using PlayingClip = ClipPlayback::PlayingClip;

	// a value which moves to its target over a time
	struct Ramp
	{
		float value = 1.0f;
		float start = 1.0f;
		float target = 1.0f;
		float time = 0.0f;
		float elapsed = 0.0f;

		bool Set(float newTarget, float fadeTime); // true when the value changed at once
		bool Advance(float deltaTime); // true when the value changed
	};

	struct Layer
	{
		std::string name;
		BoneMask mask;
		AnimationLayerMode mode = AnimationLayerMode::Override;
		AdditiveReference reference = AdditiveReference::FirstFrame;
		ClipPlayback playback;
		Ramp weight;
		Ramp presence; // fades the layer out when it is stopped, and back in

		float GetWeight() const; // what it is blended with, 0 without clips
	};

	// a layer as plain data
	struct LayerState
	{
		std::string name;
		BoneMask mask;
		AnimationLayerMode mode = AnimationLayerMode::Override;
		AdditiveReference reference = AdditiveReference::FirstFrame;
		ClipPlayback::State playback;
		Ramp weight;
		Ramp presence;
	};

	// everything which decides the pose and how it goes on, without the animation set. For saving
	struct State
	{
		ClipPlayback::State base;
		std::vector<LayerState> layers;
		std::vector<JointOverride> overrides;
		float speed = 1.0f;
		bool paused = false;
	};

public:
	static constexpr size_t maxPlayingClips = ClipPlayback::maxPlayingClips;

public:
	AnimatorComponent() = default;
	explicit AnimatorComponent(std::shared_ptr<const AnimationSet> animations);

public: // control of the base layer
	// cross-fades from whatever is playing over fadeTime seconds. Negative speed starts at the end.
	// Playing the newest clip again before it finished only changes loop and speed
	void Play(std::uint32_t clip, float fadeTime = 0.0f, bool loop = true, float speed = 1.0f);
	void Play(const std::string& clipName, float fadeTime = 0.0f, bool loop = true, float speed = 1.0f);

	// plays two looping clips mixed by weight, 0 is only the first one. For blends which change every frame, such as
	// walking and running by speed: clips which already play keep their times, and no fade runs
	void SetBlend(std::uint32_t first, std::uint32_t second, float weight, float firstSpeed = 1.0f, float secondSpeed = 1.0f);

	// back to the bind pose
	void Stop();

	void SetPaused(bool paused); // of all layers
	void SetSpeed(float speed); // of all layers
	void SetTime(float time); // of the newest clip, wrapped or clamped to it

public: // control of further layers
	// returns the index of the layer, which stays. An empty mask stands for all joints
	std::size_t AddLayer(std::string name, BoneMask mask = {}, AnimationLayerMode mode = AnimationLayerMode::Override,
		AdditiveReference reference = AdditiveReference::FirstFrame);

	// like Play, a layer which plays nothing is faded in
	void PlayOnLayer(std::size_t layer, std::uint32_t clip, float fadeTime = 0.0f, bool loop = true, float speed = 1.0f);
	void PlayOnLayer(std::size_t layer, const std::string& clipName, float fadeTime = 0.0f, bool loop = true, float speed = 1.0f);

	// fades the layer out over fadeTime seconds and removes its clips
	void StopLayer(std::size_t layer, float fadeTime = 0.0f);

	// from 0 to 1, 1 for a new layer
	void SetLayerWeight(std::size_t layer, float weight, float fadeTime = 0.0f);
	void SetLayerMask(std::size_t layer, BoneMask mask);

public: // joint overrides, which persist until they are cleared. One for each joint, a new one replaces it
	// the rotation is a quaternion, weight blends from the animated pose
	void SetJointOverride(std::uint32_t joint, const DirectX::XMFLOAT4& rotation, float weight = 1.0f, JointOverrideSpace space = JointOverrideSpace::Local);

	// turns the joint so that the axis, given in the space of the joint, points in a direction or at a target in the space of
	// the entity. Turns by at most maxAngle from the animated pose
	void AimJoint(std::uint32_t joint, const DirectX::XMFLOAT3& axis, const DirectX::XMFLOAT3& direction,
		float maxAngle = DirectX::XM_PI, float weight = 1.0f);
	void AimJointAt(std::uint32_t joint, const DirectX::XMFLOAT3& axis, const DirectX::XMFLOAT3& target,
		float maxAngle = DirectX::XM_PI, float weight = 1.0f);

	void ClearJointOverride(std::uint32_t joint);
	void ClearJointOverrides();

public: // state
	const std::shared_ptr<const AnimationSet>& GetAnimations() const;
	const std::vector<PlayingClip>& GetPlayingClips() const; // of the base layer, oldest first
	const std::vector<Layer>& GetLayers() const; // without the base layer
	const std::vector<JointOverride>& GetJointOverrides() const; // sorted by joint
	float GetTime() const; // of the newest clip, 0 without one
	float GetSpeed() const;
	bool IsPaused() const;
	bool IsPlaying() const; // has a clip which is not paused and not at its end
	bool HasFinished() const; // the newest clip does not loop and is at its end

	// matrices from joint space to the space of the entity, empty before the first Update
	const std::vector<DirectX::XMMATRIX>& GetModelMatrices() const;

	// changes whenever the model matrices do, 0 before the first Update
	std::uint64_t GetPoseRevision() const;

public: // all of the state at once
	State GetState() const;
	// replaces it, the next Update calculates the pose. Throws for clips, joints or masks which don't fit the animations
	void SetState(State state);

public:
	// advances the clips and calculates the matrices, if anything changed
	void Update(float deltaTime);

private:
	Layer& GetLayer(std::size_t layer);
	void SetOverride(const JointOverride& change);
	void AdvanceLayers(float deltaTime);
	void ApplyLayers();
	void Evaluate();

private:
	std::shared_ptr<const AnimationSet> m_animations;
	ClipPlayback m_base;
	std::vector<Layer> m_layers;
	std::vector<JointOverride> m_overrides;
	float m_speed = 1.0f;
	bool m_paused = false;

	// runtime data
	bool m_outdated = true;
	std::uint64_t m_revision = 0;
	std::vector<DirectX::XMMATRIX> m_modelMatrices;
	AnimationPose m_pose;
	AnimationPose m_sample;
	AnimationPose m_layerPose;
	AnimationPose m_referencePose;
};
