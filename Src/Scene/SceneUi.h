#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Ui/UiElement.h"

#include <map>
#include <string>

class Scene;
class UiSystem;

// the UI documents of a scene (UiDocumentComponent): loads them, shows them and closes them when their entity or
// component is gone. Application has one and calls it, a game only asks for its documents. Main thread only
class SceneUi
{
public:
	// both have to outlive it
	SceneUi(Scene& scene, UiSystem& ui);
	SceneUi(const SceneUi&) = delete;
	SceneUi& operator=(const SceneUi&) = delete;

public:
	// the document of the entity, which is loaded now if it wasn't yet: create its data models before. Invalid for an
	// entity without one, for a file which can't be loaded and after the game closed it
	UiDocument GetDocument(Entity entity);

	// loads those which are new, applies changes of the components and closes those whose entity is gone
	void Update();
	// only closes, for entities which were destroyed since Update
	void CloseGone();

private:
	struct Loaded
	{
		Entity entity;
		UiDocument document; // invalid if it could not be loaded, which is not tried again
		std::string path;
		// what was applied of the component, what the game does to the document stays otherwise
		bool isShown = false;
		bool isModal = false;
		std::int32_t order = 0;
	};

private:
	Loaded& Load(Entity entity);
	void Apply(Loaded& loaded);

private:
	Scene& m_scene;
	UiSystem& m_ui;
	std::map<std::uint32_t, Loaded> m_documents; // by the handle of the entity
};
