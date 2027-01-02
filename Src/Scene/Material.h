#pragma once
#include "Includes/DirectXIncludes.h"
#include "Graphics/Bindables/Shader.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/Bindables/RasterizerState.h"
#include "Scene/MaterialProperties.h"
#include "Graphics/Bindables/TextureSettings.h"
#include "Graphics/Core/PreparedResources.h"

class Bindable;
class MaterialBindings;
class SurfaceShader;
class RenderGraphicsGeometryStep;

// what a material is created from, without anything of the GPU
struct MaterialData
{
	std::string filePath; // folder of the maps
	MaterialProperties::MaterialProperties properties;
	bool isSkinned = false;
};

// the textures and shaders a material is created from, in the order of its bindables
struct MaterialResources
{
	struct Texture
	{
		std::string path;
		TextureType type;
	};

	struct Shader
	{
		const wchar_t* name;
		ShaderType type;
		std::vector<ShaderMacro> macros;
	};

	// what meshes add to the shaders of a surface shader, for their other passes
	struct SurfaceMacros
	{
		std::vector<ShaderMacro> vertex; // of the material's own vertex shader
		std::vector<ShaderMacro> depthVertex;
		std::vector<ShaderMacro> depthPixel;
		std::vector<ShaderMacro> velocityVertex;
		std::vector<ShaderMacro> emissivePixel;
	};

	std::vector<Texture> textures;
	std::vector<Shader> shaders;
	std::optional<SurfaceMacros> surface;
};

class Material
{
public:
	// a skinned material only fits meshes whose vertices have bones, since the vertex shader belongs to the material
	// a view model material is lit in one pass, see GetViewModelVariant
	Material(Graphics& graphics, std::string filePath, MaterialProperties::MaterialProperties properties, bool isSkinned = false, bool isViewModel = false);

	// what the constructor creates for these values, needs no Graphics. A render texture isn't part of it
	static MaterialResources GetResources(const std::string& filePath, const MaterialProperties::MaterialProperties& properties, bool isSkinned = false, bool isViewModel = false);

	// prepares textures and shaders of a material in jobs, so that creating it later costs little.
	// The handle owns them until the material takes them. Only from the main thread
	static PreparedHandle Prepare(Graphics& graphics, JobSystem& jobs, const std::string& filePath, const MaterialProperties::MaterialProperties& properties, bool isSkinned = false, bool isViewModel = false, JobPriority priority = JobPriority::Background);

	// what the two below create from, for scenes without Graphics: register it with Scene::AddMaterialData
	static MaterialData DescribeColored(DirectX::XMFLOAT3 albedo, float roughness, float metalness, float opacity = 1.0f);
	static MaterialData DescribeTextured(const std::string& albedoPath, float roughness, float metalness);

	// metalness roughness materials for objects made in code. Register them with Scene::AddMaterial
	static std::shared_ptr<Material> CreateColored(Graphics& graphics, DirectX::XMFLOAT3 albedo, float roughness, float metalness, float opacity = 1.0f); // transparent below an opacity of 1
	static std::shared_ptr<Material> CreateTextured(Graphics& graphics, const std::string& albedoPath, float roughness, float metalness); // path relative to the root, like "Assets/Images/brickwall.jpg"

	// shows what a camera draws into the texture. Unlit for monitors and scopes, mirrored for mirrors
	static std::shared_ptr<Material> CreateFromRenderTexture(Graphics& graphics, std::shared_ptr<RenderTexture> renderTexture, float roughness, float metalness, bool unlit, bool mirrored = false);

public: // changes while running, see Scene::ReplaceMaterial
	// true if a material made of 'from' can become one of 'to' by new constants only: no other textures, shaders or
	// pipeline states. Needs no Graphics
	static bool IsChangeOfValues(const MaterialData& from, const MaterialData& to);

