#pragma once
#include "EditorDocument.h"
#include "Scene/MaterialAccess.h"

// what the editor does with materials, without ImGui. Each function is one step of undo and reports what it couldn't do
// as issues of the document
namespace EditorMaterials
{
	// a plain one, or a copy. Returns the name of the new one, empty if there is none
	std::string Add(EditorDocument& document);
	std::string Duplicate(EditorDocument& document, const std::string& name);

	// a copy of one of a model, which the scene saves and which the users have from then on
	std::string MakeOfScene(EditorDocument& document, const std::string& name);

	bool Rename(EditorDocument& document, const std::string& name, const std::string& newName);

	// a used one only goes with a replacement. Undo gives the users their material back
	bool Remove(EditorDocument& document, const std::string& name, const std::string& replacement = {});

	// changes with the same key which follow each other are one step, such as those of one drag
	bool Set(EditorDocument& document, const std::string& name, const std::string& path, const DynamicValue& value, std::uint64_t mergeKey = 0);

	// gives the material to one mesh of each entity which has that many, or to all meshes of the entities without 'mesh'
	bool Assign(EditorDocument& document, const std::vector<std::uint64_t>& ids, std::optional<size_t> mesh, const std::string& material);

	// a texture dropped on objects: sets the color map of a material which only this entity has, else makes a material
	// with it for the meshes
	bool ApplyTexture(EditorDocument& document, const std::vector<std::uint64_t>& ids, std::optional<size_t> mesh, const std::string& path);

	// the listed entities which have meshes with materials, of the entity and everything below it
	std::vector<std::uint64_t> GetDressed(const EditorDocument& document, Entity entity);

	// listed ids of the entities which use it
	std::vector<std::uint64_t> GetUserIds(const EditorDocument& document, const std::string& name);

	// materials which a mesh of the entity can have instead of 'current': skinned meshes only take skinned ones
	std::vector<std::string> GetChoices(const Scene& scene, const std::string& current);

	// "model / name" for those of models
	std::string GetLabel(const std::string& name);

	// what a person calls a field of MaterialAccess
	std::string GetFieldLabel(std::string_view path, std::string_view fieldName);

	bool IsTextureField(std::string_view path);

	// with which settings the map of a field has to be imported: color maps as they are, all others as data
	AssetSettings GetMapSettings(std::string_view path);
}
