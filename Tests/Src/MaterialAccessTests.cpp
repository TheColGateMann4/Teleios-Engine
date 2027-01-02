// materials which an editor makes and changes, without a GPU
#include "Error/ErrorHandler.h"
#include "Scene/MaterialAccess.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/MaterialComponent.h"

#include <doctest/doctest.h>

#include <algorithm>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	const char* const duckPath = "Assets/Models/glTF/Duck/glTF/Duck.gltf";
	const std::string brickPath = "Assets/Images/brickwall.jpg";

	Entity MakeUser(Scene& scene, const std::string& material)
	{
		const Entity entity = scene.CreateEntity("user");
		scene.GetRegistry().Add<MaterialComponent>(entity).materials = { material, material };
		scene.UpdateHeadless();

		return entity;
	}

	std::vector<std::byte> SaveScene(const Scene& scene)
	{
		const SceneSaveResult saved = SceneFile::Save(scene);
		CHECK((saved.issues == std::vector<std::string>{}));

		return saved.data;
	}

	std::vector<std::byte> LoadAndSave(const std::vector<std::byte>& data)
	{
		Scene scene;
		const SceneLoadResult result = SceneFile::Load(scene, data);
		CHECK((result.issues == std::vector<std::string>{}));
		scene.UpdateHeadless();

		return SaveScene(scene);
	}

	std::vector<std::string> Names(const Scene& scene)
	{
		std::vector<std::string> names;

		for (const MaterialAccess::Info& info : MaterialAccess::GetMaterials(scene))
			names.push_back(info.name);

		return names;
	}

	MaterialAccess::Info Find(const Scene& scene, const std::string& name)
	{
		const std::vector<MaterialAccess::Info> materials = MaterialAccess::GetMaterials(scene);
		const auto found = std::ranges::find(materials, name, &MaterialAccess::Info::name);
		REQUIRE(found != materials.end());

		return *found;
	}

	template<class T>
	T Get(const Scene& scene, const std::string& material, const char* path)
	{
		const std::optional<DynamicValue> value = MaterialAccess::Get(scene, material, path);
		REQUIRE(value.has_value());

		return *value->Get<T>();
	}

	template<class T>
	std::vector<std::string> Set(Scene& scene, const std::string& material, const char* path, const T& value)
	{
		return MaterialAccess::Set(scene, material, path, DynamicValue::Make(value));
	}

	bool HasField(const Scene& scene, const std::string& material, std::string_view path)
	{
		return std::ranges::contains(MaterialAccess::GetFields(scene, material), path, &MaterialAccess::Field::path);
	}
}

