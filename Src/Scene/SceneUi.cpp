#include "SceneUi.h"

#include "Error/ErrorHandler.h"
#include "Scene/Scene.h"
#include "Scene/SceneEndpoints.h"
#include "Scene/Components/UiDocumentComponent.h"
#include "System/Log.h"
#include "Ui/UiSource.h"
#include "Ui/UiSystem.h"

#include <algorithm>
#include <format>
#include <fstream>

namespace
{
	// the library only leaves such a document without its data, so it is told clearly
	void CheckDataModels(const UiSystem& ui, const std::string& file, const std::string& path)
	{
		std::ifstream stream(std::filesystem::path(reinterpret_cast<const char8_t*>(file.c_str())), std::ios::binary);

		if (!stream)
			return;

		const UiSource source{ std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()) };

		for (size_t i = 0; i < source.GetElements().size(); i++)
			if (const UiSourceAttribute* model = source.FindAttribute(i, "data-model"); model != nullptr && !ui.HasDataModel(model->value))
				Log::Write(LogLevel::Warning, "ui", std::format("{} uses the data model \"{}\", which the game has not made. "
					"CreateDataModel has to be called before the first update after the scene was loaded", path, model->value));
	}
}

SceneUi::SceneUi(Scene& scene, UiSystem& ui)
	:
	m_scene(scene),
	m_ui(ui)
{

}

UiDocument SceneUi::GetDocument(Entity entity)
{
	const UiDocumentComponent* component = m_scene.IsAlive(entity) ? m_scene.GetRegistry().TryGet<UiDocumentComponent>(entity) : nullptr;

	if (component == nullptr || component->document.empty())
		return {};

	const auto found = m_documents.find(entity.GetHandle());

	Loaded& loaded = found != m_documents.end() && found->second.path == component->document ? found->second : Load(entity);

	return loaded.document.IsValid() ? loaded.document : UiDocument();
}

void SceneUi::Update()
{
	CloseGone();

	const Registry& registry = m_scene.GetRegistry();

	// in the order in which they are in front of each other, documents of one order by the age of their entities
	std::vector<std::pair<std::int32_t, Entity>> added;

	m_scene.GetRegistry().ForEach<UiDocumentComponent>([&](Entity entity, const UiDocumentComponent& component)
		{
			if (m_scene.IsAlive(entity) && !component.document.empty() && !m_documents.contains(entity.GetHandle()))
				added.emplace_back(component.order, entity);
		});

	std::ranges::stable_sort(added, {}, [](const std::pair<std::int32_t, Entity>& entry) { return entry.first; });

	for (const auto& [order, entity] : added)
		Load(entity);

	for (auto& [handle, loaded] : m_documents)
		if (registry.Has<UiDocumentComponent>(loaded.entity))
			Apply(loaded);
}

void SceneUi::CloseGone()
{
	std::vector<UiDocument> closed;

	std::erase_if(m_documents, [&](auto& entry)
		{
			Loaded& loaded = entry.second;
			const UiDocumentComponent* component = m_scene.IsAlive(loaded.entity)
				? m_scene.GetRegistry().TryGet<UiDocumentComponent>(loaded.entity) : nullptr;

			if (component != nullptr && component->document == loaded.path)
				return false;

			closed.push_back(loaded.document);

			return true;
		});

	for (UiDocument& document : closed)
		if (document.IsValid())
			document.Close();
}

SceneUi::Loaded& SceneUi::Load(Entity entity)
{
	const UiDocumentComponent& component = m_scene.GetRegistry().Get<UiDocumentComponent>(entity);

	Loaded& loaded = m_documents[entity.GetHandle()];

	if (loaded.document.IsValid())
		loaded.document.Close();

	loaded = {};
	loaded.entity = entity;
	loaded.path = component.document;

	const std::string file = m_ui.FindDocument(loaded.path);

	if (file.empty())
	{
		Log::Write(LogLevel::Warning, "ui", std::format("The UI document {} of \"{}\" is not found",
			loaded.path, m_scene.GetDisplayName(entity)));

		return loaded;
	}

	CheckDataModels(m_ui, file, loaded.path);

	try
	{
		loaded.document = m_ui.LoadDocument(loaded.path);
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		Log::Write(LogLevel::Warning, "ui", exception.GetErrorString());

		return loaded;
	}

	// before it is shown, so that the event of that has the entity
	loaded.document.SetEntity(entity, SceneEndpoints::ReadDocument(file).value_or(std::vector<UiEndpoint>()));
	Apply(loaded);

	return loaded;
}

void SceneUi::Apply(Loaded& loaded)
{
	if (!loaded.document.IsValid())
		return;

	const UiDocumentComponent& component = m_scene.GetRegistry().Get<UiDocumentComponent>(loaded.entity);

	if (component.order != loaded.order)
	{
		if (component.order == 0)
			loaded.document.RemoveStyle("z-index");
		else
			loaded.document.SetStyle("z-index", std::to_string(component.order));

		loaded.order = component.order;
	}

	if (component.isShown != loaded.isShown || (component.isShown && component.isModal != loaded.isModal))
	{
		if (component.isShown)
			loaded.document.Show(component.isModal);
		else
			loaded.document.Hide();

		loaded.isShown = component.isShown;
		loaded.isModal = component.isModal;
	}
}
