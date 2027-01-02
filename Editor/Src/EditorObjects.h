#pragma once
#include "EditorDocument.h"
#include "Scene/Prefab.h"

// putting objects into the scene, copies of them and groups. Each function is one step of undo. It draws nothing
namespace EditorObjects
{
	// those of the entities which have no other one of them above
	std::vector<Entity> GetRoots(const Scene& scene, std::span<const Entity> entities);

	// an entry of SceneObjects, at a point of what is there: what has no mesh hangs above it, as far as its kind wants.
	// Selected afterwards. 'asset' is the source of a model or prefab
	bool Create(EditorDocument& document, std::string_view name, DirectX::XMFLOAT3 point, std::string asset = {});

	// how far above the point an entry is made
	float GetHeight(std::string_view name);

	// moves what was just made so that its meshes stand on the height, once the scene has their boxes. It belongs to the
	// step which made them. False while a mesh is not there yet, true without meshes
	bool Settle(EditorDocument& document, std::span<const std::uint64_t> ids, float height);

	// copies of the selected ones beside them, which are selected then
	bool Duplicate(EditorDocument& document);

	// a new empty entity in the middle of the selected ones, which become its children
	bool Group(EditorDocument& document);
}

// what was copied. It stays when another scene is opened
class EditorClipboard
{
public:
	// the selected ones, false without any. What can't be copied is reported
	bool Copy(EditorDocument& document);

	// as new entities: into the same scene beside the originals, into another one as roots at the same place in the world
	bool Paste(EditorDocument& document);

	bool IsEmpty() const;
	void Clear();

private:
	struct Root
	{
		std::shared_ptr<Prefab> prefab;
		DirectX::XMFLOAT3 position = {};
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
		std::optional<std::uint64_t> parent;
	};

private:
	std::optional<SceneFragment> m_fragment; // for the scene which it came from
	std::uint64_t m_loadCount = 0;
	std::vector<Root> m_roots; // for other scenes
};
