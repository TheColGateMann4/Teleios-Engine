#pragma once
#include "EditorDocument.h"
#include "System/EventHub.h"

// every endpoint of the scene as the panel of them lists it, with what is wrong with it. It draws nothing

struct EditorEndpoint
{
	std::uint64_t id = 0; // of the entity
	std::string entity; // its name
	EndpointKind kind = EndpointKind::TriggerEnter;
	std::string name;
	bool isEnabled = true;
	std::string document; // the UI document which names it, empty for one of the component Endpoints
	size_t entitiesWithName = 0; // which have an endpoint of that name, 0 for an empty one
	std::vector<std::string> warnings; // why the game would never hear it
};

namespace EditorEndpoints
{
	// sorted by name, then by the entity
	std::vector<EditorEndpoint> Collect(const EditorDocument& document);

	const char* GetKindName(EndpointKind kind);

	// whether the name, the entity or the kind contains the text
	bool Matches(const EditorEndpoint& endpoint, std::string_view search);
}
