#include "PhysicsWorld.h"
#include "Physics/PhysX/PhysXWorld.h"

std::unique_ptr<PhysicsWorld> PhysicsWorld::Create(const PhysicsWorldOptions& options)
{
	return std::make_unique<PhysXWorld>(options);
}

DirectX::XMFLOAT3 PhysicsWorldOptions::GetGravity() const
{
	return m_gravity;
}

float PhysicsWorldOptions::GetFixedTimestep() const
{
	return m_fixedTimestep;
}

unsigned int PhysicsWorldOptions::GetMaxStepsPerUpdate() const
{
	return m_maxStepsPerUpdate;
}

unsigned int PhysicsWorldOptions::GetWorkerThreadCount() const
{
	return m_workerThreadCount;
}

PhysicsSolver PhysicsWorldOptions::GetSolver() const
{
	return m_solver;
}

void PhysicsWorldOptions::SetGravity(DirectX::XMFLOAT3 gravity)
{
	m_gravity = gravity;
}

void PhysicsWorldOptions::SetFixedTimestep(float fixedTimestep)
{
	m_fixedTimestep = fixedTimestep;
}

void PhysicsWorldOptions::SetMaxStepsPerUpdate(unsigned int maxStepsPerUpdate)
{
	m_maxStepsPerUpdate = maxStepsPerUpdate;
}

void PhysicsWorldOptions::SetWorkerThreadCount(unsigned int workerThreadCount)
{
	m_workerThreadCount = workerThreadCount;
}

void PhysicsWorldOptions::SetSolver(PhysicsSolver solver)
{
	m_solver = solver;
}
