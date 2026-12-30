#pragma once
#include "Includes/CppIncludes.h"

class Graphics;
class Pipeline;
class CommandList;

class RenderStep
{
protected:
	RenderStep();
	RenderStep(const std::string& name);

public:
	const std::string& GetName() const;

	bool IsEnabled() const;
	// throws for submitted steps which can be instanced
	void SetEnabled(bool enabled);

	// disallow for steps which are disabled or change their geometry at runtime, so they are drawn alone
	void SetInstancingAllowed(bool allowed);
	bool IsInstancingAllowed() const;

	virtual void Initialize(Graphics& graphics, Pipeline& pipeline);
	virtual void Update();

	bool SubmitedStep() const;

	void SetSubmited();

private:
	std::string m_name;
	bool m_enabled = true;
	bool m_submittedJob = false;
	bool m_instancingAllowed = true;
};