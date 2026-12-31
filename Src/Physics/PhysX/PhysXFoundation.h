#pragma once
#include "Includes/CppIncludes.h"
#include <mutex>

#include <physx/PxPhysicsAPI.h>

// internal to the PhysX backend, nothing outside of it may include this

// collects errors reported by PhysX, they can't be thrown from inside of the callback
class PhysXErrorCallback : public physx::PxErrorCallback
{
public:
	PhysXErrorCallback() = default;
	PhysXErrorCallback(const PhysXErrorCallback&) = delete;
	PhysXErrorCallback& operator=(const PhysXErrorCallback&) = delete;

public:
	virtual void reportError(physx::PxErrorCode::Enum code, const char* message, const char* file, int line) override;

	// returns and clears collected errors
	std::string TakeErrors();

private:
	std::mutex m_mutex;
	std::string m_errors;
};

// PxFoundation can exist only once per process, so it is shared by every PhysicsWorld
class PhysXFoundation
{
public:
	static std::shared_ptr<PhysXFoundation> GetShared();

	PhysXFoundation();
	PhysXFoundation(const PhysXFoundation&) = delete;
	PhysXFoundation& operator=(const PhysXFoundation&) = delete;
	~PhysXFoundation();

public:
	physx::PxPhysics& GetPhysics();

	void ThrowIfErrorsReported();

	// returns and clears collected errors, for callers which add to the message or ignore them
	std::string TakeErrors();

private:
	void Release();

private:
	physx::PxDefaultAllocator m_allocator;
	PhysXErrorCallback m_errorCallback;
	physx::PxFoundation* m_pFoundation = nullptr;
	physx::PxPhysics* m_pPhysics = nullptr;
};
