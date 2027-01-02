// physics bodies which are added and changed through ComponentAccess, as an editor does
#include "Error/ErrorHandler.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentAccess.h"
#include "Scene/EntityFactory.h"
#include "Scene/ModelImporter.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <algorithm>

namespace
{
	using DirectX::XMFLOAT3;

	const std::string body = "PhysicsBody";

	struct EditedScene
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		Scene scene;

		SceneLoadContext GetContext() const
		{
			SceneLoadContext context;
			context.physics = physics.get();

			return context;
		}

		Entity CreateAt(const std::string& name, XMFLOAT3 position)
		{
			const Entity entity = scene.CreateEntity(name);
			scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);
			scene.UpdateHeadless();

			return entity;
		}

		const PhysicsComponent& GetBody(Entity entity) const
		{
			return scene.GetRegistry().Get<PhysicsComponent>(entity);
		}

		std::vector<std::string> Set(Entity entity, const char* path, DynamicValue value)
		{
			return ComponentAccess::Set(scene, entity, body, path, std::move(value), GetContext());
		}

		std::vector<std::byte> Save(Entity entity) const
		{
			return ComponentAccess::Save(scene, entity, body);
		}

		std::vector<std::string> Load(Entity entity, const std::vector<std::byte>& data)
		{
			return ComponentAccess::Load(scene, entity, body, data, GetContext());
		}
	};

	// the scene loads without an issue and is saved to the same bytes again
	void CheckRoundTrip(const Scene& scene)
	{
		const SceneSaveResult saved = SceneFile::Save(scene);
		CHECK(saved.issues.empty());

		EditedScene loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data, loaded.GetContext());
		CHECK(result.issues.empty());
		loaded.scene.UpdateHeadless();

		CHECK((SceneFile::Save(loaded.scene).data == saved.data));
	}

	// a change, undone and redone, gives the same states
	void CheckUndo(EditedScene& edited, Entity entity, const char* path, DynamicValue value)
	{
		CAPTURE(std::string(path));

		const std::vector<std::byte> before = edited.Save(entity);
		const std::vector<std::byte> sceneBefore = SceneFile::Save(edited.scene).data;

		const std::vector<std::string> issues = edited.Set(entity, path, std::move(value));
		CHECK((issues == std::vector<std::string>{}));

		const std::vector<std::byte> after = edited.Save(entity);
		CHECK((after != before));

		CHECK(edited.Load(entity, before).empty());
		CHECK((edited.Save(entity) == before));
		CHECK((SceneFile::Save(edited.scene).data == sceneBefore));

		CHECK(edited.Load(entity, after).empty());
		CHECK((edited.Save(entity) == after));
	}

	void CheckRefused(EditedScene& edited, Entity entity, const char* path, DynamicValue value)
	{
		CAPTURE(std::string(path));

		const std::vector<std::byte> before = edited.Save(entity);
		const PhysicsBody* pBody = edited.GetBody(entity).body.get();

		CHECK(edited.Set(entity, path, std::move(value)).size() == 1);
		CHECK((edited.Save(entity) == before));
		CHECK(edited.GetBody(entity).body.get() == pBody);
	}

	DynamicValue Enum(const char* name)
	{
		return DynamicValue::MakeEnum(name);
	}
}

