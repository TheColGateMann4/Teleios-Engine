#pragma once
#include "Includes/CppIncludes.h"
#include "Mesh.h"
#include "ObjectTransform.h"
#include "Physics/PhysicsTypes.h"

class Graphics;
class Pipeline;
class Scene;
class Camera;
class Renderer;
class PhysicsWorld;
class PhysicsComponent;

enum class SceneObjectType
{
	unknown,
	camera,
	pointlight,
};

class SceneObject
{
public:
	SceneObject(SceneObject* pParent = nullptr);

public:
	virtual ~SceneObject();

public:
	void InternalInitialize(Graphics& graphics, Pipeline& pipeline);

	void SubmitJobs(Renderer& renderer);

	void InternalUpdate(Graphics& graphics, Pipeline& pipeline);

	void InternalAddStaticResources(Pipeline& pipeline);

	void UpdateParentMatrix(DirectX::XMMATRIX parentMatrix = DirectX::XMMatrixIdentity());

	void UpdateLocalTransformIfNeeded();

protected:
	void UpdateBoundingBox();

	virtual void Initialize(Graphics& graphics, Pipeline& pipeline);

	virtual void Draw(Graphics& graphics, Pipeline& pipeline) const;

	virtual void Update(Graphics& graphics, Pipeline& pipeline);

	virtual void AddStaticResources(Pipeline& pipeline);

public:
	void DrawHierarchy(SceneObject** selectedObject);

	virtual void DrawTransformPropeties(Scene& scene);

	virtual void DrawAdditionalPropeties(Graphics& graphics, Pipeline& pipeline);

	void DrawConstantBuffers(Graphics& graphics);

	bool isChild() const;

	void MakeChild();

	void HideInHierarchy();

	bool IsVisibleInHierarchy();

public: // physics
	// position, rotation and user data of the description are taken from this object. Transform scale does not affect the collider
	PhysicsComponent& AddPhysicsComponent(PhysicsWorld& world, PhysicsBodyDescription description);

	PhysicsComponent* GetPhysicsComponent() const;

private:
	bool hasVisibleChildren();

protected:
	void AddMesh(Mesh& mesh);

	void AddChild(SceneObject* object);

public:
	ObjectTransform* GetTransform();

	const BoundingBox& GetBoundingBox() const;

	void SetSceneIndex(unsigned int sceneIndex);
	unsigned int GetSceneIndex();

	std::string GetName() const;
	void SetName(std::string newName);

	std::string GetDecoratedName() const;
	std::string GetOriginalName() const;

	unsigned int GetNameIndex() const;
	void SetNameIndex(unsigned int nameIndex);

	void UpdateOriginalName();

	virtual void UpdateDecoratedName();

	virtual SceneObjectType GetSceneObjectType();

protected:
	ObjectTransform m_transform;
	BoundingBox m_boundingBox;
	std::vector<Mesh> m_meshes;
	std::vector<SceneObject*> m_children;
	std::unique_ptr<PhysicsComponent> m_physicsComponent;
	std::string m_name = "unnamed";
	std::string m_originalName = "unnamed";
	std::string m_decoratedName = "unnamed";
	unsigned int m_nameIndex = 0;
	bool m_isChild;
	bool m_hideInHierarchy = false;
	bool m_selected = false;
	bool m_initialized = false;

	unsigned int m_sceneIndex = 0;
	std::shared_ptr<RootSignatureConstants> m_sceneIndexConstant;
};