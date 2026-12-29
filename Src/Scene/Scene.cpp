#include "Scene.h"
#include "Graphics/Core/Graphics.h"
#include "System/Window.h"
#include "SceneObject.h"
#include "PhysicsComponent.h"
#include "Objects/Camera.h"
#include "Objects/PointLight.h"
#include "Objects/Model.h"
#include "Graphics/Core/OcclusionPrimitives.h"

#include "ModelImporter.h"

#include <imgui.h>

#include "Graphics/Core/Pix.h"

void Scene::AddSceneObjectFromFile(Graphics& graphics, const char* path, float scale)
{
	ModelImporter::AddSceneObjectFromFile(graphics, path, scale, *this);
}

void Scene::AddSceneObject(std::shared_ptr<SceneObject> sceneObject)
{
	SceneObjectType objectType = sceneObject->GetSceneObjectType();
	SceneObject* pSceneObject = sceneObject.get();

	if (objectType == SceneObjectType::camera)
		AddCamera(pSceneObject);
	else if (objectType == SceneObjectType::pointlight)
		AddPointLight(pSceneObject);

	m_sceneObjects.push_back(sceneObject);
	m_nameRegistry[sceneObject->GetName()].push_back(pSceneObject);

	unsigned int objectSceneID = m_sceneObjects.size() - 1;
	pSceneObject->SetSceneIndex(objectSceneID);

	sceneObject->SetNameIndex(GetOriginalNameIndex(sceneObject->GetName()));
}

void Scene::AddMaterial(std::string name, std::shared_ptr<Material> material)
{
	m_materials.try_emplace(std::move(name), std::move(material));
}

void Scene::BeginInitialization(Graphics& graphics)
{
	// for now we will use graphic command list for simplicity
	graphics.GetRenderer().GetPipeline().GetGraphicCommandList()->Open(graphics);

	START_CPU_EVENT(PIX_COLOR(255, 0, 0), "Initialization");
}

void Scene::FinishInitialization(Graphics& graphics)
{
	Renderer& renderer = graphics.GetRenderer();
	Pipeline& pipeline = renderer.GetPipeline();

	END_CPU_EVENT();

	START_CPU_EVENT(PIX_COLOR(255, 255, 0), "Finishing Initialization");

	SetValidCameraAfterInitization(graphics);

	InitializeLightBuffer(graphics, pipeline);

	InitializeCameraBuffer(graphics, pipeline);

	InitializeTransformBuffer(graphics, pipeline);

	graphics.FinishInitialization();

	InitializeMaterials(graphics, pipeline);

	ResolveStaticBindables(graphics);

	InitializeSceneObjects(graphics);

	AssignJobs(graphics);

	 
	renderer.InitializePasses(graphics, *this);

	renderer.GatherJobBindables();

	renderer.InitializeJobs(graphics);

	renderer.FinishInitialization(graphics);

	END_CPU_EVENT();

	graphics.WaitForGPU();
}

void Scene::InitializeCameraBuffer(Graphics& graphics, Pipeline& pipeline)
{
	DynamicConstantBuffer::ArrayDataInfo array = {};
	array.numElements = m_cameraBufferSize;
	array.layout.Add<DynamicConstantBuffer::ElementType::Matrix>("view");
	array.layout.Add<DynamicConstantBuffer::ElementType::Matrix>("projection");

	DynamicConstantBuffer::Layout layout;
	layout.AddArray("cameraBuffers", array);

	DynamicConstantBuffer::Data bufferData(layout);

	m_cameraBuffer = std::make_shared<CachedConstantBuffer>(graphics, bufferData, ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 1}}, true);

	pipeline.AddStaticResource("cameraBuffer", m_cameraBuffer);
}

