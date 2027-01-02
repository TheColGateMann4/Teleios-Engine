#include "SceneSurfaceTable.h"

#include "Assets/AssetLibrary.h"
#include "Assets/AssetPath.h"
#include "Graphics/Bindables/Texture.h"
#include "Scene/Material.h"
#include "Scene/SceneAssets.h"
#include "Scene/SurfaceShader.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <format>

namespace
{
	struct SavedSurfaceValue
	{
		std::string name;
		DirectX::XMFLOAT4 value = {};
	};

	struct SavedSurfaceTexture
	{
		std::string name;
		AssetPath path;
	};

	struct SavedSurfaceMaterial
	{
		std::string material;
		std::string shader;
		std::vector<SavedSurfaceValue> parameters;
		std::vector<SavedSurfaceTexture> textures;
	};

	void Describe(TypeBuilder<SavedSurfaceValue>& type)
	{
		type.SetName("SurfaceValue");
		type.Field("name", &SavedSurfaceValue::name);
		type.Field("value", &SavedSurfaceValue::value);
	}

	void Describe(TypeBuilder<SavedSurfaceTexture>& type)
	{
		type.SetName("SurfaceTexture");
		type.Field("name", &SavedSurfaceTexture::name);
		type.Field("path", &SavedSurfaceTexture::path);
	}

	void Describe(TypeBuilder<SavedSurfaceMaterial>& type)
	{
		type.SetName("SurfaceMaterial");
		type.Field("material", &SavedSurfaceMaterial::material);
		type.Field("shader", &SavedSurfaceMaterial::shader);
		type.Field("parameters", &SavedSurfaceMaterial::parameters);
		type.Field("textures", &SavedSurfaceMaterial::textures);
	}

	// of a texture of the shader, which says whether the picture is imported as colour or data. Without the shader it
	// is as the picture was imported, so that saving again keeps its id
	AssetSettings GetSurfaceTextureSettings(const std::string& shader, const std::string& texture, SceneAssets& assets, const std::string& path)
	{
		const SurfaceShader* surface = SurfaceShaders::Find(shader);
		const SurfaceTexture* description = surface != nullptr ? surface->FindTexture(texture) : nullptr;

		if (description != nullptr && !Texture::IsSRGBTypeTexture(description->type))
			return { { "usage", "data" } };

		if (surface == nullptr)
			if (const AssetLibrary* library = assets.GetLibrary(); library != nullptr && !library->Find(path, AssetType::Texture).IsValid())
				return { { "usage", "data" } };

		return {};
	}
}

void SurfaceMaterialTable::Write(SceneTableWriter& context, const SceneSurfaceMaterial& material)
{
	SavedSurfaceMaterial saved;
	saved.material = material.material;
	saved.shader = material.settings.shader;

	for (const MaterialProperties::SurfaceValue& parameter : material.settings.parameters)
		saved.parameters.push_back({ parameter.name, parameter.value });

	for (const MaterialProperties::SurfaceTexturePath& texture : material.settings.textures)
		saved.textures.push_back({ texture.name, context.tables.GetAssets().Save(texture.path, AssetType::Texture, GetSurfaceTextureSettings(saved.shader, texture.name, context.tables.GetAssets(), texture.path)) });

	context.writer.Write(saved);
}

std::shared_ptr<SceneSurfaceMaterial> SurfaceMaterialTable::Read(SceneTableReader& context)
{
	SavedSurfaceMaterial saved;
	context.ReadObject(saved);

	auto result = std::make_shared<SceneSurfaceMaterial>();
	result->material = std::move(saved.material);
	result->settings.shader = std::move(saved.shader);

	for (SavedSurfaceValue& parameter : saved.parameters)
		result->settings.parameters.push_back({ std::move(parameter.name), parameter.value });

	for (SavedSurfaceTexture& texture : saved.textures)
	{
		// a texture which isn't imported is reported when the material is made
		const std::optional<std::string> path = context.assets.Find(texture.path, AssetType::Texture, GetSurfaceTextureSettings(result->settings.shader, texture.name, context.assets, texture.path.path));

		result->settings.textures.push_back({ std::move(texture.name), path ? *path : texture.path.path });
	}

	return result;
}

void ApplySurfaceMaterial(const SceneTableContents& contents, const std::string& material, MaterialData& data)
{
	for (const SceneTableEntry& entry : contents.GetEntries<SurfaceMaterialTable>())
	{
		THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", entry.object == nullptr);

		const SceneSurfaceMaterial& saved = *std::static_pointer_cast<SceneSurfaceMaterial>(entry.object);

		if (saved.material == material)
		{
			data.properties.surface = saved.settings;

			return;
		}
	}
}

std::string RemoveMissingSurfaceShader(const std::string& material, MaterialData& data)
{
	const std::string& shader = data.properties.surface.shader;

	if (shader.empty() || SurfaceShaders::Find(shader) != nullptr)
		return {};

	const std::string issue = std::format("Material {} uses the standard surface: the surface shader {} isn't registered", material, shader);

	data.properties.surface = {};

	return issue;
}