TEST_SUITE("MaterialAccess")
{
	TEST_CASE("Materials are added, duplicated, renamed and removed")
	{
		Scene scene;

		CHECK(MaterialAccess::Add(scene, "wood") == "wood");
		CHECK(MaterialAccess::Add(scene, "wood") == "wood 2");
		CHECK(MaterialAccess::Duplicate(scene, "wood", "metal") == "metal");
		CHECK((Names(scene) == std::vector<std::string>{ "metal", "wood", "wood 2" }));

		const Entity entity = MakeUser(scene, "wood");
		CHECK(Find(scene, "wood").userCount == 1);
		CHECK((Find(scene, "wood").origin == MaterialAccess::Origin::Scene));
		CHECK((MaterialAccess::GetUsers(scene, "wood") == std::vector<Entity>{ entity }));

		CHECK_THROWS_AS(MaterialAccess::Rename(scene, "wood", "metal"), ErrorHandler::InternalException);
		CHECK_THROWS_AS(MaterialAccess::Rename(scene, "wood", "a@b"), ErrorHandler::InternalException);
		CHECK_THROWS_AS(MaterialAccess::Add(scene, "$missing"), ErrorHandler::InternalException);
		CHECK_THROWS_AS(MaterialAccess::Get(scene, "none", "general.opacity"), ErrorHandler::InternalException);

		MaterialAccess::Rename(scene, "wood", "oak");
		CHECK((Names(scene) == std::vector<std::string>{ "metal", "oak", "wood 2" }));
		CHECK((scene.GetRegistry().Get<MaterialComponent>(entity).materials == std::vector<std::string>{ "oak", "oak" }));

		// a used one stays without a replacement
		CHECK(MaterialAccess::Remove(scene, "oak").size() == 1);
		CHECK(MaterialAccess::Remove(scene, "wood 2").empty());
		CHECK(MaterialAccess::Remove(scene, "oak", {}, "metal").empty());
		CHECK((Names(scene) == std::vector<std::string>{ "metal" }));
		CHECK((scene.GetRegistry().Get<MaterialComponent>(entity).materials == std::vector<std::string>{ "metal", "metal" }));
	}

	TEST_CASE("Fields are grouped, limited and set by path")
	{
		Scene scene;
		MaterialAccess::Add(scene, "wood");

		CHECK(HasField(scene, "wood", "metalness.roughness"));
		CHECK_FALSE(HasField(scene, "wood", "specular.specular"));
		CHECK_FALSE(HasField(scene, "wood", "general.hasAnyMap"));

		CHECK(Set(scene, "wood", "color.albedo", XMFLOAT3{ 1.0f, 0.5f, 0.25f }).empty());
		CHECK(Set(scene, "wood", "metalness.roughness", 1).empty()); // any number
		CHECK(Get<XMFLOAT3>(scene, "wood", "color.albedo").y == 0.5f);
		CHECK(Get<float>(scene, "wood", "metalness.roughness") == 1.0f);

		CHECK(Set(scene, "wood", "metalness.roughness", 1.5f).size() == 1);
		CHECK(Set(scene, "wood", "general.opacity", -0.5f).size() == 1);
		CHECK(Set(scene, "wood", "general.opacity", std::string("half")).size() == 1);
		CHECK(Set(scene, "wood", "general.workflow", std::string("marble")).size() == 1);
		CHECK(Get<float>(scene, "wood", "metalness.roughness") == 1.0f);
		CHECK_THROWS_AS(Set(scene, "wood", "general", 1.0f), ErrorHandler::InternalException);
		CHECK_THROWS_AS(Set(scene, "wood", "general.gloss", 1.0f), ErrorHandler::InternalException);

		// the flags follow the paths
		CHECK(Set(scene, "wood", "color.albedoMap", brickPath).empty());
		CHECK(scene.GetMaterialData().at("wood").properties.hasAnyMap);
		CHECK(scene.GetMaterialData().at("wood").properties.hasAlbedoMap);
		CHECK(Get<std::string>(scene, "wood", "color.albedoMap") == brickPath);
		CHECK(Set(scene, "wood", "color.albedoMap", std::string()).empty());
		CHECK_FALSE(scene.GetMaterialData().at("wood").properties.hasAnyMap);
		CHECK_FALSE(scene.GetMaterialData().at("wood").properties.hasAlbedoMap);

		CHECK(Set(scene, "wood", "metalness.metalnessMap", brickPath).empty());
		CHECK(Set(scene, "wood", "metalness.isOneTexture", true).empty());
		CHECK(Set(scene, "wood", "general.workflow", std::string("specularGlossiness")).empty());
		CHECK(HasField(scene, "wood", "specular.glossiness"));
		CHECK_FALSE(HasField(scene, "wood", "metalness.metalness"));
		CHECK(Get<std::string>(scene, "wood", "specular.specularMap").empty());
		CHECK_FALSE(scene.GetMaterialData().at("wood").properties.hasAnyMap);
		CHECK_FALSE(scene.GetMaterialData().at("wood").properties.roughnessMetalnessInOneTexture);
	}

	TEST_CASE("Maps keep their folder as long as all of them are in it")
	{
		Scene scene;

		MaterialData data;
		data.filePath = "Assets/Images/";
		data.properties.hasAnyMap = true;
		data.properties.hasAlbedoMap = true;
		data.properties.albedoMapPath = "brickwall.jpg";
		scene.AddMaterialData("brick", data);

		CHECK(Get<std::string>(scene, "brick", "color.albedoMap") == brickPath);

		CHECK(Set(scene, "brick", "normal.map", std::string("Assets/Images/brickwall_normal.jpg")).empty());
		CHECK(scene.GetMaterialData().at("brick").filePath == "Assets/Images/");
		CHECK(scene.GetMaterialData().at("brick").properties.normalMapPath == "brickwall_normal.jpg");

		CHECK(Set(scene, "brick", "ambient.map", std::string("Assets/Other/ao.png")).empty());
		CHECK(scene.GetMaterialData().at("brick").filePath.empty());
		CHECK(scene.GetMaterialData().at("brick").properties.albedoMapPath == brickPath);
		CHECK(Get<std::string>(scene, "brick", "color.albedoMap") == brickPath);
	}

	TEST_CASE("Undo by bytes brings back the same state and the same saved scene")
	{
		Scene scene;
		MaterialAccess::Add(scene, "wood");
		MaterialAccess::Add(scene, "metal");
		const Entity entity = MakeUser(scene, "wood");

		const std::vector<std::byte> sceneBefore = SaveScene(scene);
		const std::vector<std::byte> before = MaterialAccess::Save(scene, "wood");

		CHECK(Set(scene, "wood", "color.albedoMap", brickPath).empty());
		CHECK(Set(scene, "wood", "general.isTransparent", true).empty());
		CHECK(Set(scene, "wood", "general.opacity", 0.5f).empty());
		CHECK((SaveScene(scene) != sceneBefore));

		const std::vector<std::byte> after = MaterialAccess::Save(scene, "wood");

		CHECK(MaterialAccess::Load(scene, "wood", before).empty());
		CHECK((SaveScene(scene) == sceneBefore));
		CHECK(MaterialAccess::Load(scene, "wood", after).empty());
		CHECK(Get<float>(scene, "wood", "general.opacity") == 0.5f);
		CHECK(MaterialAccess::Load(scene, "wood", before).empty());

		// of a removal with a replacement: the material, then the users
		CHECK(MaterialAccess::Remove(scene, "wood", {}, "metal").empty());
		CHECK(MaterialAccess::Load(scene, "wood", before).empty());
		scene.GetRegistry().Get<MaterialComponent>(entity).materials = { "wood", "wood" };
		CHECK((SaveScene(scene) == sceneBefore));

		MaterialAccess::Rename(scene, "wood", "oak");
		MaterialAccess::Rename(scene, "oak", "wood");
		CHECK((SaveScene(scene) == sceneBefore));
		CHECK((LoadAndSave(sceneBefore) == sceneBefore));
	}

	TEST_CASE("A surface shader which isn't registered keeps its name and values")
	{
		Scene scene;

		MaterialData data = Material::DescribeColored({ 1.0f, 1.0f, 1.0f }, 0.5f, 0.0f);
		data.properties.surface.shader = "gameWater";
		data.properties.surface.parameters = { { "speed", { 2.0f, 0.0f, 0.0f, 0.0f } } };
		data.properties.surface.textures = { { "noise", brickPath } };
		scene.AddMaterialData("water", data);

		CHECK(Get<std::string>(scene, "water", "shader.name") == "gameWater");
		CHECK(Get<XMFLOAT4>(scene, "water", "shader.parameters.speed").x == 2.0f);
		CHECK(Get<std::string>(scene, "water", "shader.textures.noise") == brickPath);

		const std::vector<std::byte> before = MaterialAccess::Save(scene, "water");
		const std::vector<std::byte> sceneBefore = SaveScene(scene);

		CHECK(Set(scene, "water", "shader.parameters.speed", XMFLOAT4{ 3.0f, 0.0f, 0.0f, 0.0f }).empty());
		CHECK(Set(scene, "water", "color.albedo", XMFLOAT3{ 0.0f, 0.0f, 1.0f }).empty());
		CHECK(scene.GetMaterialData().at("water").properties.surface.parameters.front().value.x == 3.0f);
		CHECK(scene.GetMaterialData().at("water").properties.surface.textures.front().path == brickPath);

		CHECK(MaterialAccess::Load(scene, "water", before).empty());
		CHECK((SaveScene(scene) == sceneBefore));
	}

	TEST_CASE("A material of a model becomes one of the scene to be changed")
	{
		Scene scene;
		scene.AddModelFromFile(duckPath);
		scene.UpdateHeadless();

		const std::vector<MaterialAccess::Info> materials = MaterialAccess::GetMaterials(scene);
		REQUIRE(materials.size() == 1);

		const std::string model = materials.front().name;
		CHECK((materials.front().origin == MaterialAccess::Origin::Model));
		CHECK(materials.front().userCount == 1);
		CHECK_FALSE(Get<std::string>(scene, model, "color.albedoMap").empty());

		CHECK_THROWS_AS(Set(scene, model, "general.opacity", 0.5f), ErrorHandler::ObjectStateException);
		CHECK_THROWS_AS(MaterialAccess::Rename(scene, model, "duck"), ErrorHandler::ObjectStateException);
		CHECK_THROWS_AS(MaterialAccess::Remove(scene, model), ErrorHandler::ObjectStateException);

		const std::vector<std::byte> sceneBefore = SaveScene(scene);
		const std::vector<Entity> users = MaterialAccess::GetUsers(scene, model);

		const std::string own = MaterialAccess::MakeSceneMaterial(scene, model);
		CHECK(own.find('@') == std::string::npos);
		CHECK((MaterialAccess::GetUsers(scene, own) == users));
		CHECK((Names(scene) == std::vector<std::string>{ own }));
		CHECK(Set(scene, own, "color.albedo", XMFLOAT3{ 1.0f, 0.0f, 0.0f }).empty());

		// saved with the scene, and loading it doesn't bring back the one of the model
		const std::vector<std::byte> changed = SaveScene(scene);
		CHECK((LoadAndSave(changed) == changed));

		Scene loaded;
		SceneFile::Load(loaded, changed);
		loaded.UpdateHeadless();
		CHECK((Names(loaded) == std::vector<std::string>{ own }));
		CHECK(Get<XMFLOAT3>(loaded, own, "color.albedo").x == 1.0f);

		// undone
		CHECK(MaterialAccess::Remove(scene, own, {}, model).empty());
		CHECK((SaveScene(scene) == sceneBefore));
	}

	TEST_CASE("What only needs new constants")
	{
		MaterialData from = Material::DescribeColored({ 1.0f, 1.0f, 1.0f }, 0.5f, 0.0f);
		MaterialData to = from;

		to.properties.albedo = { 0.0f, 1.0f, 0.0f };
		to.properties.roughness = 0.1f;
		to.properties.opacity = 0.2f;
		CHECK(Material::IsChangeOfValues(from, to));

		for (const auto& change : { +[](MaterialData& data) { data.properties.isTransparent = true; },
			+[](MaterialData& data) { data.properties.twoSided = true; },
			+[](MaterialData& data) { data.properties.albedoMapPath = "a.png"; },
			+[](MaterialData& data) { data.properties.materialWorkflow = MaterialProperties::MaterialWorkflow::specularGlossiness; },
			+[](MaterialData& data) { data.properties.surface.shader = "other"; },
			+[](MaterialData& data) { data.filePath = "Assets/"; } })
		{
			MaterialData changed = from;
			change(changed);
			CHECK_FALSE(Material::IsChangeOfValues(from, changed));
		}
	}
}
