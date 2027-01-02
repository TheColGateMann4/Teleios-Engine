#pragma once
#include "EditorDocument.h"

#include <unordered_set>

// the rows of the object tree. Made again only after the hierarchy, a name, what is open or the search changed
class EditorTree
{
public:
	struct Row
	{
		Entity entity;
		std::uint64_t id = 0;
		unsigned int depth = 0;
		bool hasChildren = false;
		bool isOpen = false;
		bool isMatch = true; // false for one which is only shown since something below it matches the search
	};

public:
	void SetOpen(std::uint64_t id, bool isOpen);
	bool IsOpen(std::uint64_t id) const;

	// names which contain the text are shown with what is above them, whatever is open. Case of ASCII letters doesn't matter
	void SetSearch(std::string text);
	const std::string& GetSearch() const;

	// opens everything above the entity, so that it has a row
	void Reveal(const Scene& scene, Entity entity);

	const std::vector<Row>& Update(EditorDocument& document);

	// how often the rows were made
	std::uint64_t GetBuildCount() const;

private:
	void Build(EditorDocument& document);
	void BuildSearch(EditorDocument& document);

private:
	std::vector<Row> m_rows;
	std::unordered_set<std::uint64_t> m_open;
	std::string m_search;
	bool m_isOutdated = true;
	std::uint64_t m_hierarchyRevision = 0;
	std::uint64_t m_treeRevision = 0;
	std::uint64_t m_buildCount = 0;
};