TEST_SUITE("BodyEditing")
{
	TEST_CASE("A body is added, fit to the mesh, and removed")
	{
		EditedScene edited;
		const Entity box = EntityFactory::CreatePrimitive(edited.scene, "none", { .type = PrimitiveType::Box, .halfExtents = { 1.0f, 2.0f, 3.0f } }, { 5.0f, 0.0f, 0.0f });
		edited.scene.GetRegistry().Get<TransformComponent>(box).SetScale({ 2.0f, 1.0f, 1.0f });
		edited.scene.UpdateHeadless();

		CHECK(std::ranges::contains(ComponentAccess::GetAddable(edited.scene, box), body));
		CHECK_THROWS_AS(ComponentAccess::Add(edited.scene, box, body), ErrorHandler::Exception);

		ComponentAccess::Add(edited.scene, box, body, edited.GetContext());

		const PhysicsComponent& physics = edited.GetBody(box);
		CHECK(physics.body->GetMotionType() == PhysicsMotionType::Static);
		CHECK(physics.body->GetUserData() == box.ToUserData());
		CHECK(physics.body->GetPose().position.x == 5.0f);
		REQUIRE(physics.description.shape->GetType() == PhysicsShapeType::Box);
		CHECK(static_cast<const PhysicsBoxShape&>(*physics.description.shape).GetHalfExtents().x == 2.0f);
		CHECK(static_cast<const PhysicsBoxShape&>(*physics.description.shape).GetHalfExtents().z == 3.0f);

		const std::vector<ComponentAccess::Field> fields = ComponentAccess::GetFields(edited.scene, box, body);
		CHECK(std::ranges::contains(fields, "shape.kind", &ComponentAccess::Field::path));
		CHECK_FALSE(std::ranges::contains(fields, "shape.reference", &ComponentAccess::Field::path));

		const std::vector<std::byte> added = edited.Save(box);
		ComponentAccess::Remove(edited.scene, box, body);
		CHECK_FALSE(edited.scene.GetRegistry().Has<PhysicsComponent>(box));

		CHECK(edited.Load(box, added).empty());
		CHECK((edited.Save(box) == added));
		CheckRoundTrip(edited.scene);
	}

	TEST_CASE("The default body of a mesh whose origin is not in its middle has an offset")
	{
		EditedScene edited;
		const Entity duck = ModelImporter::AddModelFromFile(nullptr, "Assets/Models/glTF/Duck/glTF/Duck.gltf", 1.0f, edited.scene);
		edited.scene.UpdateHeadless();

		ComponentAccess::Add(edited.scene, duck, body, edited.GetContext());

		CHECK(ComponentAccess::Get(edited.scene, duck, body, "shape.kind")->text == "Compound");
		CHECK(ComponentAccess::Get(edited.scene, duck, body, "shape.parts[0].position")->Get<XMFLOAT3>()->y > 0.1f);
		CheckRoundTrip(edited.scene);

		// from the mesh itself
		CheckUndo(edited, duck, "shape.kind", Enum("ModelMesh"));
		CheckRoundTrip(edited.scene);
		CheckRefused(edited, duck, "motionType", Enum("Dynamic"));
		CheckUndo(edited, duck, "shape.kind", Enum("ModelConvex"));
		CheckUndo(edited, duck, "motionType", Enum("Dynamic"));
		CheckRoundTrip(edited.scene);
	}

	TEST_CASE("Every simple shape is changed on static and dynamic bodies and undone")
	{
		for (const char* motion : { "Static", "Dynamic", "Kinematic" })
			for (const char* kind : { "Box", "Sphere", "Capsule", "Pyramid", "Compound" })
			{
				CAPTURE(motion);
				CAPTURE(kind);

				EditedScene edited;
				const Entity entity = edited.CreateAt("thing", { 1.0f, 2.0f, 3.0f });
				ComponentAccess::Add(edited.scene, entity, body, edited.GetContext());

				if (std::string(motion) != "Static")
					CheckUndo(edited, entity, "motionType", Enum(motion));

				if (std::string(kind) != "Box")
					CheckUndo(edited, entity, "shape.kind", Enum(kind));

				const std::string size = std::string(kind) == "Sphere" || std::string(kind) == "Capsule" ? "shape.radius" : "shape.halfExtents";

				if (std::string(kind) == "Compound")
					CheckUndo(edited, entity, "shape.parts[0].position", DynamicValue::Make(XMFLOAT3{ 0.0f, 1.0f, 0.0f }));
				else if (size == "shape.radius")
					CheckUndo(edited, entity, size.c_str(), DynamicValue::Make(0.75f));
				else
					CheckUndo(edited, entity, size.c_str(), DynamicValue::Make(XMFLOAT3{ 1.0f, 2.0f, 3.0f }));

				CheckUndo(edited, entity, "isTrigger", DynamicValue::Make(true));
				CheckUndo(edited, entity, "reportsContacts", DynamicValue::Make(true));
				CheckUndo(edited, entity, "layer", DynamicValue::Make(3u));
				CheckUndo(edited, entity, "friction", DynamicValue::Make(0.25f));
				CheckUndo(edited, entity, "restitution", DynamicValue::Make(0.5f));
				CheckUndo(edited, entity, "mass", DynamicValue::Make(4.0f));
				CheckUndo(edited, entity, "linearDamping", DynamicValue::Make(0.5f));
				CheckUndo(edited, entity, "angularDamping", DynamicValue::Make(0.25f));
				CheckUndo(edited, entity, "gravityEnabled", DynamicValue::Make(false));
				CheckUndo(edited, entity, "lockedAxes.angularY", DynamicValue::Make(true));

				CHECK(edited.GetBody(entity).body->GetUserData() == entity.ToUserData());
				CHECK(edited.GetBody(entity).body->GetPose().position.y == 2.0f);
				CheckRoundTrip(edited.scene);
			}
	}

	TEST_CASE("Values which PhysX or the shapes don't take change nothing")
	{
		EditedScene edited;
		const Entity entity = edited.CreateAt("thing", { 0.0f, 0.0f, 0.0f });
		ComponentAccess::Add(edited.scene, entity, body, edited.GetContext());

		CheckRefused(edited, entity, "shape.halfExtents", DynamicValue::Make(XMFLOAT3{ 0.0f, 1.0f, 1.0f }));
		CheckRefused(edited, entity, "layer", DynamicValue::Make(32u));
		CheckRefused(edited, entity, "mass", DynamicValue::Make(0.0f));
		CheckRefused(edited, entity, "restitution", DynamicValue::Make(2.0f));
		CheckRefused(edited, entity, "shape.kind", Enum("Mesh"));
		CheckRefused(edited, entity, "shape.kind", Enum("ModelConvex"));

		// without a world a body can't be made again, but its mass can be changed
		CHECK(ComponentAccess::Set(edited.scene, entity, body, "friction", DynamicValue::Make(0.1f)).size() == 1);
		CHECK(ComponentAccess::Set(edited.scene, entity, body, "mass", DynamicValue::Make(2.0f)).empty());

		CHECK(edited.Set(entity, "shape.kind", Enum("Compound")).empty());
		CHECK(ComponentAccess::SetCount(edited.scene, entity, body, "shape.parts", 0, edited.GetContext()).size() == 1);
	}

	TEST_CASE("An entity below a parent gets no body")
	{
		EditedScene edited;
		const Entity parent = edited.CreateAt("parent", {});
		const Entity child = edited.CreateAt("child", {});
		ComponentAccess::Add(edited.scene, parent, body, edited.GetContext());
		const std::vector<std::byte> data = edited.Save(parent);

		edited.scene.SetParent(child, parent);

		CHECK_FALSE(std::ranges::contains(ComponentAccess::GetAddable(edited.scene, child), body));
		CHECK_THROWS_AS(ComponentAccess::Add(edited.scene, child, body, edited.GetContext()), ErrorHandler::Exception);

		const std::vector<std::string> issues = edited.Load(child, data);
		REQUIRE(issues.size() == 1);
		CHECK(issues.front().find("parent") != std::string::npos);
		CHECK_FALSE(edited.scene.GetRegistry().Has<PhysicsComponent>(child));
	}

	TEST_CASE("Shapes which can't be typed in are kept, and shared shapes stay shared")
	{
		EditedScene edited;
		const Entity first = edited.CreateAt("first", {});
		const Entity second = edited.CreateAt("second", { 5.0f, 0.0f, 0.0f });

		const std::vector<XMFLOAT3> vertices = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f } };
		const std::vector<std::uint32_t> indices = { 0, 1, 2 };

		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsMeshShape>(vertices, indices);
		description.motionType = PhysicsMotionType::Static;
		edited.scene.AddPhysicsBody(first, *edited.physics, description);
		edited.scene.AddPhysicsBody(second, *edited.physics, description);

		const PhysicsShape* pShape = description.shape.get();
		description.shape = nullptr;

		CHECK(ComponentAccess::Get(edited.scene, first, body, "shape.kind")->text == "Mesh");

		CheckUndo(edited, first, "friction", DynamicValue::Make(0.1f));
		CHECK(edited.GetBody(first).description.shape.get() == pShape);

		// also when the body of it was removed
		CheckUndo(edited, first, "shape.kind", Enum("Box"));
		const std::vector<std::byte> box = edited.Save(first);
		ComponentAccess::Remove(edited.scene, first, body);
		ComponentAccess::Remove(edited.scene, second, body);
		CHECK(edited.Load(first, box).empty());

		EditedScene other;
		const Entity entity = other.CreateAt("one", {});
		const Entity twin = other.CreateAt("two", {});
		description.shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 1.0f, 1.0f, 1.0f });
		other.scene.AddPhysicsBody(entity, *other.physics, description);
		other.scene.AddPhysicsBody(twin, *other.physics, description);

		CheckUndo(other, entity, "shape.halfExtents", DynamicValue::Make(XMFLOAT3{ 2.0f, 1.0f, 1.0f }));
		CHECK(other.Load(entity, other.Save(twin)).empty());
		CHECK(other.GetBody(entity).description.shape == other.GetBody(twin).description.shape);
	}

	TEST_CASE("A changed trigger still reports")
	{
		EditedScene edited;
		const Entity zone = edited.CreateAt("zone", {});
		const Entity ball = edited.CreateAt("ball", { 3.0f, 0.0f, 0.0f });

		ComponentAccess::Add(edited.scene, zone, body, edited.GetContext());
		CHECK(edited.Set(zone, "isTrigger", DynamicValue::Make(true)).empty());

		ComponentAccess::Add(edited.scene, ball, body, edited.GetContext());
		CHECK(edited.Set(ball, "motionType", Enum("Dynamic")).empty());
		CHECK(edited.Set(ball, "gravityEnabled", DynamicValue::Make(false)).empty());

		std::vector<void*> entered;
		edited.physics->SetTriggerHandler([&](const PhysicsTriggerEvent& event)
			{
				if (event.hasEntered)
					entered.push_back(event.triggerUserData);
			});

		edited.physics->Update(0.04f);
		CHECK(entered.empty());

		// large enough to reach the ball
		CHECK(edited.Set(zone, "shape.halfExtents", DynamicValue::Make(XMFLOAT3{ 4.0f, 1.0f, 1.0f })).empty());
		edited.physics->Update(0.04f);

		REQUIRE(entered.size() == 1);
		CHECK(entered.front() == zone.ToUserData());
	}

	TEST_CASE("A moved object takes its body along")
	{
		for (const char* motion : { "Static", "Dynamic", "Kinematic" })
		{
			CAPTURE(motion);

			EditedScene edited;
			const Entity entity = edited.CreateAt("thing", {});
			ComponentAccess::Add(edited.scene, entity, body, edited.GetContext());

			if (std::string(motion) != "Static")
				CHECK(edited.Set(entity, "motionType", Enum(motion)).empty());

			CHECK(ComponentAccess::Set(edited.scene, entity, "Transform", "position", DynamicValue::Make(XMFLOAT3{ 4.0f, 5.0f, 6.0f })).empty());

			CHECK(edited.GetBody(entity).body->GetPose().position.y == 5.0f);
			CHECK(ComponentAccess::Get(edited.scene, entity, "Transform", "position")->Get<XMFLOAT3>()->x == 4.0f);
			CheckRoundTrip(edited.scene);
		}
	}
}
