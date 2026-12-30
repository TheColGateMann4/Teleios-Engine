#include "RenderStep.h"

#include "Macros/ErrorMacros.h"

RenderStep::RenderStep()
	:
	m_name("Unnamed")
{

}

RenderStep::RenderStep(const std::string& name)
	:
	m_name(name)
{

}

const std::string& RenderStep::GetName() const
{
	return m_name;
}

bool RenderStep::IsEnabled() const
{
	return m_enabled;
}

void RenderStep::SetEnabled(bool enabled)
{
	THROW_OBJECT_STATE_ERROR_IF("Can't enable or disable a submitted step which allows instancing", m_submittedJob && m_instancingAllowed);

	m_enabled = enabled;
}

void RenderStep::SetInstancingAllowed(bool allowed)
{
	THROW_OBJECT_STATE_ERROR_IF("Instancing can't be changed after the step was submitted", m_submittedJob);

	m_instancingAllowed = allowed;
}

bool RenderStep::IsInstancingAllowed() const
{
	return m_instancingAllowed;
}

void RenderStep::Initialize(Graphics& graphics, Pipeline& pipeline)
{

}

void RenderStep::Update()
{

}

bool RenderStep::SubmitedStep() const
{
	return m_submittedJob;
}

void RenderStep::SetSubmited()
{
	m_submittedJob = true;
}