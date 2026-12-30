#pragma once
#include "Ecs/Entity.h"

class Graphics;
class Scene;

// ImGui window with the hierarchy of entities and properties of the selected one
class SceneInspector
{
public:
	void Draw(Graphics& graphics, Scene& scene);

	// null or a destroyed entity when nothing is selected
	Entity GetSelected() const;

private:
	void DrawHierarchy(Scene& scene, Entity entity);
	void DrawTransformProperties(Scene& scene, Entity entity);
	void DrawPhysicsProperties(Scene& scene, Entity entity);
	void DrawAdditionalProperties(Graphics& graphics, Scene& scene, Entity entity);
	void DrawConstantBuffers(Graphics& graphics, Scene& scene, Entity entity);

private:
	Entity m_selected;
};