void Scene::InitializeLightBuffer(Graphics& graphics, Pipeline& pipeline)
{
	DynamicConstantBuffer::ArrayDataInfo array = {};
	array.numElements = m_pointlights.size();
	array.layout.Add<DynamicConstantBuffer::ElementType::Float3>("lightPosition", DynamicConstantBuffer::ImguiColorData{ false });
	array.layout.Add<DynamicConstantBuffer::ElementType::Float3>("diffuseColor");
	array.layout.Add<DynamicConstantBuffer::ElementType::Float>("attenuationQuadratic", DynamicConstantBuffer::ImguiFloatData{ true, 0.001f, 1.8f, "%.3f" });
	array.layout.Add<DynamicConstantBuffer::ElementType::Float>("attenuationLinear", DynamicConstantBuffer::ImguiFloatData{ true, 0.0001f, 1.0f, "%.5f" });
	array.layout.Add<DynamicConstantBuffer::ElementType::Float>("attenuationConstant", DynamicConstantBuffer::ImguiFloatData{ true, 0.000001f, 1.0f, "%.6f" });
	array.layout.Add<DynamicConstantBuffer::ElementType::Float>("nearZ", DynamicConstantBuffer::ImguiFloatData{ false });
	array.layout.Add<DynamicConstantBuffer::ElementType::Float>("farZ", DynamicConstantBuffer::ImguiFloatData{ false });

	DynamicConstantBuffer::Layout layout;
	layout.AddArray("lightBuffers", array);

	DynamicConstantBuffer::Data bufferData(layout);

	m_lightBuffer = std::make_shared<CachedConstantBuffer>(graphics, bufferData, ResourceTargets{{ShaderVisibilityGraphic::PixelShader, 0}}, true);

	pipeline.AddStaticResource("lightBuffer", m_lightBuffer);
}

void Scene::InitializeTransformBuffer(Graphics& graphics, Pipeline& pipeline)
{
	unsigned int numElements = m_sceneObjects.size();

	DynamicConstantBuffer::ArrayDataInfo array = {};
	array.numElements = numElements;
	array.layout.Add<DynamicConstantBuffer::ElementType::Matrix>("transform");

	DynamicConstantBuffer::Layout layout;
	layout.AddArray("transforms", array);

	m_transformBuffer = std::make_shared<Buffer>(graphics, numElements, layout, ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 0}});

	pipeline.AddStaticResource("transformBuffer", m_transformBuffer);
}

void Scene::InitializeMaterials(Graphics& graphics, Pipeline& pipeline)
{
	for (const auto& [key, material] : m_materials)
		material->InitializeGraphicResources(graphics, pipeline);
}

void Scene::ResizeTransformBufferIfNeeded(Graphics& graphics)
{
	size_t sceneObjectNum = m_sceneObjects.size();
	static size_t prevSceneObjectNum = sceneObjectNum;

	if (prevSceneObjectNum < sceneObjectNum)
	{
		prevSceneObjectNum = sceneObjectNum;

		m_transformBuffer->Resize(graphics, sceneObjectNum * sizeof(DirectX::XMMATRIX));
	}
}

void Scene::UpdateTransformBuffer(Graphics& graphics)
{
	static std::vector<DirectX::XMMATRIX> m_currentFrameMatrices(m_sceneObjects.size(), {});

	if (m_currentFrameMatrices.size() != m_sceneObjects.size())
		m_currentFrameMatrices.resize(m_sceneObjects.size());

	m_shadowCastersChanged = false;

	for (size_t i = 0; i < m_sceneObjects.size(); i++)
	{
		auto& sceneObject = m_sceneObjects.at(i);

		sceneObject->SetSceneIndex(i);

		const DirectX::XMMATRIX worldTransform = sceneObject->GetTransform()->GetWorldTransform();

		// cameras don't cast shadows. Entries of new objects are zeroed, so they count as changed
		if (sceneObject->GetSceneObjectType() != SceneObjectType::camera && !IsEqual(m_currentFrameMatrices.at(i), worldTransform))
			m_shadowCastersChanged = true;

		m_currentFrameMatrices.at(i) = worldTransform;
	}

	m_transformBuffer->Update(graphics, m_currentFrameMatrices.data(), m_currentFrameMatrices.size() * sizeof(m_currentFrameMatrices.front()));
}

