#include "EndpointComponent.h"

void Describe(EnumBuilder<EndpointKind>& type)
{
	type.SetName("EndpointKind");
	type.Value("TriggerEnter", EndpointKind::TriggerEnter);
	type.Value("TriggerExit", EndpointKind::TriggerExit);
	type.Value("ContactBegin", EndpointKind::ContactBegin);
	type.Value("ContactEnd", EndpointKind::ContactEnd);
	type.Value("Custom", EndpointKind::Custom);
}

void Describe(TypeBuilder<EntityEndpoint>& type)
{
	type.SetName("Endpoint");
	type.Field("kind", &EntityEndpoint::kind);
	type.Field("name", &EntityEndpoint::name);
	type.Field("isEnabled", &EntityEndpoint::isEnabled);
}

void Describe(TypeBuilder<EndpointParameter>& type)
{
	type.SetName("EndpointParameter");
	type.Field("name", &EndpointParameter::name);
	type.Field("value", &EndpointParameter::value);
}

void Describe(TypeBuilder<EndpointComponent>& type)
{
	type.SetName("Endpoints");
	type.Field("endpoints", &EndpointComponent::endpoints);
	type.Field("values", &EndpointComponent::values);
}
