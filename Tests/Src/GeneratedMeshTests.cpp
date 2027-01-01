// meshes made in code: validation, normals and tangents, physics and audio geometry, and scene files
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "HeadlessApplication.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/EntityFactory.h"
#include "Scene/MeshGeometry.h"
#include "Scene/Prefab.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/MeshSourceComponent.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <limits>

namespace
{
	// a square of 2 by 2 in the ground, seen from above, with neither normals nor tangents
	MeshGeometryDescription MakeSquare()
	{
		MeshGeometryDescription description;
		description.vertices =
		{
			{ .position = { -1.0f, 0.0f, 1.0f }, .textureCoords = { 0.0f, 0.0f } },
			{ .position = { 1.0f, 0.0f, 1.0f }, .textureCoords = { 1.0f, 0.0f } },
			{ .position = { 1.0f, 0.0f, -1.0f }, .textureCoords = { 1.0f, 1.0f } },
			{ .position = { -1.0f, 0.0f, -1.0f }, .textureCoords = { 0.0f, 1.0f } }
		};
		description.indices = { 0, 1, 2, 0, 2, 3 };

		return description;
	}

	void CheckNear(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT3& expected)
	{
		CHECK(value.x == doctest::Approx(expected.x));
		CHECK(value.y == doctest::Approx(expected.y));
		CHECK(value.z == doctest::Approx(expected.z));
	}

	bool Mentions(const std::string& text, const char* part)
	{
		return text.find(part) != std::string::npos;
	}

	const MeshSource& GetSource(Scene& scene, const std::string& name)
	{
		const Entity entity = scene.FindEntity(name);
		REQUIRE_FALSE(entity.IsNull());

		return scene.GetRegistry().Get<MeshSourceComponent>(entity).meshes.at(0);
	}

	// two entities which share one geometry, and one with another
	void Fill(Scene& scene)
	{
		const std::shared_ptr<const MeshGeometry> square = MeshGeometry::Create(MakeSquare());

		MeshGeometryDescription colored = MakeSquare();
		colored.colors = { { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } };

		EntityFactory::CreateMesh(scene, "paint", square, { 0.0f, 0.0f, 0.0f }, EntityFactory::noRotation, "first");
		EntityFactory::CreateMesh(scene, "paint", square, { 3.0f, 0.0f, 0.0f }, EntityFactory::noRotation, "second");
		EntityFactory::CreateMesh(scene, "paint", MeshGeometry::Create(std::move(colored)), { 6.0f, 0.0f, 0.0f }, EntityFactory::noRotation, "colored");
	}
}

TEST_CASE("A mesh description which can't be used is refused with a reason")
{
	CHECK(MeshGeometry::FindProblem(MakeSquare()).empty());

	MeshGeometryDescription description = MakeSquare();
	description.indices[4] = 4;
	CHECK(Mentions(MeshGeometry::FindProblem(description), "uses vertex 4"));
	CHECK_THROWS_AS(MeshGeometry::Create(description), ErrorHandler::InternalException);
	CHECK_THROWS_AS(MeshGeometry::ComputeMissingNormals(description), ErrorHandler::InternalException);

	description = MakeSquare();
	description.indices.clear();
	CHECK(Mentions(MeshGeometry::FindProblem(description), "no triangles"));
	CHECK_THROWS_AS(MeshGeometry::Create(description), ErrorHandler::InternalException);

	description = MakeSquare();
	description.indices.pop_back();
	CHECK(Mentions(MeshGeometry::FindProblem(description), "not a number of triangles"));

	description = MakeSquare();
	description.vertices[2].position.y = std::numeric_limits<float>::quiet_NaN();
	CHECK(Mentions(MeshGeometry::FindProblem(description), "Vertex 2"));

	description = MakeSquare();
	description.vertices[1].textureCoords.x = std::numeric_limits<float>::infinity();
	CHECK(Mentions(MeshGeometry::FindProblem(description), "not finite"));

	description = MakeSquare();
	description.colors.resize(3);
	CHECK(Mentions(MeshGeometry::FindProblem(description), "3 colors"));
}

