#include "PhysXFoundation.h"
#include "Macros/ErrorMacros.h"
#include "System/Log.h"

#include <utility>

namespace
{
	thread_local std::string* t_capture = nullptr;
}

void PhysXErrorCallback::reportError(physx::PxErrorCode::Enum code, const char* message, const char* file, int line)
{
	const std::string description = std::string(message) + " [" + file + ":" + std::to_string(line) + "]";
	const std::string text = "[PhysX] " + description + "\n";

	const bool isInfo = code == physx::PxErrorCode::eDEBUG_INFO;
	const bool isWarning = code == physx::PxErrorCode::eDEBUG_WARNING || code == physx::PxErrorCode::ePERF_WARNING;

	Log::Write(isInfo ? LogLevel::Info : isWarning ? LogLevel::Warning : LogLevel::Error, "PhysX", description);

	// information and warnings are only logged
	if (isInfo || isWarning)
		return;

	if (t_capture != nullptr)
	{
		*t_capture += text;
		return;
	}

	std::lock_guard<std::mutex> lock(m_mutex);
	m_errors += text;
}

PhysXErrorCapture::PhysXErrorCapture()
	:
	m_pPrevious(std::exchange(t_capture, &m_errors))
{

}

PhysXErrorCapture::~PhysXErrorCapture()
{
	t_capture = m_pPrevious;
}

std::string PhysXErrorCapture::TakeErrors()
{
	return std::exchange(m_errors, {});
}

std::string PhysXErrorCallback::TakeErrors()
{
	std::lock_guard<std::mutex> lock(m_mutex);

	std::string errors = std::move(m_errors);
	m_errors.clear();

	return errors;
}

std::shared_ptr<PhysXFoundation> PhysXFoundation::GetShared()
{
	static std::mutex mutex;
	static std::weak_ptr<PhysXFoundation> weakFoundation;

	std::lock_guard<std::mutex> lock(mutex);

	std::shared_ptr<PhysXFoundation> foundation = weakFoundation.lock();

	if (!foundation)
	{
		foundation = std::make_shared<PhysXFoundation>();
		weakFoundation = foundation;
	}

	return foundation;
}

PhysXFoundation::PhysXFoundation()
{
	// PhysX_64.dll delay loads PhysXCommon_64.dll, which hides it from the step that copies dlls next to the executable
	// this call makes every application import it directly
	THROW_INTERNAL_ERROR_IF("PhysXCommon is not usable", !physx::PxGeometryQuery::isValid(physx::PxSphereGeometry(1.0f)));

	m_pFoundation = PxCreateFoundation(PX_PHYSICS_VERSION, m_allocator, m_errorCallback);

	THROW_INTERNAL_ERROR_IF("Failed to create PhysX foundation", m_pFoundation == nullptr);

	m_pPhysics = PxCreatePhysics(PX_PHYSICS_VERSION, *m_pFoundation, physx::PxTolerancesScale());

	if (m_pPhysics == nullptr)
	{
		const std::string errors = "Failed to create PhysX physics object\n" + m_errorCallback.TakeErrors();

		Release();

		THROW_INTERNAL_ERROR(errors.c_str());
	}
}

PhysXFoundation::~PhysXFoundation()
{
	Release();
}

physx::PxPhysics& PhysXFoundation::GetPhysics()
{
	return *m_pPhysics;
}

void PhysXFoundation::ThrowIfErrorsReported()
{
	const std::string errors = m_errorCallback.TakeErrors();

	THROW_INTERNAL_ERROR_IF(errors.c_str(), !errors.empty());
}

std::string PhysXFoundation::TakeErrors()
{
	return m_errorCallback.TakeErrors();
}

void PhysXFoundation::Release()
{
	if (m_pPhysics != nullptr)
		m_pPhysics->release();

	if (m_pFoundation != nullptr)
		m_pFoundation->release();

	m_pPhysics = nullptr;
	m_pFoundation = nullptr;
}
