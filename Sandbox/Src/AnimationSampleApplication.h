#pragma once
#include "Application.h"

// skinned characters, blending, attachments and a crowd. "Sandbox.exe -animation"
class AnimationSampleApplication : public Application
{
public:
	// a duration runs a script which tries everything, prints to the standard output and ends the program
	AnimationSampleApplication(unsigned int width, unsigned int height, const char* name, std::optional<float> duration);

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;
	virtual void OnLateUpdate(float deltaTime) override;

private:
	enum class CheckResult
	{
		Waiting,
		Passed,
		Failed
	};

	enum CheckType
	{
		check_joint,
		check_attachment,
		check_fade,
		check_box,
		check_crowd,
		check_count
	};

	struct Character
	{
		std::string name;
		Entity root;
	};

private: // scene
	Entity AddCharacter(const std::string& name, const char* model, float scale, DirectX::XMFLOAT3 position, float yaw, std::uint32_t clip);
	void CreateHeadBox(Entity fox);
	void SetCrowd(unsigned int count);

private: // update
	void UpdateWalker(float deltaTime);
	void RunScript(float deltaTime);
	void UpdateChecks();
	void Decide(CheckType check, bool passed);
	void DrawPanel();
	void DrawAnimatorControls(Entity root);
	void PrintPerformance(const std::string& label);
	void PrintChecks();

private:
	std::optional<float> m_duration;

	std::vector<Character> m_characters;
	int m_selected = 0;

	Entity m_fox; // the one with the box on its head
	Entity m_headBox;
	std::uint32_t m_headJoint = 0;

	Entity m_walker;
	float m_walkerAngle = 0.0f;
	float m_walkerSpeed = 1.2f; // in metres per second
	float m_walkerWeight = 0.0f; // of running
	bool m_isWalkerSpeedAutomatic = true;
	float m_walkerTime = 0.0f;

	std::vector<Entity> m_crowd;
	float m_fadeTime = 0.3f;

	// script and checks
	float m_time = 0.0f;
	bool m_isFirstFrame = true;
	int m_phase = 0;
	std::array<CheckResult, check_count> m_checks = {};
	std::optional<DirectX::XMFLOAT3> m_headStart;
	float m_headTravel = 0.0f;
	float m_attachmentError = 0.0f;
	bool m_isBoxWrong = false;
	std::optional<float> m_boxStartWidth;
	float m_boxWidthChange = 0.0f;
	std::size_t m_jobsWithoutCrowd = 0;
	std::size_t m_instancesWithoutCrowd = 0;
};

// "-animation -duration <seconds>": runs the script until its end and returns the exit code of the program
int RunScriptedAnimationSample(const char* commandLine);
