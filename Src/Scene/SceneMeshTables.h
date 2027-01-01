#pragma once
#include "Scene/MeshGeometry.h"
#include "Scene/SceneTables.h"

// geometry which was made in code, once however many mesh sources use it
struct MeshGeometryTable
{
	using Type = MeshGeometry;
	static constexpr const char* name = "meshGeometries";

	static void Write(SceneTableWriter& context, const MeshGeometry& geometry);
	static std::shared_ptr<MeshGeometry> Read(SceneTableReader& context);
};
