#include "EditorTree.h"

#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"

#include <algorithm>

namespace
{
	std::string ToLower(std::string text)
	{
		for (char& character : text)
			if (character >= 'A' && character <= 'Z')
				character += 'a' - 'A';

		return text;
	}
}

void EditorTree::SetOpen(std::uint64_t id, bool isOpen)
{
	const bool changed = isOpen ? m_open.insert(id).second : m_open.erase(id) != 0;
	m_isOutdated |= changed;
}

bool EditorTree::IsOpen(std::uint64_t id) const
{
	return m_open.contains(id);
}

void EditorTree::SetSearch(std::string text)
{
	if (text == m_search)
		return;

	m_search = std::move(text);
	m_isOutdated = true;
}

const std::string& EditorTree::GetSearch() const
{
	return m_search;
}

void EditorTree::Reveal(const Scene& scene, Entity entity)
{
	const Registry& registry = scene.GetRegistry();

	for (Entity parent = registry.Get<HierarchyComponent>(entity).parent; !parent.IsNull(); parent = registry.Get<HierarchyComponent>(parent).parent)
		SetOpen(registry.Get<IdComponent>(parent).id, true);
}

const std::vector<EditorTree::Row>& EditorTree::Update(EditorDocument& document)
{
	const std::uint64_t hierarchyRevision = document.GetScene().GetHierarchyRevision();

	if (m_isOutdated || hierarchyRevision != m_hierarchyRevision || document.GetTreeRevision() != m_treeRevision)
	{
		m_rows.clear();

		if (m_search.empty())
			Build(document);
		else
			BuildSearch(document);

		m_isOutdated = false;
		m_hierarchyRevision = hierarchyRevision;
		m_treeRevision = document.GetTreeRevision();
		m_buildCount++;
	}

	return m_rows;
}

std::uint64_t EditorTree::GetBuildCount() const
{
	return m_buildCount;
}

void EditorTree::Build(EditorDocument& document)
{
	const Registry& registry = document.GetScene().GetRegistry();

	std::vector<std::pair<Entity, unsigned int>> open; // entity and depth, the next one at the back

	const std::vector<Entity>& roots = document.GetScene().GetRootEntities();

	for (auto root = roots.rbegin(); root != roots.rend(); ++root)
		open.emplace_back(*root, 0);

	while (!open.empty())
	{
		const auto [entity, depth] = open.back();
		open.pop_back();

		if (!document.IsListed(entity))
			continue;

		const std::vector<Entity>& children = registry.Get<HierarchyComponent>(entity).children;

		Row row;
		row.entity = entity;
		row.id = registry.Get<IdComponent>(entity).id;
		row.depth = depth;
		row.hasChildren = std::ranges::any_of(children, [&](Entity child) { return document.IsListed(child); });
		row.isOpen = m_open.contains(row.id);
		m_rows.push_back(row);

		if (row.isOpen)
			for (auto child = children.rbegin(); child != children.rend(); ++child)
				open.emplace_back(*child, depth + 1);
	}
}

void EditorTree::BuildSearch(EditorDocument& document)
{
	Scene& scene = document.GetScene();
	const Registry& registry = scene.GetRegistry();
	const std::string search = ToLower(m_search);

	std::unordered_set<Entity> matches;
	std::unordered_set<Entity> shown;

	registry.ForEach<IdComponent>([&](Entity entity, const IdComponent&)
		{
			if (!document.IsListed(entity) || ToLower(scene.GetDisplayName(entity)).find(search) == std::string::npos)
				return;

			matches.insert(entity);

			for (Entity current = entity; !current.IsNull() && shown.insert(current).second; current = registry.Get<HierarchyComponent>(current).parent)
			{}
		});

	std::vector<std::pair<Entity, unsigned int>> open;

	const std::vector<Entity>& roots = scene.GetRootEntities();

	for (auto root = roots.rbegin(); root != roots.rend(); ++root)
		open.emplace_back(*root, 0);

	while (!open.empty())
	{
		const auto [entity, depth] = open.back();
		open.pop_back();

		if (!shown.contains(entity))
			continue;

		const std::vector<Entity>& children = registry.Get<HierarchyComponent>(entity).children;

		Row row;
		row.entity = entity;
		row.id = registry.Get<IdComponent>(entity).id;
		row.depth = depth;
		row.hasChildren = std::ranges::any_of(children, [&](Entity child) { return shown.contains(child); });
		row.isOpen = true;
		row.isMatch = matches.contains(entity);
		m_rows.push_back(row);

		for (auto child = children.rbegin(); child != children.rend(); ++child)
			open.emplace_back(*child, depth + 1);
	}
}
