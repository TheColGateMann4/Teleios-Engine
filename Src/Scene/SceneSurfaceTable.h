#pragma once
#include "Scene/SceneTables.h"
#include "Scene/MaterialProperties.h"

struct MaterialData;

// the material of that name uses a surface shader. The material itself is with the other materials
struct SceneSurfaceMaterial
{
	std::string material;
	MaterialProperties::SurfaceSettings settings;
};

struct SurfaceMaterialTable
{
	using Type = SceneSurfaceMaterial;
	static constexpr const char* name = "surfaceMaterials";

	static void Write(SceneTableWriter& context, const SceneSurfaceMaterial& material);
	static std::shared_ptr<SceneSurfaceMaterial> Read(SceneTableReader& context);
};

// adds the saved surface shader to the data of a material, if it has one
void ApplySurfaceMaterial(const SceneTableContents& contents, const std::string& material, MaterialData& data);

// for a material of which the shader isn't registered: takes the standard surface and returns what to report
std::string RemoveMissingSurfaceShader(const std::string& material, MaterialData& data);