void Scene::AssignJobs(Graphics& graphics)
{
	for (auto& sceneObject : m_sceneObjects)
		sceneObject->SubmitJobs(graphics.GetRenderer());

	graphics.GetRenderer().SubmitPassesJobs();

	graphics.GetRenderer().AssignNewJobsToPasses();
}

void Scene::ResolveStaticBindables(Graphics& graphics)
{
	Pipeline& pipeline = graphics.GetRenderer().GetPipeline();

	// adding static resources to scene first
	for (auto& sceneObject : m_sceneObjects)
		sceneObject->InternalAddStaticResources(pipeline);
}

void Scene::InitializeSceneObjects(Graphics& graphics)
{
	Pipeline& pipeline = graphics.GetRenderer().GetPipeline();

	// after we created descriptor heap we are making objects use this to make SRV's
	for (auto& sceneObject : m_sceneObjects)
		sceneObject->InternalInitialize(graphics, pipeline);
}

void Scene::UpdateGraphicResources(Graphics& graphics)
{
	graphics.GetGraphicsBufferAllocatorManager()->Update(graphics);

	graphics.GetDescriptorHeap().Update(graphics);
}

void Scene::StorePhysicsPoses()
{
	for (auto& sceneObject : m_sceneObjects)
		if (PhysicsComponent* pComponent = sceneObject->GetPhysicsComponent())
			pComponent->StorePreviousPose();
}

void Scene::ApplyPhysicsPoses(float alpha)
{
	for (auto& sceneObject : m_sceneObjects)
		if (PhysicsComponent* pComponent = sceneObject->GetPhysicsComponent())
			pComponent->ApplyToTransform(alpha);
}

bool Scene::HaveShadowCastersChanged() const
{
	return m_shadowCastersChanged;
}

void Scene::DrawObjectInspector(Graphics& graphics)
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	START_CPU_EVENT(PIX_COLOR(0, 0, 255), "Scene hierarchy");

	if(ImGui::Begin("Scene Inspector"))
	{
		if(ImGui::BeginTable("SceneInspectorTable", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			ImGui::TableNextColumn();
			ImGui::BeginChild("Hierarchy", ImVec2(0, 0), false);
			{
				for (auto& sceneObject : m_sceneObjects)
					if (!sceneObject->isChild())
						sceneObject->DrawHierarchy(&m_objectSelectedInHierarchy);
			}
			ImGui::EndChild();

			ImGui::TableNextColumn();
			ImGui::BeginChild("Inspector", ImVec2(0, 0), false);
			{
				if (m_objectSelectedInHierarchy != nullptr)
				{
					m_objectSelectedInHierarchy->DrawTransformPropeties(*this);

					if (const PhysicsComponent* pComponent = m_objectSelectedInHierarchy->GetPhysicsComponent())
					{
						const PhysicsBody& body = pComponent->GetBody();

						static constexpr const char* motionTypeNames[] = { "Static", "Kinematic", "Dynamic" };

						const DirectX::XMFLOAT3 velocity = body.GetLinearVelocity();
						const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);

						ImGui::NewLine();
						ImGui::Text("Physics body: %s", motionTypeNames[static_cast<int>(body.GetMotionType())]);
						ImGui::Text("Linear speed: %.2f m/s", speed);
						ImGui::Text("Layer: %u", body.GetLayer());
					}

					ImGui::NewLine();

					m_objectSelectedInHierarchy->DrawAdditionalPropeties(graphics, graphics.GetRenderer().GetPipeline());

					ImGui::NewLine();

					m_objectSelectedInHierarchy->DrawConstantBuffers(graphics);
				}
			}
			ImGui::EndChild();

			ImGui::EndTable();
		}
	}

	ImGui::End();

	END_CPU_EVENT();
}

