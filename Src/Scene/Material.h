#pragma once
#include "Includes/DirectXIncludes.h"
#include "Graphics/Bindables/Shader.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/Bindables/RasterizerState.h"

class Bindable;
class MaterialBindings;
class RenderTexture;

namespace MaterialProperties
{
	enum class MaterialWorkflow
	{
		none,
		metalnessRoughness,
		specularGlossiness
	};

	struct MaterialProperties
	{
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

class Material
{
	friend class ModelImporter;

public:
	// a skinned material only fits meshes whose vertices have bones, since the vertex shader belongs to the material
	// a view model material is lit in one pass, see GetViewModelVariant
	Material(Graphics& graphics, std::string filePath, MaterialProperties::MaterialProperties properties, bool isSkinned = false, bool isViewModel = false);

	// metalness roughness materials for objects made in code. Register them with Scene::AddMaterial
	static std::shared_ptr<Material> CreateColored(Graphics& graphics, DirectX::XMFLOAT3 albedo, float roughness, float metalness, float opacity = 1.0f); // transparent below an opacity of 1
	static std::shared_ptr<Material> CreateTextured(Graphics& graphics, const std::string& albedoPath, float roughness, float metalness); // path relative to the root, like "Assets/Images/brickwall.jpg"

	// shows what a camera draws into the texture. Unlit for monitors and scopes, mirrored for mirrors
	static std::shared_ptr<Material> CreateFromRenderTexture(Graphics& graphics, std::shared_ptr<RenderTexture> renderTexture, float roughness, float metalness, bool unlit, bool mirrored = false);

public:	
	const MaterialProperties::MaterialProperties& GetProperties() const;
	const MeshBindableContainer& GetBindableContainer() const;

	// blended with what is behind it, by TransparentPass
	bool IsTransparent() const;

	// this material as view models need it: lit in one pass and opaque, also if this one is transparent.
	// Created on first use, InitializeGraphicResources has to be called on it
	std::shared_ptr<Material> GetViewModelVariant(Graphics& graphics);

	void Bind(Graphics& graphics, CommandList* commandList);

	void Initialize(Graphics& graphics);

	void InitializeGraphicResources(Graphics& graphics, Pipeline& pipeline);

	void Update();

	D3D12_GPU_DESCRIPTOR_HANDLE GetDescriptorHeapGPUHandle(Graphics& graphics) const;

	ObjectRasterizerStateOptions GetRasterizerOptions() const;

	// created on first use, so texture descriptors have to be initialized. Null without textures
	std::shared_ptr<MaterialBindings> GetMaterialBindings();

private:
	MeshBindableContainer m_bindableContainer;
	std::shared_ptr<MaterialBindings> m_materialBindings;
	MaterialProperties::MaterialProperties m_properties = {};
	std::shared_ptr<Material> m_viewModelVariant;
	std::string m_filePath;
	bool m_isSkinned = false;

	ObjectRasterizerStateOptions m_rasterizerOptions = {};
	bool m_initialized = false;
};