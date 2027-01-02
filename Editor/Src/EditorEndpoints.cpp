#include "EditorEndpoints.h"

#include "EditorInspection.h"

#include "Scene/Scene.h"
#include "Scene/Components/EndpointComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/PhysicsComponent.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

std::vector<EditorEndpoint> EditorEndpoints::Collect(const EditorDocument& document)
{
	const Scene& scene = document.GetScene();
	const Registry& registry = scene.GetRegistry();

	std::vector<EditorEndpoint> result;
	std::map<std::string, std::set<std::uint64_t>> names;

	registry.ForEach<EndpointComponent>([&](Entity entity, const EndpointComponent& component)
		{
			if (!document.IsListed(entity))
				return;

			const std::uint64_t id = registry.Get<IdComponent>(entity).id;
			const PhysicsComponent* body = registry.TryGet<PhysicsComponent>(entity);
			const bool isTrigger = body != nullptr && body->description.isTrigger;

			for (const EntityEndpoint& endpoint : component.endpoints)
			{
				EditorEndpoint& added = result.emplace_back();
				added.id = id;
				added.entity = scene.GetDisplayName(entity);
				added.kind = endpoint.kind;
				added.name = endpoint.name;
				added.isEnabled = endpoint.isEnabled;

				if (endpoint.name.empty())
					added.warnings.push_back("It has no name, which is ignored");
				else
					names[endpoint.name].insert(id);

				const bool isOfTrigger = endpoint.kind == EndpointKind::TriggerEnter || endpoint.kind == EndpointKind::TriggerExit;
				const bool isOfContact = endpoint.kind == EndpointKind::ContactBegin || endpoint.kind == EndpointKind::ContactEnd;

				if (isOfTrigger && !isTrigger)
					added.warnings.push_back("The entity has no trigger body: a PhysicsBody with isTrigger");

				if (isOfContact && isTrigger)
					added.warnings.push_back("A trigger body has no contacts, use a trigger kind");
				else if (isOfContact && body == nullptr)
					added.warnings.push_back("The entity has no PhysicsBody which could touch anything");
			}
		});

	for (EditorEndpoint& endpoint : result)
		if (const auto found = names.find(endpoint.name); found != names.end())
			endpoint.entitiesWithName = found->second.size();

	std::ranges::stable_sort(result, [](const EditorEndpoint& first, const EditorEndpoint& second)
		{
			return std::tie(first.name, first.id) < std::tie(second.name, second.id);
		});

	return result;
}

const char* EditorEndpoints::GetKindName(EndpointKind kind)
{
	switch (kind)
	{
		case EndpointKind::TriggerEnter: return "TriggerEnter";
		case EndpointKind::TriggerExit: return "TriggerExit";
		case EndpointKind::ContactBegin: return "ContactBegin";
		case EndpointKind::ContactEnd: return "ContactEnd";
		case EndpointKind::Custom: return "Custom";
		case EndpointKind::UiClick:
		case EndpointKind::UiChange:
		case EndpointKind::UiSubmit:
			break;
	}

	return "UI";
}

bool EditorEndpoints::Matches(const EditorEndpoint& endpoint, std::string_view search)
{
	return search.empty() || ContainsText(endpoint.name, search) || ContainsText(endpoint.entity, search)
		|| ContainsText(GetKindName(endpoint.kind), search);
}