TEST_CASE("Missing normals and tangents of a mesh are computed, given ones stay")
{
	MeshGeometryDescription description = MakeSquare();
	description.vertices[3].normal = { 1.0f, 0.0f, 0.0f };

	const std::shared_ptr<const MeshGeometry> geometry = MeshGeometry::Create(description);
	const std::vector<MeshVertex>& vertices = geometry->GetVertices();

	for (size_t i = 0; i < 3; i++)
	{
		CheckNear(vertices[i].normal, { 0.0f, 1.0f, 0.0f });
		CheckNear(vertices[i].tangent, { 1.0f, 0.0f, 0.0f }); // u grows towards +X
		CheckNear(vertices[i].bitangent, { 0.0f, 0.0f, -1.0f }); // v towards -Z
	}

	CheckNear(vertices[3].normal, { 1.0f, 0.0f, 0.0f });

	CheckNear(geometry->GetBoundingBox().min, { -1.0f, 0.0f, -1.0f });
	CheckNear(geometry->GetBoundingBox().max, { 1.0f, 0.0f, 1.0f });

	// mirrored texture coordinates turn the bitangent around
	MeshGeometryDescription mirrored = MakeSquare();

	for (MeshVertex& vertex : mirrored.vertices)
		vertex.textureCoords.y = 1.0f - vertex.textureCoords.y;

	CheckNear(MeshGeometry::Create(mirrored)->GetVertices()[0].bitangent, { 0.0f, 0.0f, 1.0f });

	// without texture coordinates and with vertices which no triangle gives a direction, nothing is left zero
	MeshGeometryDescription flat = MakeSquare();

	for (MeshVertex& vertex : flat.vertices)
		vertex.textureCoords = {};

	flat.vertices.push_back({});

	for (const MeshVertex& vertex : MeshGeometry::Create(flat)->GetVertices())
	{
		CHECK(std::hypot(vertex.normal.x, vertex.normal.y, vertex.normal.z) == doctest::Approx(1.0f));
		CHECK(std::hypot(vertex.tangent.x, vertex.tangent.y, vertex.tangent.z) == doctest::Approx(1.0f));
		CHECK(std::hypot(vertex.bitangent.x, vertex.bitangent.y, vertex.bitangent.z) == doctest::Approx(1.0f));
	}
}

TEST_CASE("Each mesh geometry has buffers of its own")
{
	const std::string first = MeshGeometry::Create(MakeSquare())->GetBufferName();

	CHECK(first != MeshGeometry::Create(MakeSquare())->GetBufferName());
}

TEST_CASE("Physics shapes and audio geometry are made from a mesh geometry")
{
	const std::shared_ptr<const MeshGeometry> geometry = MeshGeometry::Create(MakeSquare());

	CHECK(geometry->GetPhysicsShape(false)->GetType() == PhysicsShapeType::Mesh);
	CHECK(geometry->GetPhysicsShape(true)->GetType() == PhysicsShapeType::Convex);

	const AudioMeshDescription audioMesh = geometry->GetAudioMesh(AudioMaterial::Concrete());

	CHECK(audioMesh.vertices.size() == 4);
	CHECK(audioMesh.indices.size() == 6);

	// the front side is the one which physics and rays find
	const std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
	Scene scene;

	PhysicsBodyDescription body;
	body.shape = geometry->GetPhysicsShape(false);
	body.motionType = PhysicsMotionType::Static;
	scene.AddPhysicsBody(scene.CreateEntity("ground"), *physics, body);
	physics->Update(1.0f / 30.0f);

	CHECK(physics->Raycast({ 0.2f, 1.0f, 0.3f }, { 0.0f, -1.0f, 0.0f }, 2.0f).has_value());
	CHECK_FALSE(physics->Raycast({ 0.2f, -1.0f, 0.3f }, { 0.0f, 1.0f, 0.0f }, 2.0f).has_value());
}

