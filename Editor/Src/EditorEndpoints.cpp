#include "EditorEndpoints.h"

#include "EditorInspection.h"

#include "Scene/Scene.h"
#include "Scene/Components/EndpointComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/UiDocumentComponent.h"
#include "Scene/SceneEndpoints.h"
#include "Ui/UiSource.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <tuple>

namespace
{
	// those of the UI document of an entity, read from its file as it is saved
	void CollectDocument(std::uint64_t id, const std::string& entity, const std::string& document,
		std::vector<EditorEndpoint>& result, std::map<std::string, std::set<std::uint64_t>>& names)
	{
		if (document.empty())
			return;

		const std::string file = SceneEndpoints::FindDocument(document);
		std::ifstream stream;

		if (!file.empty())
			stream.open(std::filesystem::path(reinterpret_cast<const char8_t*>(file.c_str())), std::ios::binary);

		if (!stream.is_open())
		{
			EditorEndpoint& added = result.emplace_back();
			added.id = id;
			added.entity = entity;
			added.kind = EndpointKind::UiShow;
			added.document = document;
			added.warnings.push_back("The UI document " + document + " is not found");

			return;
		}

		const UiSource source{ std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()) };
		const std::vector<std::string> warnings = source.GetEndpointWarnings();

		for (const UiSourceEndpoint& endpoint : source.GetEndpoints())
		{
			EditorEndpoint& added = result.emplace_back();
			added.id = id;
			added.entity = entity;
			added.kind = endpoint.kind;
			added.name = endpoint.name;
			added.document = document;
			names[endpoint.name].insert(id);

			// warnings of the source begin with the path of their element
			const std::string path = source.GetPath(endpoint.element) + ":";

			for (const std::string& warning : warnings)
				if (warning.starts_with(path))
					added.warnings.push_back(warning);
		}
	}
}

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

	registry.ForEach<UiDocumentComponent>([&](Entity entity, const UiDocumentComponent& component)
		{
			if (document.IsListed(entity))
				CollectDocument(registry.Get<IdComponent>(entity).id, scene.GetDisplayName(entity), component.document, result, names);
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
		case EndpointKind::UiClick: return "UI click";
		case EndpointKind::UiChange: return "UI change";
		case EndpointKind::UiSubmit: return "UI submit";
		case EndpointKind::UiHoverStart: return "UI hover";
		case EndpointKind::UiHoverEnd: return "UI leave";
		case EndpointKind::UiFocus: return "UI focus";
		case EndpointKind::UiBlur: return "UI blur";
		case EndpointKind::UiShow: return "UI show";
		case EndpointKind::UiHide: return "UI hide";
	}

	return "UI";
}

bool EditorEndpoints::Matches(const EditorEndpoint& endpoint, std::string_view search)
{
	return search.empty() || ContainsText(endpoint.name, search) || ContainsText(endpoint.entity, search)
		|| ContainsText(GetKindName(endpoint.kind), search);
}