	// the colours, numbers and surface parameters, written at the next update of the scene
	void SetValues(const MaterialProperties::MaterialProperties& values);

public:	
	const MaterialProperties::MaterialProperties& GetProperties() const;
	const std::string& GetFilePath() const;
	bool IsSkinned() const;
	const MeshBindableContainer& GetBindableContainer() const;

	// blended with what is behind it, by TransparentPass
	bool IsTransparent() const;

	// this material as view models need it: lit in one pass and opaque, also if this one is transparent.
	// Created on first use, InitializeGraphicResources has to be called on it
	std::shared_ptr<Material> GetViewModelVariant(Graphics& graphics);

public: // surface shader
	// nullptr for the standard surface
	const SurfaceShader* GetSurfaceShader() const;

	// of a surface shader, throws for names it doesn't have. Seen from the next update of the scene on
	void SetParameter(std::string_view name, float value);
	void SetParameter(std::string_view name, DirectX::XMFLOAT2 value);
	void SetParameter(std::string_view name, DirectX::XMFLOAT3 value);
	void SetParameter(std::string_view name, DirectX::XMFLOAT4 value);
	// the value of a parameter, in as many components as it has
	DirectX::XMFLOAT4 GetParameter(std::string_view name) const;
	// path relative to the asset root
	void SetSurfaceTexture(std::string_view name, std::string path);

	// writes what changed, called by the scene. The time is that of the shaders
	void UpdateSurface(Graphics& graphics, float time);

	// grows when a written update had other values or textures
	std::uint64_t GetSurfaceRevision() const;

	// the constants, textures and shaders' macros of a surface shader, for the other passes of a mesh
	void AddSurfaceBindables(Graphics& graphics, RenderGraphicsGeometryStep& step) const;
	const MaterialResources::SurfaceMacros& GetSurfaceMacros() const;

	// the constants of the standard surface, which passes need to leave out what ShadeSurface leaves out
	std::shared_ptr<Bindable> GetPropertyConstants() const;

	void Bind(Graphics& graphics, CommandList* commandList);

	void Initialize(Graphics& graphics);

	void InitializeGraphicResources(Graphics& graphics, Pipeline& pipeline);

	void Update();

	D3D12_GPU_DESCRIPTOR_HANDLE GetDescriptorHeapGPUHandle(Graphics& graphics) const;

	ObjectRasterizerStateOptions GetRasterizerOptions() const;

	// created on first use, so texture descriptors have to be initialized. Null without textures
	std::shared_ptr<MaterialBindings> GetMaterialBindings();

private:
	void WritePropertyValues();
	void CreateSurface(Graphics& graphics);
	void WriteSurfaceValues(float time);
	void LoadSurfaceTextures(Graphics& graphics, Pipeline& pipeline);
	void SetParameterValue(std::string_view name, DirectX::XMFLOAT4 value);

private:
	MeshBindableContainer m_bindableContainer;
	std::shared_ptr<MaterialBindings> m_materialBindings;
	MaterialProperties::MaterialProperties m_properties = {};
	std::shared_ptr<Material> m_viewModelVariant;
	std::string m_filePath;
	bool m_isSkinned = false;

	ObjectRasterizerStateOptions m_rasterizerOptions = {};
	bool m_initialized = false;

	std::shared_ptr<CachedConstantBuffer> m_propertyConstants;
	bool m_valuesChanged = false;

	const SurfaceShader* m_surfaceShader = nullptr;
	MaterialResources::SurfaceMacros m_surfaceMacros;
	std::shared_ptr<CachedConstantBuffer> m_surfaceConstants;
	std::shared_ptr<Bindable> m_surfaceSampler;
	std::shared_ptr<Bindable> m_surfaceDescriptors;
	std::vector<std::shared_ptr<Texture>> m_surfaceTextures; // in the order of the description
	float m_surfaceTime = 0.0f;
	std::uint64_t m_surfaceRevision = 0;
	bool m_surfaceChanged = false;
	bool m_surfaceTexturesChanged = false;
	bool m_writePreviousSurface = false; // the last frame's values differ still
};