TEST_CASE("Mesh geometry is saved once and shared again after loading")
{
	Scene scene;
	Fill(scene);

	const SceneSaveResult saved = SceneFile::Save(scene);
	CHECK(saved.issues.empty());
	CHECK(SceneFile::CheckContent(saved.data));

	// three entities, two geometries
	size_t single = 0;

	{
		Scene one;
		EntityFactory::CreateMesh(one, "paint", MeshGeometry::Create(MakeSquare()), {});
		single = SceneFile::Save(one).data.size();
	}

	CHECK(saved.data.size() < single * 3);

	Scene loaded;
	CHECK(SceneFile::Load(loaded, saved.data).issues.empty());

	const MeshSource& first = GetSource(loaded, "first");
	const MeshSource& colored = GetSource(loaded, "colored");

	REQUIRE(first.type == MeshSourceType::Generated);
	REQUIRE(first.geometry != nullptr);
	CHECK(first.geometry == GetSource(loaded, "second").geometry);
	CHECK(first.geometry != colored.geometry);
	CHECK(first.geometry->GetVertices().size() == 4);
	CHECK_FALSE(first.geometry->HasColors());
	REQUIRE(colored.geometry != nullptr);
	CHECK(colored.geometry->GetColors().size() == 4);
	CHECK((SceneFile::Save(loaded).data == saved.data));

	// prefabs share the geometry between their instances
	const PrefabCreateResult prefab = Prefab::CreateFromEntity(scene, scene.FindEntity("first"));
	CHECK(prefab.issues.empty());

	Scene target;
	const PrefabInstance a = prefab.prefab->Instantiate(target);
	const PrefabInstance b = prefab.prefab->Instantiate(target);
	const Registry& registry = target.GetRegistry();

	CHECK(registry.Get<MeshSourceComponent>(a.root).meshes[0].geometry == registry.Get<MeshSourceComponent>(b.root).meshes[0].geometry);
	CHECK(registry.Get<MeshSourceComponent>(a.root).meshes[0].geometry != nullptr);
}

TEST_CASE("The mesh of an entity can be replaced without Graphics")
{
	Scene scene;
	const Entity entity = EntityFactory::CreateMesh(scene, "paint", MeshGeometry::Create(MakeSquare()), {});
	const std::shared_ptr<const MeshGeometry> other = MeshGeometry::Create(MakeSquare());

	EntityFactory::SetMesh(scene, entity, other);
	CHECK(scene.GetRegistry().Get<MeshSourceComponent>(entity).meshes[0].geometry == other);

	CHECK_THROWS(EntityFactory::SetMesh(scene, entity, nullptr));
	CHECK_THROWS(EntityFactory::SetMesh(scene, scene.CreateEntity("empty"), other));
	CHECK_THROWS(EntityFactory::CreateMesh(scene, "paint", nullptr, {}));

	scene.DestroyEntity(entity);
	CHECK_THROWS(EntityFactory::SetMesh(scene, entity, other));
}

TEST_CASE("Damaged mesh geometry of a scene is refused, not a crash")
{
	Scene scene;
	EntityFactory::CreateMesh(scene, "paint", MeshGeometry::Create(MakeSquare()), {}, EntityFactory::noRotation, "first");

	const std::vector<std::byte> data = SceneFile::Save(scene).data;

	// the x of the first vertex is the only -1 of the file which is followed by 0 and 1
	const float position[3] = { -1.0f, 0.0f, 1.0f };
	size_t found = 0;

	for (size_t i = 0; i + sizeof(position) <= data.size(); i++)
		if (std::memcmp(&data[i], position, sizeof(position)) == 0)
		{
			found = i;
			break;
		}

	REQUIRE(found != 0);

	{
		std::vector<std::byte> damaged = data;
		const float value = std::numeric_limits<float>::quiet_NaN();
		std::memcpy(&damaged[found], &value, sizeof(value));

		Scene loaded;
		const SceneLoadResult result = SceneFile::Load(loaded, damaged);

		REQUIRE(result.issues.size() == 1);
		CHECK(Mentions(result.issues[0], "not finite"));
		CHECK(GetSource(loaded, "first").geometry == nullptr);
	}

	// cut off anywhere
	for (size_t size = found - 16; size < data.size(); size += 7)
	{
		Scene loaded;
		CHECK_THROWS(SceneFile::Load(loaded, std::span(data).first(size)));
	}

	// any byte of the geometry changed: loaded or refused
	for (size_t i = found - 16; i < data.size(); i += 3)
	{
		std::vector<std::byte> damaged = data;
		damaged[i] ^= std::byte{ 0xff };

		Scene loaded;

		try
		{
			static_cast<void>(SceneFile::Load(loaded, damaged));
		}
		// also InternalException
		catch (const ErrorHandler::Exception&)
		{
		}
	}
}
