// the materials of a Scene which change while it runs
#include "Scene.h"
#include "LiveMeshes.h"
#include "MaterialFit.h"
#include "SurfaceShader.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Bindables/InputLayout.h"

#include "Components/MaterialComponent.h"
#include "Components/MeshComponent.h"
#include "Components/MeshReplacementComponent.h"
#include "Components/MeshSourceComponent.h"

#include "Error/ErrorHandler.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cwchar>
#include <format>

namespace
{
	// nullptr for meshes which no light is drawn on
	const InputLayout* GetLitLayout(Mesh& mesh)
	{
		for (const RenderJob::JobType type : { RenderJob::JobType::GBuffer, RenderJob::JobType::Transparent, RenderJob::JobType::ViewModel })
			if (mesh.HasTechnique(type))
				return mesh.GetTechnique(type).GetStep(0).GetBindableContainer().GetInputLayout();

		return nullptr;
	}
}

std::vector<Entity> FindMaterialUsers(const Scene& scene, const std::string& name)
{
	std::vector<Entity> users;

	scene.GetRegistry().ForEach<MaterialComponent>([&](Entity entity, const MaterialComponent& component)
		{
			if (scene.IsAlive(entity) && std::ranges::contains(component.materials, name))
				users.push_back(entity);
		});

	return users;
}

std::string FindMaterialProblem(Scene& scene, Entity entity, const std::string& name, const MaterialData& data)
{
	Registry& registry = scene.GetRegistry();
	const MaterialComponent& materials = registry.Get<MaterialComponent>(entity);

	std::vector<Mesh>* meshes = nullptr;

	if (MeshReplacementComponent* pending = registry.TryGet<MeshReplacementComponent>(entity))
		meshes = &pending->meshes;
	else if (MeshComponent* mesh = registry.TryGet<MeshComponent>(entity))
	{
		const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

		if (mesh->initialized && (sources == nullptr || sources->meshes.size() != mesh->meshes.size()))
			return std::format("The meshes of {} were made by hand and can't be made again", scene.GetDisplayName(entity));

		meshes = &mesh->meshes;
	}

	if (meshes == nullptr || meshes->size() != materials.materials.size())
		return {};

	MaterialProperties::MaterialProperties properties = data.properties;

	if (SurfaceShaders::Find(properties.surface.shader) == nullptr)
		properties.surface = {};

	const MaterialResources resources = Material::GetResources(data.filePath, properties, data.isSkinned);
	const std::vector<ShaderMacro>& macros = resources.shaders.back().macros; // of the vertex shader

	const auto has = [&macros](const wchar_t* macro)
		{
			return std::ranges::any_of(macros, [macro](const ShaderMacro& entry) { return std::wcscmp(entry.macro, macro) == 0; });
		};

	const SurfaceShader* surface = SurfaceShaders::Find(properties.surface.shader);

	const std::pair<const char*, bool> needed[] =
	{
		{ "TEXCOORDS", has(L"INPUT_TEXCCORDS") },
		{ "TANGENT", has(L"INPUT_TANGENT") },
		{ "COLOR", surface != nullptr && surface->GetDescription().usesVertexColor }
	};

	for (size_t i = 0; i < meshes->size(); i++)
	{
		if (materials.materials[i] != name)
			continue;

		const InputLayout* layout = GetLitLayout((*meshes)[i]);

		for (const auto& [semantic, isNeeded] : needed)
			if (layout != nullptr && isNeeded && !layout->HasSemantic(semantic))
				return std::format("A mesh of {} has no {} for this material", scene.GetDisplayName(entity), semantic);
	}

	return {};
}

