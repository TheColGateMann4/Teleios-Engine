#pragma once
#include "Serialization/TypeDescription.h"

#include <string>

// a screen of the game interface (.rml) which belongs to a scene, saved as "UiDocument" in scene files.
// The applications load it and close it when the entity is gone, see SceneUi.h
struct UiDocumentComponent
{
	// as UiSystem::LoadDocument takes it. A path in the project, such as "Assets/Ui/menu.rml", is found by every
	// application without added folders, also by editors. Empty ones are ignored
	std::string document;
	bool isShown = true; // from the start, else the game shows it
	bool isModal = false; // of the showing at the start
	std::int32_t order = 0; // of documents in front of each other, higher is in front. 0 leaves it to the style sheet
};

void Describe(TypeBuilder<UiDocumentComponent>& type);
