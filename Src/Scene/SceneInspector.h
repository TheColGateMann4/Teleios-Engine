#pragma once
#include "Ecs/Entity.h"

#include <cstdint>
#include <unordered_set>
#include <vector>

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
	// one line of the hierarchy, which is a flat list of the roots and the children of expanded entities
	struct HierarchyRow
	{
		Entity entity;
		unsigned int depth = 0;
	};

private:
	void DrawHierarchy(Scene& scene);
	void RebuildRows(Scene& scene);
	void AppendRows(Scene& scene, Entity entity, unsigned int depth);
	void DrawTransformProperties(Scene& scene, Entity entity);
	void DrawPhysicsProperties(Scene& scene, Entity entity);
	void DrawAudioProperties(Scene& scene, Entity entity);
	void DrawAnimationProperties(Scene& scene, Entity entity);
	void DrawAdditionalProperties(Graphics& graphics, Scene& scene, Entity entity);
	void DrawConstantBuffers(Graphics& graphics, Scene& scene, Entity entity);

private:
	Entity m_selected;

	// rows are cached, so only the visible ones cost time while the hierarchy doesn't change
	std::vector<HierarchyRow> m_rows;
	std::unordered_set<Entity> m_expanded;
	std::uint64_t m_rowsRevision = 0;
	bool m_rowsOutdated = true;
};
