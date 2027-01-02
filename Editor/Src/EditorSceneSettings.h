#pragma once
#include "EditorDocument.h"
#include "Scene/PostProcessSettings.h"
#include "Scene/SceneEnvironment.h"

// what a scene file saves with its settings, changed by the names of their type descriptions. It draws nothing

struct EditorSceneSettings
{
	SceneEnvironment environment;
	PostProcessSettings postProcess;
	float timeScale = 1.0f;
};

struct EditorSettingsField
{
	std::string path; // such as "environment.fog.density"
	std::string name; // "density"
	unsigned int depth = 0;
	DynamicValue value; // a struct has no value, its parts follow it one level deeper
	std::optional<double> minimum;
	std::optional<double> maximum;
	std::vector<std::string> enumValues;
	bool isColor = false;
};

namespace EditorSettingsAccess
{
	EditorSceneSettings Get(Scene& scene);
	void Apply(Scene& scene, const EditorSceneSettings& settings);

	// in the order of a tree
	std::vector<EditorSettingsField> GetFields(const EditorSceneSettings& settings);

	// numbers are kept inside of the limits of the field. False if there is no such field, or if the value is of
	// another kind or not finite
	bool Set(EditorSceneSettings& settings, std::string_view path, const DynamicValue& value);

	// one step of undo, false if nothing changed. Those with the same key, which is not 0, are one step together
	bool Change(EditorDocument& document, std::string_view path, const DynamicValue& value, std::uint64_t mergeKey = 0);
}