std::string Scene::ReplaceMaterial(const SceneLoadContext& context, const std::string& name, MaterialData data)
{
	Graphics* graphics = context.graphics;

	if (graphics == nullptr)
	{
		m_materialData.insert_or_assign(name, std::move(data));

		return {};
	}

	const auto found = m_materials.find(name);
	std::shared_ptr<Material> old = found != m_materials.end() ? found->second : nullptr;
	const std::optional<MaterialData> current = FindMaterialData(name);

	if (old != nullptr && Material::IsChangeOfValues(*current, data))
	{
		old->SetValues(data.properties);
		m_materialData.insert_or_assign(name, std::move(data));

		return {};
	}

	const std::vector<Entity> users = FindMaterialUsers(*this, name);

	if (old != nullptr && old->IsSkinned() != data.isSkinned && !users.empty())
		return "A material which is used can't start or stop being one of skinned meshes";

	for (const Entity entity : users)
		if (std::string problem = FindMaterialProblem(*this, entity, name, data); !problem.empty())
			return problem;

	std::shared_ptr<Material> material;

	try
	{
		MaterialProperties::MaterialProperties properties = data.properties;

		// the standard surface is shown, the data keeps what the file had
		if (SurfaceShaders::Find(properties.surface.shader) == nullptr)
			properties.surface = {};

		material = std::make_shared<Material>(*graphics, data.filePath, std::move(properties), data.isSkinned);
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		return exception.GetErrorString();
	}
	catch (const ErrorHandler::Exception& exception)
	{
		return exception.what();
	}
	catch (const std::exception& exception)
	{
		return exception.what();
	}

	m_materials.insert_or_assign(name, material);
	m_initializedMaterialCount = 0;

	// meshes which are not initialized yet take the material by its name, the others are made again
	std::vector<Entity> remade;

	try
	{
		for (const Entity entity : users)
		{
			const MeshComponent* mesh = m_registry.TryGet<MeshComponent>(entity);

			if (mesh == nullptr || !mesh->initialized || m_registry.Has<MeshReplacementComponent>(entity))
				continue;

			LiveMeshes::Remake(*this, entity, context);
			remade.push_back(entity);
		}
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		for (const Entity entity : remade)
			m_registry.Remove<MeshReplacementComponent>(entity);

		if (old != nullptr)
			m_materials.insert_or_assign(name, old);
		else
			m_materials.erase(name);

		return exception.GetErrorString();
	}

	// the GPU may still use it
	if (old != nullptr)
		graphics->GetFrameResourceDeleter()->DeleteResource(*graphics, std::move(old));

	m_materialData.insert_or_assign(name, std::move(data));

	return {};
}

std::optional<MaterialData> Scene::FindMaterialData(const std::string& name) const
{
	const auto found = m_materials.find(name);
	const Material* material = found != m_materials.end() ? found->second.get() : nullptr;

	if (const auto saved = m_materialData.find(name); saved != m_materialData.end())
	{
		MaterialData data = saved->second;

		// its parameters may have been changed since the material was added
		if (material != nullptr && material->GetSurfaceShader() != nullptr)
			data.properties.surface = material->GetProperties().surface;

		return data;
	}

	if (material == nullptr)
		return std::nullopt;

	return MaterialData{ material->GetFilePath(), material->GetProperties(), material->IsSkinned() };
}

void Scene::RenameMaterial(const std::string& name, const std::string& newName)
{
	if (name == newName)
		return;

	THROW_OBJECT_STATE_ERROR_IF("There is a material of the new name already", m_materials.contains(newName) || m_materialData.contains(newName));

	if (auto node = m_materials.extract(name))
	{
		node.key() = newName;
		m_materials.insert(std::move(node));
	}

	if (auto node = m_materialData.extract(name))
	{
		node.key() = newName;
		m_materialData.insert(std::move(node));
	}

	m_registry.ForEach<MaterialComponent>([&](Entity, MaterialComponent& component)
		{
			std::ranges::replace(component.materials, name, newName);
		});
}

void Scene::RemoveMaterial(Graphics* graphics, const std::string& name)
{
	THROW_OBJECT_STATE_ERROR_IF("A material which entities use can't be removed", !FindMaterialUsers(*this, name).empty());

	m_materialData.erase(name);

	if (const auto found = m_materials.find(name); found != m_materials.end())
	{
		// meshes which are being replaced and the GPU may still use it
		if (graphics != nullptr && found->second != nullptr)
			graphics->GetFrameResourceDeleter()->DeleteResource(*graphics, std::move(found->second));

		m_materials.erase(found);
		m_initializedMaterialCount = 0;
	}
}
