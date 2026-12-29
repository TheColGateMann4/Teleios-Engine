#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Imgui/ImguiLayer.h"

#include "Material.h"
#include "Graphics/Bindables/ConstantBuffer.h"

class Input;
class Graphics;
class SceneObject;
class CameraBase;
class Camera;
class PointLight;
class Model;

class Scene
{
public:
	void AddSceneObjectFromFile(Graphics& graphics, const char* path, float scale = 1.0f);

	void AddSceneObject(std::shared_ptr<SceneObject> sceneObject);

	void AddMaterial(std::string name, std::shared_ptr<Material> material);

public:
	// starts initialization state in pipeline, allows copying GPU resources and performing GPU operations
	void BeginInitialization(Graphics& graphics);

	// ends initialization state in pipeline
	void FinishInitialization(Graphics& graphics);

private:
	void InitializeCameraBuffer(Graphics& graphics, Pipeline& pipeline);

	void InitializeLightBuffer(Graphics& graphics, Pipeline& pipeline);

	void InitializeTransformBuffer(Graphics& graphics, Pipeline& pipeline);

	void InitializeMaterials(Graphics& graphics, Pipeline& pipeline);

	void ResizeTransformBufferIfNeeded(Graphics& graphics);

	void UpdateTransformBuffer(Graphics& graphics);

	void AssignJobs(Graphics& graphics);

	void ResolveStaticBindables(Graphics& graphics);

	void InitializeSceneObjects(Graphics& graphics);

	// resources that need to be initialized using compute shaders, eg. mip maps for textures
	void UpdateGraphicResources(Graphics& graphics);

public: // physics
	void StorePhysicsPoses();

	// writes poses of bodies into transforms of their objects, alpha interpolates between the last two steps
	void ApplyPhysicsPoses(float alpha);

public:
	// true when an object which can cast a shadow moved or was added during last update
	bool HaveShadowCastersChanged() const;

	void DrawObjectInspector(Graphics& graphics);

	void Update(Graphics& graphics, const Input& input, bool isCursorLocked);

	void UpdateVisibility();

	bool IsVisible(unsigned int cameraIndex, unsigned int sceneIndex);

private:
	void UpdateBuffersIfNeeded(Graphics& graphics);

	void InitializeNewObjects(Graphics& graphics);

public:
	std::vector<std::shared_ptr<SceneObject>>& GetObjects();

	const std::vector<PointLight*>& GetPointLights();

	Camera* GetCurrentCamera() const;

	void SetActiveCamera(Camera* camera);

	std::shared_ptr<Material> GetMaterial(const std::string& name);

private:
	void SetValidCameraAfterInitization(Graphics& graphics);

	unsigned int GetOriginalNameIndex(std::string name);

	void UpdateObjectMatrices(Graphics& graphics);

	void m_SetActiveCamera(Camera* camera);

	void AddCamera(SceneObject* pSceneObject);

	void AddPointLight(SceneObject* pSceneObject);

private:
	using NameBucket = std::vector<SceneObject*>;
	std::unordered_map<std::string, NameBucket> m_nameRegistry;
	std::vector<std::shared_ptr<SceneObject>> m_sceneObjects = {};

	SceneObject* m_objectSelectedInHierarchy = nullptr;

	std::vector<CameraBase*> m_cameras;
	Camera* m_activeCamera = nullptr;
	unsigned int m_cameraBufferSize = 0;

	std::unordered_map<unsigned int, std::vector<bool>> m_visibilityData; // mapping: cameraID -> vector of bools, bool for each SceneObject

	std::vector<PointLight*> m_pointlights;
	std::shared_ptr<CachedConstantBuffer> m_lightBuffer;
	std::shared_ptr<CachedConstantBuffer> m_cameraBuffer;
	std::shared_ptr<Buffer> m_transformBuffer;
	bool m_shadowCastersChanged = false;

	std::unordered_map<std::string, std::shared_ptr<Material>> m_materials;
};