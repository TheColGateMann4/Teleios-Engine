#include "RenderJob.h"
#include "Macros/ErrorMacros.h"

RenderJob::JobGroup RenderJob::GetJobGroup(JobType jobType)
{
	switch (jobType)
	{
		case JobType::None:
			return JobGroup::None;

		case JobType::GBuffer:
		case JobType::Depth:
		case JobType::Emissive:
		case JobType::VisibleDebug:
		case JobType::OccludedDebug:
		case JobType::Transparent:
		case JobType::ViewModel:
		case JobType::Velocity:
		case JobType::ViewModelVelocity:
		case JobType::SurfaceEmissive:
			return JobGroup::Geometry;

		default:
			THROW_INTERNAL_ERROR("Failed to map job type to group");
	}
}

RenderJob::RenderJob(JobType type)
	:
	m_type(type)
{

}

void RenderJob::Initialize(Graphics& graphics, Pipeline& pipeline)
{
	
}

void RenderJob::Update(Graphics& graphics)
{

}

bool RenderJob::IsValid(RenderPass* pass, Scene& scene) const
{
	return true;
}

RenderJob::JobType RenderJob::GetType() const
{
	return m_type;
}