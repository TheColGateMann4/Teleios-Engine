#pragma once
#include "EditorEndpoints.h"

// the window with every endpoint of the scene
class EditorEndpointsPanel
{
public:
	static constexpr const char* name = "Endpoints";

public:
	// 'select' gets the id of the entity of a click
	void Draw(const EditorDocument& document, const std::function<void(std::uint64_t id)>& select);
	// reads the files again, such as after a UI document was saved
	void Refresh() { m_revision.reset(); }

private:
	std::vector<EditorEndpoint> m_endpoints; // made again after a change
	std::optional<std::uint64_t> m_revision;
	std::uint64_t m_loadCount = 0;
	std::string m_search;
};
