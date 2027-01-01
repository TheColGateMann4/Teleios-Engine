// dynamic objects, types as data and components which are kept as data, without a GPU
#include "Error/ErrorHandler.h"
#include "Scene/ComponentAccess.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DataComponents.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Serialization/TypeSchema.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>

namespace ComponentDataTest
{
	enum class Mood { Calm, Angry };

	void Describe(EnumBuilder<Mood>& type)
	{
		type.SetName("DataTestMood");
		type.Value("calm", Mood::Calm);
		type.Value("angry", Mood::Angry);
		type.OldName("furious", Mood::Angry);
	}

	struct Part
	{
		float size = 2.5f;
		std::string label = "part";
		Entity owner;
	};

	void Describe(TypeBuilder<Part>& type)
	{
		type.SetName("DataTestPart");
		type.Field("size", &Part::size).SetLimits(0.0, 10.0);
		type.Field("label", &Part::label);
		type.Field("owner", &Part::owner);
	}

	struct Everything
	{
		bool flag = true;
		std::int8_t i8 = -8;
		std::uint8_t u8 = 8;
		std::int16_t i16 = -16;
		std::uint16_t u16 = 16;
		std::int32_t i32 = -32;
		std::uint32_t u32 = 32;
		std::int64_t i64 = -64;
		std::uint64_t u64 = 64;
		float number = 1.5f;
		double precise = 2.25;
		DirectX::XMFLOAT2 two = { 1.0f, 2.0f };
		DirectX::XMFLOAT3 three = { 1.0f, 2.0f, 3.0f };
		DirectX::XMFLOAT4 four = { 1.0f, 2.0f, 3.0f, 4.0f };
		DirectX::XMFLOAT4X4 matrix = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
		std::string text = "hello";
		Mood mood = Mood::Angry;
		Entity target;
		Part part;
		std::vector<Part> parts;
		std::array<std::uint32_t, 3> fixed = { 1, 2, 3 };
		std::optional<float> maybe;
		std::vector<std::vector<Mood>> grid;
		std::vector<Entity> friends;
	};

	void Describe(TypeBuilder<Everything>& type)
	{
		type.SetName("DataTestEverything");
		type.Field("flag", &Everything::flag);
		type.Field("i8", &Everything::i8);
		type.Field("u8", &Everything::u8);
		type.Field("i16", &Everything::i16);
		type.Field("u16", &Everything::u16);
		type.Field("i32", &Everything::i32).SetLimits(-100.0, 100.0);
		type.Field("u32", &Everything::u32);
		type.Field("i64", &Everything::i64);
		type.Field("u64", &Everything::u64);
		type.Field("number", &Everything::number).SetLimits(0.0, 5.0).AddOldName("oldNumber");
		type.Field("precise", &Everything::precise);
		type.Field("two", &Everything::two);
		type.Field("three", &Everything::three).SetMinimum(0.0);
		type.Field("four", &Everything::four);
		type.Field("matrix", &Everything::matrix);
		type.Field("text", &Everything::text);
		type.Field("mood", &Everything::mood);
		type.Field("target", &Everything::target);
		type.Field("part", &Everything::part);
		type.Field("parts", &Everything::parts);
		type.Field("fixed", &Everything::fixed);
		type.Field("maybe", &Everything::maybe);
		type.Field("grid", &Everything::grid);
		type.Field("friends", &Everything::friends);
	}

	// the same name as an older version of the type would have
	struct Older
	{
		double oldNumber = 99.0; // clamped to 5
		std::int32_t u8 = 300; // doesn't fit
		float i8 = 3.7f; // cut off
		std::string mood = "furious"; // another type than the enum
		float gone = 1.0f;
		std::array<std::uint32_t, 2> fixed = { 7, 8 }; // another size
	};

	void Describe(TypeBuilder<Older>& type)
	{
		type.SetName("DataTestEverything");
		type.Field("oldNumber", &Older::oldNumber);
		type.Field("u8", &Older::u8);
		type.Field("i8", &Older::i8);
		type.Field("mood", &Older::mood);
		type.Field("gone", &Older::gone);
		type.Field("fixed", &Older::fixed);
	}
}

