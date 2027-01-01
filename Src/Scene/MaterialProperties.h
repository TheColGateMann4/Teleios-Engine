#pragma once
#include <DirectXMath.h>

#include <memory>
#include <string>
#include <vector>

class RenderTexture;

namespace MaterialProperties
{
	enum class MaterialWorkflow
	{
		none,
		metalnessRoughness,
		specularGlossiness
	};

	// a parameter of a surface shader which differs from its default
	struct SurfaceValue
	{
		std::string name;
		DirectX::XMFLOAT4 value = {};
	};

	struct SurfaceTexturePath
	{
		std::string name;
		std::string path;
	};

	// the surface shader of an application which the material uses, see SurfaceShader.h
	struct SurfaceSettings
	{
		std::string shader; // empty for the standard surface
		std::vector<SurfaceValue> parameters;
		std::vector<SurfaceTexturePath> textures;
	};

	struct MaterialProperties
	{
		// saved in a table of the scene file, the description of the properties leaves it out
		SurfaceSettings surface;

		bool hasAnyMap = false;

		bool hasAlbedoMap = false;
		bool hasNormalMap = false;
		bool hasSpecularMap = false;
		bool hasGlosinessMap = false;
		bool hasMetalnessMap = false;
		bool hasRoughnessMap = false;
		bool hasAmbientMap = false;

		MaterialWorkflow materialWorkflow = MaterialWorkflow::metalnessRoughness;

		std::string albedoMapPath;
		std::string normalMapPath;
		std::string specularMetalnessMapPath;
		std::string glosinessRoughnessMapPath;
		std::string ambientMapPath;

		// colors
		DirectX::XMFLOAT3 albedo = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 ambient = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 specularColor = { 1.0f, 1.0f, 1.0f };
		DirectX::XMFLOAT3 reflective = { 0.03f, 0.03f, 0.03f };

		// texture specific settings
		bool specularOneChannelOnly = false;
		bool ignoreDiffseAlpha = false;
		bool twoSided = false;
		bool isTransparent = false;
		bool roughnessMetalnessInOneTexture = false;

		// takes the place of the albedo map
		std::shared_ptr<RenderTexture> renderTexture;
		bool isUnlit = false; // shows the albedo as it is, without light and shadows
		bool isTextureMirrored = false; // the albedo is sampled with a flipped u

		// specular/golsiness values
		float specular = 0.1f;
		float glosiness = 1.0f;
		float metalness = 0.0f;
		float roughness = 0.5f;
		float opacity = 1.0f;
	};
};