void Scene::Update(Graphics& graphics, const Input& input, bool isCursorLocked)
{
	START_CPU_EVENT(PIX_COLOR(0, 0, 255), "Update");

	// updating importatnt data that other objects depend on
	{
		// camera position and rotation so all objects can update their matrices in the same frame
		for (auto& camera : m_cameras)
		{
			if (!camera->IsShadowCamera())
				static_cast<Camera*>(camera)->UpdateCamera(input, isCursorLocked);
			else 
				static_cast<ShadowCamera*>(camera)->UpdateCamera();
			
			camera->UpdateCameraBuffer();
		}

		// light position and data
		for (auto& pointlight : m_pointlights)
			pointlight->UpdateLight(graphics, *this);
	}

	for (auto& sceneObject : m_sceneObjects)
		sceneObject->InternalUpdate(graphics, graphics.GetRenderer().GetPipeline());

	for (const auto& [key, material] : m_materials)
		material->Update();

	ResizeTransformBufferIfNeeded(graphics);

	UpdateGraphicResources(graphics);

	UpdateBuffersIfNeeded(graphics);

	// Updating passes
	graphics.GetRenderer().UpdatePasses(graphics, *this);

	InitializeNewObjects(graphics);

	UpdateObjectMatrices(graphics);

	UpdateVisibility();

	END_CPU_EVENT();
}

void Scene::UpdateVisibility()
{
	auto HandleFrustum = [&](const auto& cameraFrustum, unsigned int cameraIndex)
		{
			auto& visibilityVector = m_visibilityData[cameraIndex];
			visibilityVector.resize(m_sceneObjects.size());

			for (auto& sceneObject : m_sceneObjects)
			{
				bool visible = cameraFrustum.HasInside(sceneObject->GetBoundingBox() + sceneObject->GetTransform()->GetWorldPosition());

				visibilityVector.at(sceneObject->GetSceneIndex()) = visible;
			}
		};

	for (auto& cameraBase : m_cameras)
	{
		if (cameraBase->IsShadowCamera())
		{
			ShadowCamera* shadowCamera = static_cast<ShadowCamera*>(cameraBase);

			for (int i = 0; i < 6; i++)
				HandleFrustum(shadowCamera->GetFrustum(i), shadowCamera->GetCameraIndex() + i);
		}
		else
		{
			Camera* camera = static_cast<Camera*>(cameraBase);

			if(camera->IsActive())
				HandleFrustum(camera->GetFrustum(), camera->GetCameraIndex());
		}
	}
}

bool Scene::IsVisible(unsigned int cameraIndex, unsigned int sceneIndex)
{
	auto found = m_visibilityData.find(cameraIndex);

	THROW_INTERNAL_ERROR_IF("Tried to use invalid camera index", found == m_visibilityData.end());

	const auto& visibilityVector = found->second;

	THROW_INTERNAL_ERROR_IF("Tried to use invalid scene object index", visibilityVector.size() < sceneIndex);

	return visibilityVector.at(sceneIndex);
}

void Scene::UpdateBuffersIfNeeded(Graphics& graphics)
{
	{	
		//bool lightBufferShouldUpdate = false;
		//for (const auto& light : m_pointlights)
		//	if (light->BufferChanged();)
		//		lightBufferShouldUpdate = true;
		//
		//if (lightBufferShouldUpdate)
			m_lightBuffer->Update(graphics);
	}

	{
		bool cameraBufferShouldUpdate = false;
		for (const auto& camera : m_cameras)
			if (camera->ViewChanged() || camera->PerspectiveChanged())
				cameraBufferShouldUpdate = true;

		if (cameraBufferShouldUpdate)
			m_cameraBuffer->Update(graphics);
	}
}

