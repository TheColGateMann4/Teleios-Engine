#include "PhysXHeightFieldContacts.h"

#include <algorithm>

namespace
{
	// contacts this close to the border are on it, metres
	constexpr float borderWidth = 0.05f;

	// upper side of the triangle under a point, in the space of the height field
	physx::PxVec3 GetNormal(const physx::PxHeightFieldGeometry& geometry, float x, float z)
	{
		const physx::PxHeightField& field = *geometry.heightField;

		const float gridX = std::max(x / geometry.rowScale, 0.0f);
		const float gridZ = std::max(z / geometry.columnScale, 0.0f);
		const physx::PxU32 row = std::min(static_cast<physx::PxU32>(gridX), field.getNbRows() - 2);
		const physx::PxU32 column = std::min(static_cast<physx::PxU32>(gridZ), field.getNbColumns() - 2);

		const auto GetHeight = [&](physx::PxU32 sampleRow, physx::PxU32 sampleColumn)
			{
				return static_cast<float>(field.getSample(sampleRow, sampleColumn).height) * geometry.heightScale;
			};

		// the same triangles as in PhysXGeometry::GetHeightField
		const float low = GetHeight(row, column);
		const float high = GetHeight(row + 1, column + 1);
		float slopeX = 0.0f;
		float slopeZ = 0.0f;

		if (gridX - static_cast<float>(row) >= gridZ - static_cast<float>(column))
		{
			const float corner = GetHeight(row + 1, column);
			slopeX = corner - low;
			slopeZ = high - corner;
		}
		else
		{
			const float corner = GetHeight(row, column + 1);
			slopeX = high - corner;
			slopeZ = corner - low;
		}

		return physx::PxVec3(-slopeX / geometry.rowScale, 1.0f, -slopeZ / geometry.columnScale).getNormalized();
	}
}

void PhysXHeightFieldContacts::onContactModify(physx::PxContactModifyPair* const pairs, physx::PxU32 count)
{
	for (physx::PxU32 pairIndex = 0; pairIndex < count; pairIndex++)
	{
		physx::PxContactModifyPair& pair = pairs[pairIndex];

		for (int side = 0; side < 2; side++)
		{
			const physx::PxGeometry& shape = pair.shape[side]->getGeometry();

			if (shape.getType() != physx::PxGeometryType::eHEIGHTFIELD)
				continue;

			const physx::PxHeightFieldGeometry& geometry = static_cast<const physx::PxHeightFieldGeometry&>(shape);
			const physx::PxTransform& pose = pair.transform[side];

			const float lengthX = geometry.rowScale * static_cast<float>(geometry.heightField->getNbRows() - 1);
			const float lengthZ = geometry.columnScale * static_cast<float>(geometry.heightField->getNbColumns() - 1);

			for (physx::PxU32 i = 0; i < pair.contacts.size(); i++)
			{
				const physx::PxVec3 point = pose.transformInv(pair.contacts.getPoint(i));

				if (point.x > borderWidth && point.x < lengthX - borderWidth && point.z > borderWidth && point.z < lengthZ - borderWidth)
					continue;

				const physx::PxVec3 normal = pose.rotate(GetNormal(geometry, point.x, point.z));

				// contact normals point from the second shape to the first
				pair.contacts.setNormal(i, side == 1 ? normal : -normal);
			}
		}
	}
}
