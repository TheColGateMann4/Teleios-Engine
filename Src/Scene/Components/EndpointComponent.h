#pragma once
#include "Serialization/TypeDescription.h"
#include "System/EventHub.h"

#include <string>
#include <vector>

// an endpoint of an entity. A game listens to the name, see SceneEndpoints.h
struct EntityEndpoint
{
	// TriggerEnter and TriggerExit of a trigger body, ContactBegin and ContactEnd of any body, Custom for game code
	EndpointKind kind = EndpointKind::TriggerEnter;
	std::string name; // empty ones are ignored
	bool isEnabled = true;
};

// a value which the events of the entity carry, such as item = "key". Read with EndpointEvent::GetString, GetInteger etc.
struct EndpointParameter
{
	std::string name;
	std::string value;
};

// saved as "Endpoints" in scene files
struct EndpointComponent
{
	std::vector<EntityEndpoint> endpoints;
	std::vector<EndpointParameter> values;
};

// of the kinds which an entity can have, the UI ones are refused
void Describe(EnumBuilder<EndpointKind>& type);
void Describe(TypeBuilder<EntityEndpoint>& type);
void Describe(TypeBuilder<EndpointParameter>& type);
void Describe(TypeBuilder<EndpointComponent>& type);