void Scene::InitializeNewObjects(Graphics& graphics)
{
	auto& renderer = graphics.GetRenderer();

	// updating new scene objects
	{
		size_t materialsNum = m_materials.size();
		static size_t prevMaterialsNum = materialsNum;

		if (materialsNum != prevMaterialsNum)
		{
			prevMaterialsNum = materialsNum;

			InitializeMaterials(graphics, renderer.GetPipeline());
		}
	}

	// updating new materials
	{
		size_t sceneObjectNum = m_sceneObjects.size();
		static size_t prevSceneObjectNum = sceneObjectNum;

		if (sceneObjectNum != prevSceneObjectNum)
		{
			prevSceneObjectNum = sceneObjectNum;

			InitializeSceneObjects(graphics);

			AssignJobs(graphics);

			renderer.AssignNewJobsToPasses();

			renderer.InitializeJobs(graphics);
		}

	}
}

std::vector<std::shared_ptr<SceneObject>>& Scene::GetObjects()
{
	return m_sceneObjects;
}

const std::vector<PointLight*>& Scene::GetPointLights()
{
	return m_pointlights;
}

Camera* Scene::GetCurrentCamera() const
{
	return m_activeCamera;
}

void Scene::SetActiveCamera(Camera* camera)
{
	m_SetActiveCamera(camera);
}

std::shared_ptr<Material> Scene::GetMaterial(const std::string& name)
{
	auto found = m_materials.find(name);
	
	THROW_INTERNAL_ERROR_IF("Failed to find material by name", found == m_materials.end());

	return found->second;
}

void Scene::SetValidCameraAfterInitization(Graphics& graphics)
{
	CameraBase* validCamera = nullptr;

	for (CameraBase* camera : m_cameras)
		if (!camera->IsShadowCamera())
		{
			validCamera = camera;
			break;
		}

	if (validCamera == nullptr)
	{
		std::shared_ptr<Camera> cameraobj = std::make_shared<Camera>(graphics);
		validCamera = cameraobj.get();

		AddSceneObject(std::move(cameraobj));
	}

	m_SetActiveCamera(static_cast<Camera*>(validCamera));
}

unsigned int Scene::GetOriginalNameIndex(std::string name)
{
	auto found = m_nameRegistry.find(name);

	// we assume that object that is trying to get its index previously was pushed to name registry
	THROW_INTERNAL_ERROR_IF("Failed to find name bucket of scene object", found == m_nameRegistry.end());

	return found->second.size() - 1; // substracting 1 because our object is already in the registry
}

void Scene::UpdateObjectMatrices(Graphics& graphics)
{
	// calculating transform matrix for each object that needs it
	for (auto& sceneObject : m_sceneObjects)
		sceneObject->UpdateLocalTransformIfNeeded();

	// passing calculated matrix down the object hierarchy
	for (auto& sceneObject : m_sceneObjects)
		if (!sceneObject->isChild())
			sceneObject->UpdateParentMatrix();

	UpdateTransformBuffer(graphics);
}

void Scene::m_SetActiveCamera(Camera* camera)
{
	THROW_INTERNAL_ERROR_IF("camera was null", camera == nullptr);

	if(m_activeCamera)
		m_activeCamera->SetActive(false);

	m_activeCamera = camera;
	m_activeCamera->SetActive(true);
}

void Scene::AddCamera(SceneObject* pSceneObject)
{
	Camera* pCamera = static_cast<Camera*>(pSceneObject);

	m_cameras.push_back(pCamera);
	m_cameras.back()->SetCameraBufferIndex(m_cameraBufferSize);

	m_cameraBufferSize += pCamera->IsShadowCamera() ? 6 : 1;
}

void Scene::AddPointLight(SceneObject* pSceneObject)
{
	PointLight* pLight = static_cast<PointLight*>(pSceneObject);

	m_pointlights.push_back(pLight);
	pLight->SetLightIndex(m_pointlights.size() - 1);

	AddCamera(pLight->GetShadowCamera());
}