namespace
{
	using ComponentDataTest::Everything;
	using ComponentDataTest::Mood;
	using ComponentDataTest::Older;
	using ComponentDataTest::Part;

	const std::string typeName = "DataTestEverything";

	std::uint64_t ToId(Entity entity)
	{
		return entity.GetHandle();
	}

	Entity ToEntity(std::uint64_t id)
	{
		return Entity(static_cast<std::uint32_t>(id));
	}

	template<class T>
	std::vector<std::byte> GetBytes(const T& object)
	{
		ObjectWriter writer(ToId);
		writer.Write(object);

		return writer.Finish();
	}

	DynamicObject ReadDynamic(std::span<const std::byte> data)
	{
		ObjectReader reader(data, ToEntity);
		DynamicObject object;

		REQUIRE(reader.Read(object));

		return object;
	}

	Everything MakeEverything(Entity first, Entity second)
	{
		Everything value;
		value.flag = false;
		value.i8 = -100;
		value.u8 = 200;
		value.i16 = -30000;
		value.u16 = 60000;
		value.i32 = 77;
		value.u32 = 4000000000u;
		value.i64 = -5000000000000ll;
		value.u64 = 18000000000000000000ull;
		value.number = 4.5f;
		value.precise = -0.125;
		value.two = { -1.0f, -2.0f };
		value.three = { 4.0f, 5.0f, 6.0f };
		value.matrix._23 = 9.0f;
		value.text = "text with \"quotes\"";
		value.mood = Mood::Calm;
		value.target = first;
		value.part = { 3.0f, "inner", second };
		value.parts = { { 1.0f, "a", first }, { 2.0f, "b", {} } };
		value.fixed = { 9, 8, 7 };
		value.maybe = 0.5f;
		value.grid = { { Mood::Angry }, {}, { Mood::Calm, Mood::Angry } };
		value.friends = { second, {}, first };

		return value;
	}

	TypeSchema MakeSchema()
	{
		TypeSchema schema;
		schema.AddType(GetType<Everything>());

		return schema;
	}

	std::uint64_t Fnv(std::span<const std::byte> data)
	{
		std::uint64_t hash = 14695981039346656037ull;

		for (const std::byte value : data)
			hash = (hash ^ static_cast<std::uint64_t>(value)) * 1099511628211ull;

		return hash;
	}

	// the component as a C++ type, as the game registers it
	void RegisterEverything()
	{
		ComponentTypes::RegisterSchema({});
		ComponentTypes::Unregister(typeName);
		ComponentTypes::Register<Everything>();
	}

	// the same component as a type of a schema, as the editor registers it
	void RegisterEverythingSchema()
	{
		ComponentTypes::Unregister(typeName);
		ComponentTypes::RegisterSchema(TypeSchema::Load(MakeSchema().Save()));
	}

	void UnregisterEverything()
	{
		ComponentTypes::RegisterSchema({});
		ComponentTypes::Unregister(typeName);
	}

	SceneLoadContext Keeping()
	{
		SceneLoadContext context;
		context.keepsUnknownComponents = true;

		return context;
	}

	// an entity with the component and two which it refers to
	std::vector<std::byte> SaveGameScene()
	{
		RegisterEverything();

		Scene scene;
		const Entity door = scene.CreateEntity("door");
		const Entity first = scene.CreateEntity("first");
		const Entity second = scene.CreateEntity("second");
		scene.GetRegistry().Add<Everything>(door, MakeEverything(first, second));
		scene.GetRegistry().Add<PointLightComponent>(door);
		scene.UpdateHeadless();

		return SceneFile::Save(scene).data;
	}

	Entity Find(const Scene& scene, const char* name)
	{
		const Entity entity = scene.FindEntity(name);
		REQUIRE(!entity.IsNull());

		return entity;
	}
}

