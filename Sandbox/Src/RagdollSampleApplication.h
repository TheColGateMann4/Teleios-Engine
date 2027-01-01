#pragma once
#include "Application.h"

#include <string>
#include <vector>

// characters which walk, fall as ragdolls and get up, and leave a mark with each step, which an event of their clips
// tells. "Sandbox.exe -ragdoll". A click or F pushes the character in the middle of the view, H only its arm or leg,
// G gets all up. "-auto" does all of that by itself, "-pictures <start of a path>" saves pictures of it and exits
class RagdollSampleApplication : public Application
{
public:
	RagdollSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

public:
	// numbers of the scene, for "-report"
	std::string GetReportDetails();

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private:
	struct Character
	{
		Entity entity;
		float speed = 1.0f; // in metres per second
		float forward = 0.0f; // yaw of the front of the model
		float radius = 2.0f; // of the circle it walks
		float standing = 0.0f; // seconds it still stands after getting up
		bool isFox = false;
	};

private: // scene
	void AddCharacter(const char* model, float scale, float angle, float radius, float speed, float forward, bool isFox);
	void CreateMarks();

private: // update
	void Walk(Character& character, float deltaTime);
	void MarkStep(const SceneAnimationEvent& event);
	void Push(Entity entity, DirectX::XMFLOAT3 point, DirectX::XMFLOAT3 direction);
	void PushAimed(bool isPartOnly);
	void PushCharacter(std::size_t character, DirectX::XMFLOAT3 direction);
	void PushPart(std::size_t character);
	void GetAllUp();
	void RunScript(float deltaTime);
	void DrawPanel();

private:
	std::vector<Character> m_characters;
	std::vector<Entity> m_marks;
	std::size_t m_nextMark = 0;
	unsigned int m_steps = 0;

	bool m_isAutomatic = false;
	std::string m_pictures;
	float m_time = 0.0f;
	int m_phase = 0;
	unsigned int m_falls = 0;
};
