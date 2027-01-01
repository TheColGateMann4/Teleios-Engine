#pragma once
#include <physx/PxPhysicsAPI.h>

// internal to the PhysX backend
// PhysX knows the neighbours of the triangles inside of one height field, but not that another one continues it.
// Spheres and capsules which slide from one onto the next would be pushed back by the edge between them,
// so contacts on the border of a height field get the normal of its surface there
class PhysXHeightFieldContacts : public physx::PxContactModifyCallback
{
public:
	virtual void onContactModify(physx::PxContactModifyPair* const pairs, physx::PxU32 count) override;
};