TEST_SUITE("ComponentData")
{
	TEST_CASE("Every kind goes from C++ to data and back")
	{
		const Everything value = MakeEverything(Entity(3), Entity(4));
		const std::vector<std::byte> data = GetBytes(value);

		const DynamicObject object = ReadDynamic(data);
		CHECK((GetBytes(object) == data));

		CHECK(object.Get("i8", 0) == -100);
		CHECK(object.Get("u64", std::uint64_t(0)) == value.u64);
		CHECK(object.Get("u32", 5) == 5); // doesn't fit into an int
		CHECK(object.Get("number", 0.0f) == 4.5f);
		CHECK(object.Get("number", 0) == 4);
		CHECK(object.Get("text", std::string()) == value.text);
		CHECK(object.Get("mood", std::string()) == "calm");
		CHECK(object.Get("target", Entity()) == Entity(3));
		CHECK(object.Get("three", DirectX::XMFLOAT3{}).z == 6.0f);
		CHECK(object.Get("missing", 7) == 7);
		REQUIRE(object.FindPath("parts[1].label") != nullptr);
		CHECK(object.FindPath("parts[1].label")->text == "b");
		CHECK(object.FindPath("grid[2][1]")->text == "angry");
		CHECK(object.FindPath("part.size")->floats.front() == 3.0f);
		CHECK(object.FindPath("parts[2]") == nullptr);
		CHECK(object.FindPath("parts[1]label") == nullptr);
		CHECK(object.FindPath("part.none") == nullptr);

		Everything back;
		const std::vector<std::byte> written = GetBytes(object);
		ObjectReader reader(written, ToEntity);
		CHECK(reader.Read(back));
		CHECK(reader.GetIssues().empty());
		CHECK((GetBytes(back) == data));
	}

	TEST_CASE("Data made by hand is read by a type and comes back")
	{
		DynamicObject part;
		part.Set("size", DynamicValue::Make(4.0f));
		part.Set("label", DynamicValue::Make("made"));

		DynamicObject object;
		object.Set("u16", DynamicValue::Make(std::uint16_t(12)));
		object.Set("mood", DynamicValue::MakeEnum("angry"));
		object.Set("four", DynamicValue::Make(DirectX::XMFLOAT4{ 4.0f, 3.0f, 2.0f, 1.0f }));

		DynamicValue nested;
		nested.kind = ValueKind::Struct;
		nested.object = part;
		object.Set("part", nested);

		const std::vector<std::byte> data = GetBytes(object);
		CHECK((GetBytes(ReadDynamic(data)) == data));

		Everything value;
		ObjectReader reader(data, ToEntity);
		CHECK(reader.Read(value));
		CHECK(reader.GetIssues().empty());
		CHECK(value.u16 == 12);
		CHECK(value.four.x == 4.0f);
		CHECK(value.part.size == 4.0f);
		CHECK(value.part.label == "made");
		CHECK(value.i8 == -8);
	}

	TEST_CASE("Damaged data of an unknown object never crashes")
	{
		const std::vector<std::byte> data = GetBytes(MakeEverything(Entity(1), Entity(2)));

		for (size_t size = 0; size < data.size(); size++)
		{
			ObjectReader reader({ data.data(), size });
			DynamicObject object;

			CHECK_FALSE(reader.Read(object));
		}

		const TypeSchema schema = MakeSchema();

		for (size_t i = 0; i < data.size(); i++)
		{
			std::vector<std::byte> damaged = data;
			damaged[i] ^= std::byte(0xFF);

			ObjectReader reader(damaged);
			DynamicObject object;

			// what is read can be written again
			if (reader.Read(object))
				static_cast<void>(GetBytes(object));

			ObjectReader typed(damaged);
			DynamicObject defaults = schema.FindType(typeName)->defaults;
			typed.Read(schema, *schema.FindType(typeName), defaults);
		}
	}

	TEST_CASE("A schema keeps names, limits and defaults through a file")
	{
		const TypeSchema schema = MakeSchema();
		const std::vector<std::byte> data = schema.Save();
		const TypeSchema loaded = TypeSchema::Load(data);

		CHECK((loaded.Save() == data));

		const SchemaStruct* type = loaded.FindType(typeName);
		REQUIRE(type != nullptr);
		CHECK(loaded.FindType("DataTestPart") == nullptr); // only a part of the other
		CHECK(type->fields.size() == GetType<Everything>().GetFields().size());
		CHECK(type->FindField("oldNumber") == type->FindField("number"));
		CHECK(type->FindField("number")->maximum == 5.0);
		CHECK(type->FindField("fixed")->value.arrays.front().minCount == 3);
		CHECK(type->FindField("grid")->value.arrays.size() == 2);
		CHECK(loaded.enums[type->FindField("mood")->value.index].values == std::vector<std::string>{ "calm", "angry" });
		CHECK(*loaded.enums[type->FindField("mood")->value.index].Find("furious") == "angry");

		// the defaults are what a new object of the type saves
		CHECK((GetBytes(type->defaults) == GetBytes(Everything{})));
		CHECK(type->defaults.Get("u8", 0) == 8);
		CHECK(type->defaults.Get("mood", std::string()) == "angry");

		const DynamicValue element = loaded.MakeDefault(type->FindField("parts")->value, 1);
		CHECK(element.object.Get("size", 0.0f) == 2.5f);
		CHECK(element.object.Get("label", std::string()) == "part");

		const std::filesystem::path path = std::filesystem::temp_directory_path() / "teleios_component_data.types";
		schema.SaveToFile(path);
		CHECK((TypeSchema::LoadFromFile(path).Save() == data));
		std::filesystem::remove(path);
		CHECK_THROWS_AS(TypeSchema::LoadFromFile(path), ErrorHandler::Exception);
	}

	TEST_CASE("Damaged schema files are refused")
	{
		const std::vector<std::byte> data = MakeSchema().Save();
		constexpr size_t headerSize = 16;

		for (size_t size = 0; size < data.size(); size++)
			CHECK_THROWS_AS(TypeSchema::Load({ data.data(), size }), ErrorHandler::Exception);

		for (size_t i = 0; i < data.size(); i++)
		{
			std::vector<std::byte> damaged = data;
			damaged[i] ^= std::byte(0xFF);

			CHECK_THROWS_AS(TypeSchema::Load(damaged), ErrorHandler::Exception);
		}

		// with a fitting checksum the content itself is checked: it throws or gives a schema which can be used
		size_t refused = 0;

		for (size_t i = headerSize; i < data.size(); i++)
			for (const std::uint8_t change : { 0x01, 0x80, 0xFF })
			{
				std::vector<std::byte> damaged = data;
				damaged[i] ^= std::byte(change);

				const std::uint64_t hash = Fnv(std::span(damaged).subspan(headerSize));
				std::memcpy(damaged.data() + 8, &hash, sizeof(hash));

				try
				{
					const TypeSchema schema = TypeSchema::Load(damaged);

					for (const std::uint32_t index : schema.types)
						for (const SchemaField& field : schema.structs[index].fields)
							schema.MakeDefault(field.value, field.value.arrays.size());
				}
				catch (const ErrorHandler::Exception&)
				{
					refused++;
				}
			}

		CHECK(refused > 0);
	}

	TEST_CASE("Data is converted into a schema type like into the C++ type")
	{
		const TypeSchema schema = MakeSchema();
		const SchemaStruct& type = *schema.FindType(typeName);

		const std::vector<std::vector<std::byte>> saved = { GetBytes(Older{}), GetBytes(MakeEverything(Entity(1), Entity(2))),
			GetBytes(Everything{}) };

		for (const std::vector<std::byte>& data : saved)
		{
			Everything typed;
			ObjectReader typedReader(data, ToEntity);
			REQUIRE(typedReader.Read(typed));

			DynamicObject dynamic = type.defaults;
			ObjectReader dynamicReader(data, ToEntity);
			REQUIRE(dynamicReader.Read(schema, type, dynamic));

			CHECK(dynamicReader.GetIssues() == typedReader.GetIssues());
			CHECK((GetBytes(dynamic) == GetBytes(typed)));
		}

		DynamicObject dynamic = type.defaults;
		CHECK(schema.Apply(type, ReadDynamic(GetBytes(Older{})), dynamic).size() == 4);
		CHECK(dynamic.Get("number", 0.0f) == 5.0f);
		CHECK(dynamic.Get("i8", 0) == 3);
		CHECK(dynamic.Get("u8", 0) == 8);
	}

	TEST_CASE("A scene of a schema type is the same as one of the game")
	{
		const std::vector<std::byte> data = SaveGameScene();

		RegisterEverythingSchema();

		Scene scene;
		const SceneLoadResult result = SceneFile::Load(scene, data);
		CHECK(result.issues.empty());
		scene.UpdateHeadless();

		const DataComponents& components = scene.GetRegistry().Get<DataComponents>(Find(scene, "door"));
		const DynamicObject* object = components.Find(typeName);
		REQUIRE(object != nullptr);
		CHECK(object->Get("target", Entity()) == Find(scene, "first"));
		CHECK((SceneFile::Save(scene).data == data));

		// and one which is built with the schema type loads into the C++ type
		RegisterEverything();

		Scene game;
		CHECK(SceneFile::Load(game, data).issues.empty());
		game.UpdateHeadless();
		CHECK(game.GetRegistry().Get<Everything>(Find(game, "door")).friends[0] == Find(game, "second"));

		UnregisterEverything();
	}

	TEST_CASE("Unknown components survive loading and saving")
	{
		const std::vector<std::byte> data = SaveGameScene();
		UnregisterEverything();

		Scene dropping;
		CHECK(SceneFile::Load(dropping, data).issues.size() == 1);
		dropping.UpdateHeadless();
		CHECK_FALSE(dropping.GetRegistry().Has<DataComponents>(Find(dropping, "door")));

		Scene scene;
		CHECK(SceneFile::Load(scene, data, Keeping()).issues.size() == 1);
		scene.UpdateHeadless();

		const Entity door = Find(scene, "door");
		CHECK(scene.GetRegistry().Get<DataComponents>(door).Find(typeName)->Get("u16", 0) == 60000);

		const SceneSaveResult saved = SceneFile::Save(scene);
		CHECK(saved.issues.empty());
		CHECK((saved.data == data));

		// through prefabs, whose references go to their own entities
		scene.SetParent(Find(scene, "first"), door);
		scene.SetParent(Find(scene, "second"), door);
		scene.UpdateHeadless();

		const PrefabCreateResult created = Prefab::CreateFromEntity(scene, door);
		CHECK(created.issues.empty());

		Scene other;
		const PrefabInstance instance = created.prefab->Instantiate(other, Keeping());
		other.UpdateHeadless();

		const DynamicObject* object = other.GetRegistry().Get<DataComponents>(instance.root).Find(typeName);
		REQUIRE(object != nullptr);
		CHECK(std::ranges::contains(instance.entities, object->Get("target", Entity())));
		CHECK((Prefab::CreateFromEntity(other, instance.root).prefab->GetData() == created.prefab->GetData()));

		// once the type is there the data becomes the component
		RegisterEverything();
		CHECK(ComponentAccess::ApplySchema(scene).empty());
		CHECK_FALSE(scene.GetRegistry().Has<DataComponents>(door));
		CHECK(scene.GetRegistry().Get<Everything>(door).u16 == 60000);

		UnregisterEverything();
	}

	TEST_CASE("A game writes the descriptions of its types")
	{
		RegisterEverything();

		const std::filesystem::path path = std::filesystem::temp_directory_path() / "teleios_game_types.types";
		ComponentTypes::SaveSchema(path);
		const TypeSchema schema = TypeSchema::LoadFromFile(path);
		std::filesystem::remove(path);

		CHECK(schema.FindType(typeName) != nullptr);
		CHECK(schema.FindType("Camera") == nullptr);
		CHECK(schema.FindType("Transform") == nullptr);

		// a name of a C++ type can't be taken over, and nothing changes
		CHECK_THROWS_AS(ComponentTypes::RegisterSchema(MakeSchema()), ErrorHandler::Exception);
		CHECK(ComponentTypes::Find(typeName)->description == &GetType<Everything>());
		CHECK_THROWS_AS(ComponentTypes::Unregister("Camera"), ErrorHandler::Exception);

		UnregisterEverything();
		CHECK(ComponentTypes::Find(typeName) == nullptr);
	}

	TEST_CASE("Replacing a schema keeps pointers to types good")
	{
		UnregisterEverything();
		ComponentTypes::RegisterSchema(MakeSchema());

		const ComponentType* type = ComponentTypes::Find(typeName);
		REQUIRE(type != nullptr);

		Scene scene;
		const Entity entity = scene.CreateEntity("thing");
		ComponentAccess::Add(scene, entity, typeName);
		ComponentAccess::Set(scene, entity, typeName, "u16", DynamicValue::Make(5));

		// the type changed in the game
		TypeSchema changed;
		changed.AddType(GetType<Older>());
		ComponentTypes::RegisterSchema(changed);

		CHECK(ComponentTypes::Find(typeName) == type);
		CHECK(type->schema->FindType(typeName)->fields.size() == 6);

		// saved as the type is now, also without ApplySchema
		Scene loaded;
		scene.UpdateHeadless();
		CHECK(SceneFile::Load(loaded, SceneFile::Save(scene).data, Keeping()).issues.empty());
		loaded.UpdateHeadless();
		CHECK(loaded.GetRegistry().Get<DataComponents>(Find(loaded, "thing")).Find(typeName)->fields.size() == 6);

		// the enum is a string now, and the array has another size
		CHECK(SceneFile::Save(scene).issues.size() == 2);
		CHECK(ComponentAccess::ApplySchema(scene).size() == 2);
		CHECK(scene.GetRegistry().Get<DataComponents>(entity).Find(typeName)->fields.size() == 6);
		CHECK(SceneFile::Save(scene).issues.empty());

		ComponentTypes::RegisterSchema({});
		CHECK(ComponentTypes::Find(typeName) == nullptr);
		CHECK(type->has(scene.GetRegistry(), entity));
	}

	TEST_CASE("Components are edited the same way with both kinds of types")
	{
		for (const bool isSchema : { false, true })
		{
			CAPTURE(isSchema);

			if (isSchema)
				RegisterEverythingSchema();
			else
				RegisterEverything();

			Scene scene;
			const Entity entity = scene.CreateEntity("thing");
			const Entity other = scene.CreateEntity("other");
			scene.UpdateHeadless();

			CHECK(std::ranges::contains(ComponentAccess::GetAddable(scene, entity), typeName));
			ComponentAccess::Add(scene, entity, typeName);
			CHECK_FALSE(std::ranges::contains(ComponentAccess::GetAddable(scene, entity), typeName));
			CHECK_THROWS_AS(ComponentAccess::Add(scene, entity, typeName), ErrorHandler::Exception);

			const std::vector<ComponentAccess::Field> fields = ComponentAccess::GetFields(scene, entity, typeName);
			const auto find = [&](const char* path) { return std::ranges::find(fields, path, &ComponentAccess::Field::path); };
			REQUIRE(find("number") != fields.end());
			CHECK(find("number")->maximum == 5.0);
			CHECK(find("number")->value.floats.front() == 1.5f);
			CHECK((find("mood")->enumValues == std::vector<std::string>{ "calm", "angry" }));
			REQUIRE(find("part.size") != fields.end());
			CHECK(find("part.size")->depth == 1);
			CHECK(find("fixed")->maxCount == 3);
			CHECK(find("fixed[2]")->value.integer == 3);

			const std::vector<std::byte> before = ComponentAccess::Save(scene, entity, typeName);

			CHECK(ComponentAccess::Set(scene, entity, typeName, "number", DynamicValue::Make(3.0f)).empty());
			CHECK(ComponentAccess::Set(scene, entity, typeName, "number", DynamicValue::Make(100.0f)).size() == 1);
			CHECK(ComponentAccess::Get(scene, entity, typeName, "number")->Get<float>() == 5.0f);
			CHECK(ComponentAccess::Set(scene, entity, typeName, "u8", DynamicValue::Make(9)).empty());
			CHECK(ComponentAccess::Set(scene, entity, typeName, "mood", DynamicValue::Make("calm")).empty());
			CHECK(ComponentAccess::Set(scene, entity, typeName, "mood", DynamicValue::Make("sleepy")).size() == 1);
			CHECK(ComponentAccess::Set(scene, entity, typeName, "text", DynamicValue::Make(1)).size() == 1);
			CHECK(ComponentAccess::Set(scene, entity, typeName, "target", DynamicValue::Make(other)).empty());
			CHECK(ComponentAccess::SetCount(scene, entity, typeName, "parts", 2).empty());
			CHECK(ComponentAccess::Set(scene, entity, typeName, "parts[1].size", DynamicValue::Make(7.0f)).empty());
			CHECK(ComponentAccess::SetCount(scene, entity, typeName, "fixed", 2).size() == 1);
			CHECK_THROWS_AS(ComponentAccess::Set(scene, entity, typeName, "none", DynamicValue::Make(1)), ErrorHandler::Exception);

			CHECK(ComponentAccess::Get(scene, entity, typeName, "u8")->Get<int>() == 9);
			CHECK(ComponentAccess::Get(scene, entity, typeName, "mood")->text == "calm");
			CHECK(ComponentAccess::Get(scene, entity, typeName, "target")->entity == other);
			CHECK(ComponentAccess::Get(scene, entity, typeName, "parts[0].label")->text == "part");
			CHECK(ComponentAccess::Get(scene, entity, typeName, "parts[1].size")->Get<float>() == 7.0f);

			// undo and redo, also after the component was removed
			const std::vector<std::byte> after = ComponentAccess::Save(scene, entity, typeName);
			CHECK(ComponentAccess::Load(scene, entity, typeName, before).empty());
			CHECK((ComponentAccess::Save(scene, entity, typeName) == before));

			ComponentAccess::Remove(scene, entity, typeName);
			CHECK_THROWS_AS(ComponentAccess::Save(scene, entity, typeName), ErrorHandler::Exception);
			CHECK(ComponentAccess::Load(scene, entity, typeName, after).empty());
			CHECK((ComponentAccess::Save(scene, entity, typeName) == after));
		}

		UnregisterEverything();
	}

	TEST_CASE("Components of the engine are edited and noticed")
	{
		Scene scene;
		const Entity entity = scene.CreateEntity("thing");
		scene.UpdateHeadless();

		TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);
		CHECK_FALSE(transform.IsChanged());
		CHECK(ComponentAccess::Set(scene, entity, "Transform", "position", DynamicValue::Make(DirectX::XMFLOAT3{ 1.0f, 2.0f, 3.0f })).empty());
		CHECK(transform.IsChanged());
		CHECK(transform.GetPosition().y == 2.0f);

		ComponentAccess::Add(scene, entity, "Camera");
		CHECK(ComponentAccess::Set(scene, entity, "Camera", "settings.farZ", DynamicValue::Make(100.0f)).empty());
		CHECK(scene.GetRegistry().Get<CameraComponent>(entity).settings.farZ == 100.0f);

		// refused by the check of the type, nothing changes
		CHECK(ComponentAccess::Set(scene, entity, "Camera", "settings.farZ", DynamicValue::Make(0.0f)).size() == 1);
		CHECK(scene.GetRegistry().Get<CameraComponent>(entity).settings.farZ == 100.0f);

		scene.SetActiveCamera(entity);
		CHECK_THROWS_AS(ComponentAccess::Remove(scene, entity, "Camera"), ErrorHandler::Exception);

		const std::vector<ComponentAccess::Component> components = ComponentAccess::GetComponents(scene, entity);
		CHECK(components.size() == 2);
		CHECK(components.front().name == "Camera");
		CHECK(components.front().isEditable);
		CHECK_FALSE(components.back().isRemovable);

		for (int i = 0; i < 2; i++)
			ComponentAccess::Add(scene, scene.CreateEntity("sun"), "DirectionalLight");

		CHECK_THROWS_AS(ComponentAccess::Add(scene, entity, "DirectionalLight"), ErrorHandler::Exception);
		CHECK_THROWS_AS(ComponentAccess::Add(scene, entity, "Lod"), ErrorHandler::Exception);
		scene.UpdateHeadless();
	}
}
