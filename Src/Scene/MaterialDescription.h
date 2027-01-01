#pragma once
#include "Scene/MaterialProperties.h"
#include "Serialization/TypeDescription.h"

namespace MaterialProperties
{
	// the fields but the workflow, also for types which derive from the properties. Model files depend on names and order
	template<class T>
	void DescribeFields(TypeBuilder<T>& type)
	{
		type.Field("hasAnyMap", &MaterialProperties::hasAnyMap);
		type.Field("hasAlbedoMap", &MaterialProperties::hasAlbedoMap);
		type.Field("hasNormalMap", &MaterialProperties::hasNormalMap);
		type.Field("hasSpecularMap", &MaterialProperties::hasSpecularMap);
		type.Field("hasGlosinessMap", &MaterialProperties::hasGlosinessMap);
		type.Field("hasMetalnessMap", &MaterialProperties::hasMetalnessMap);
		type.Field("hasRoughnessMap", &MaterialProperties::hasRoughnessMap);
		type.Field("hasAmbientMap", &MaterialProperties::hasAmbientMap);

		type.Field("albedoMapPath", &MaterialProperties::albedoMapPath);
		type.Field("normalMapPath", &MaterialProperties::normalMapPath);
		type.Field("specularMetalnessMapPath", &MaterialProperties::specularMetalnessMapPath);
		type.Field("glosinessRoughnessMapPath", &MaterialProperties::glosinessRoughnessMapPath);
		type.Field("ambientMapPath", &MaterialProperties::ambientMapPath);

		type.Field("albedo", &MaterialProperties::albedo);
		type.Field("ambient", &MaterialProperties::ambient);
		type.Field("specularColor", &MaterialProperties::specularColor);
		type.Field("reflective", &MaterialProperties::reflective);

		type.Field("specularOneChannelOnly", &MaterialProperties::specularOneChannelOnly);
		type.Field("ignoreDiffseAlpha", &MaterialProperties::ignoreDiffseAlpha);
		type.Field("twoSided", &MaterialProperties::twoSided);
		type.Field("isTransparent", &MaterialProperties::isTransparent);
		type.Field("roughnessMetalnessInOneTexture", &MaterialProperties::roughnessMetalnessInOneTexture);
		type.Field("isUnlit", &MaterialProperties::isUnlit);
		type.Field("isTextureMirrored", &MaterialProperties::isTextureMirrored);

		type.Field("specular", &MaterialProperties::specular);
		type.Field("glosiness", &MaterialProperties::glosiness);
		type.Field("metalness", &MaterialProperties::metalness);
		type.Field("roughness", &MaterialProperties::roughness);
		type.Field("opacity", &MaterialProperties::opacity);
	}

	inline void Describe(EnumBuilder<MaterialWorkflow>& type)
	{
		type.SetName("MaterialWorkflow");
		type.Value("none", MaterialWorkflow::none);
		type.Value("metalnessRoughness", MaterialWorkflow::metalnessRoughness);
		type.Value("specularGlossiness", MaterialWorkflow::specularGlossiness);
	}

	// everything but the render texture, which only exists while running
	inline void Describe(TypeBuilder<MaterialProperties>& type)
	{
		type.SetName("Material");
		type.Field("materialWorkflow", &MaterialProperties::materialWorkflow);
		DescribeFields(type);
	}
}
