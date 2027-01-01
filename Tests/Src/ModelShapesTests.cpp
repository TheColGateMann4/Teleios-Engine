// collision shapes of imported models, which are made without a GPU
#include "TestApplication.h"

#include "Assets/ModelContent.h"
#include "Physics/PhysicsShape.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/ModelData.h"
#include "Scene/ModelShapes.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>

namespace
{
	using namespace DirectX;

	const std::string duckPath = "Assets/Models/glTF/Duck/glTF/Duck.gltf";
	const std::string helmetPath = "Assets/Models/glTF/DamagedHelmet/glTF/DamagedHelmet.gltf";

	XMFLOAT4X4 ToMatrix(XMFLOAT3 scale, XMFLOAT3 rotation, XMFLOAT3 position)
	{
		XMFLOAT4X4 result;
		XMStoreFloat4x4(&result, XMMatrixScaling(scale.x, scale.y, scale.z) * XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z) * XMMatrixTranslation(position.x, position.y, position.z));

		return result;
	}

	// box with its front faces outside, or inside of it
	MeshData Box(XMFLOAT3 half, XMFLOAT3 center = { 0.0f, 0.0f, 0.0f })
	{
		MeshData mesh;

		for (int i = 0; i < 8; i++)
			mesh.positions.push_back({ center.x + (i & 1 ? half.x : -half.x), center.y + (i & 2 ? half.y : -half.y), center.z + (i & 4 ? half.z : -half.z) });

		const std::uint32_t faces[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };

		for (const auto& face : faces)
			mesh.indices.insert(mesh.indices.end(), { face[0], face[1], face[2], face[0], face[2], face[3] });

		return mesh;
	}

	// horizontal square with its front up
	MeshData Floor(float half, float height)
	{
		MeshData mesh;
		mesh.positions = { { -half, height, -half }, { -half, height, half }, { half, height, half }, { half, height, -half } };
		mesh.indices = { 0, 1, 2, 0, 2, 3 };

		return mesh;
	}

	// root without meshes and one child for each mesh
	ModelData MakeModel(std::vector<MeshData> meshes)
	{
		ModelData model;
		model.meshes = std::move(meshes);
		model.nodes.resize(1);

		for (std::uint32_t i = 0; i < model.meshes.size(); i++)
		{
			ModelNodeData& node = model.nodes.emplace_back();
			node.parent = 0;
			node.meshes = { i };
		}

		return model;
	}

	// nested nodes with rotations and uneven scales, the root has a transform of its own
	ModelData MakeNestedModel()
	{
		ModelData model = MakeModel({ Box({ 1.0f, 0.5f, 2.0f }), Box({ 0.5f, 0.5f, 0.5f }, { 1.0f, 0.0f, 0.0f }), Floor(2.0f, 1.0f) });

		model.nodes[0].transform = ToMatrix({ 2.0f, 3.0f, 0.5f }, { 0.3f, 1.1f, 0.0f }, { 4.0f, 5.0f, 6.0f });
		model.nodes[1].transform = ToMatrix({ 1.0f, 2.0f, 3.0f }, { 0.4f, 0.0f, 0.2f }, { 1.0f, 2.0f, 3.0f });
		model.nodes[2].parent = 1;
		model.nodes[2].transform = ToMatrix({ 0.5f, 1.5f, 1.0f }, { 0.0f, 0.7f, 0.5f }, { -2.0f, 0.0f, 1.0f });
		model.nodes[3].parent = 2;
		model.nodes[3].transform = ToMatrix({ -1.0f, 1.0f, 2.0f }, { 1.0f, 0.2f, 0.0f }, { 0.0f, 3.0f, 0.0f });

		return model;
	}

	// entities which get their transforms the way the ones of a static model do
	std::vector<Entity> AddEntities(TestApplication& application, const ModelData& model, float importScale)
	{
		std::vector<Entity> entities;

		for (const ModelNodeData& node : model.nodes)
		{
			const Entity entity = entities.emplace_back(application.scene.CreateEntity("Node"));
			application.GetTransform(entity).SetFromMatrix(XMLoadFloat4x4(&node.transform), { 0.0f, 0.0f, 0.0f }, importScale);

			if (node.parent != ModelNodeData::noParent)
				application.scene.SetParent(entity, entities[node.parent]);
		}

		application.Step(0.0f);

		return entities;
	}

	// corners of all triangles where the entities draw them
	std::vector<XMFLOAT3> GetDrawnCorners(TestApplication& application, const ModelData& model, float importScale, const std::vector<Entity>& entities)
	{
		std::vector<XMFLOAT3> result;

		for (size_t node = 0; node < model.nodes.size(); node++)
			for (const std::uint32_t mesh : model.nodes[node].meshes)
				for (const std::uint32_t index : model.meshes[mesh].indices)
				{
					const XMVECTOR position = XMVectorScale(XMLoadFloat3(&model.meshes[mesh].positions[index]), importScale);
					XMStoreFloat3(&result.emplace_back(), XMVector3Transform(position, application.GetTransform(entities[node]).GetWorldTransform()));
				}

		return result;
	}

	ModelShapeDescription Describe(ModelShapeType type, float importScale = 1.0f)
	{
		ModelShapeDescription description;
		description.path = "Built.gltf";
		description.importScale = importScale;
		description.type = type;

		return description;
	}

	const PhysicsMeshShape& AsMesh(const std::shared_ptr<const PhysicsShape>& shape)
	{
		REQUIRE(shape->GetType() == PhysicsShapeType::Mesh);

		return static_cast<const PhysicsMeshShape&>(*shape);
	}

	std::unique_ptr<PhysicsBody> AddStatic(TestApplication& application, std::shared_ptr<const PhysicsShape> shape)
	{
		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.motionType = PhysicsMotionType::Static;

		return application.physics->CreateBody(description);
	}

	// height at which a ball of radius 0.25 comes to rest
	float DropBall(TestApplication& application, float x, float z)
	{
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsSphereShape>(0.25f);
		description.motionType = PhysicsMotionType::Dynamic;
		description.position = { x, 4.0f, z };

		const std::unique_ptr<PhysicsBody> ball = application.physics->CreateBody(description);

		for (int i = 0; i < 200; i++)
			application.Step(0.02f);

		return ball->GetPose().position.y;
	}

	// nearest front face along the ray
	std::optional<float> CastDown(const std::vector<XMFLOAT3>& corners, XMFLOAT3 origin)
	{
		std::optional<float> nearest;
		const XMVECTOR start = XMLoadFloat3(&origin);
		const XMVECTOR direction = XMVectorSet(0.0f, -1.0f, 0.0f, 0.0f);

		for (size_t i = 0; i < corners.size(); i += 3)
		{
			const XMVECTOR a = XMLoadFloat3(&corners[i]);
			const XMVECTOR edge1 = XMLoadFloat3(&corners[i + 1]) - a;
			const XMVECTOR edge2 = XMLoadFloat3(&corners[i + 2]) - a;
			const XMVECTOR normal = XMVector3Cross(edge1, edge2);
			const float facing = XMVectorGetX(XMVector3Dot(normal, direction));

			if (facing >= 0.0f)
				continue;

			const float distance = XMVectorGetX(XMVector3Dot(a - start, normal)) / facing;
			const XMVECTOR point = start + XMVectorScale(direction, distance);

			const auto IsInside = [&](XMVECTOR from, XMVECTOR to)
				{
					return XMVectorGetX(XMVector3Dot(XMVector3Cross(to - from, point - from), normal)) >= 0.0f;
				};

			const XMVECTOR b = a + edge1;
			const XMVECTOR c = a + edge2;

			if (distance >= 0.0f && IsInside(a, b) && IsInside(b, c) && IsInside(c, a) && (!nearest || distance < *nearest))
				nearest = distance;
		}

		return nearest;
	}
}

TEST_SUITE("ModelShapes")
{
	TEST_CASE("Vertices are where the entities of the model draw them")
	{
		const ModelData model = MakeNestedModel();

		for (const float importScale : { 1.0f, 0.25f })
		{
			CAPTURE(importScale);

			TestApplication application;
			const std::vector<Entity> entities = AddEntities(application, model, importScale);
			const TransformComponent& root = application.GetTransform(entities.front());

			ModelShapeDescription description = Describe(ModelShapeType::Mesh, importScale);
			description.rootScale = root.GetScale();

			const std::shared_ptr<const PhysicsShape> shape = ModelShapes::Build(model, description);
			const PhysicsMeshShape& mesh = AsMesh(shape);

			// a body takes position and rotation from the root
			const XMMATRIX body = XMMatrixRotationQuaternion(root.GetQuaternionRotation()) * XMMatrixTranslation(root.GetPosition().x, root.GetPosition().y, root.GetPosition().z);
			const std::vector<XMFLOAT3> drawn = GetDrawnCorners(application, model, importScale, entities);

			REQUIRE(mesh.GetIndices().size() == drawn.size());

			// triangles of mirrored nodes have two corners swapped
			for (size_t i = 0; i < drawn.size(); i += 3)
				for (size_t corner = 0; corner < 3; corner++)
				{
					XMFLOAT3 position;
					XMStoreFloat3(&position, XMVector3Transform(XMLoadFloat3(&mesh.GetVertices()[mesh.GetIndices()[i + corner]]), body));

					const auto first = drawn.begin() + static_cast<std::ptrdiff_t>(i);

					const bool isFound = std::any_of(first, first + 3, [&position](const XMFLOAT3& other)
						{
							return XMVectorGetX(XMVector3Length(XMLoadFloat3(&position) - XMLoadFloat3(&other))) < 1.0e-3f;
						});

					CHECK(isFound);
				}

			// without an entity the scale of the file is the same
			description.rootScale.reset();
			const std::shared_ptr<const PhysicsShape> server = ModelShapes::Build(model, description);
			CHECK(std::memcmp(AsMesh(server).GetVertices().data(), mesh.GetVertices().data(), mesh.GetVertices().size() * sizeof(XMFLOAT3)) == 0);
			CHECK(AsMesh(server).GetIndices() == mesh.GetIndices());
		}
	}

	TEST_CASE("Nodes of animated models are in the rest pose below a root of their own")
	{
		ModelData model = MakeModel({ Box({ 0.5f, 0.5f, 0.5f }) });
		model.nodes[0].transform = ToMatrix({ 2.0f, 2.0f, 2.0f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f });
		model.nodes[1].transform = ToMatrix({ 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 3.0f, 0.0f });

		auto animations = std::make_shared<AnimationSet>();
		animations->skeleton = Skeleton({
			{ "root", Joint::none, { { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 2.0f, 2.0f, 2.0f } } },
			{ "child", 0, { { 0.0f, 3.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 1.0f, 1.0f, 1.0f } } } });
		model.animations = animations;

		CHECK(ModelShapes::GetFileRootScale(model).x == 1.0f);

		const std::shared_ptr<const PhysicsShape> shape = ModelShapes::Build(model, Describe(ModelShapeType::Mesh, 0.5f));
		const std::vector<XMFLOAT3>& vertices = AsMesh(shape).GetVertices();

		const auto [low, high] = std::minmax_element(vertices.begin(), vertices.end(), [](const XMFLOAT3& a, const XMFLOAT3& b) { return a.y < b.y; });

		// half of the size scaled by the root node, around 0.5 * 3 * 2
		CHECK(low->y == doctest::Approx(2.5f));
		CHECK(high->y == doctest::Approx(3.5f));
	}

	TEST_CASE("Triangles of a mirrored node still face outwards")
	{
		ModelData model = MakeModel({ Box({ 1.0f, 1.0f, 1.0f }) });
		model.nodes[1].transform = ToMatrix({ -1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f });

		TestApplication application;
		const std::unique_ptr<PhysicsBody> body = AddStatic(application, ModelShapes::Build(model, Describe(ModelShapeType::Mesh)));
		application.Step(0.0f);

		const auto hit = application.physics->Raycast({ 0.2f, 0.3f, -5.0f }, { 0.0f, 0.0f, 1.0f }, 10.0f);
		REQUIRE(hit.has_value());
		CHECK(hit->distance == doctest::Approx(4.0f));

		CHECK_FALSE(application.physics->Raycast({ 0.2f, 0.3f, 0.0f }, { 0.0f, 0.0f, 1.0f }, 10.0f).has_value());
	}

	TEST_CASE("All types of shapes collide")
	{
		const ModelData model = MakeModel({ Box({ 1.0f, 0.5f, 1.0f }, { -2.0f, 0.0f, 0.0f }), Box({ 1.0f, 0.5f, 1.0f }, { 2.0f, 0.0f, 0.0f }) });

		for (const ModelShapeType type : { ModelShapeType::Mesh, ModelShapeType::Convex, ModelShapeType::ConvexParts })
		{
			CAPTURE(static_cast<int>(type));

			TestApplication application;
			const std::unique_ptr<PhysicsBody> body = AddStatic(application, ModelShapes::Build(model, Describe(type)));
			application.Step(0.0f);

			const auto hit = application.physics->Raycast({ 2.0f, 3.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f);
			REQUIRE(hit.has_value());
			CHECK(hit->distance == doctest::Approx(2.5f).epsilon(0.01));

			// only one hull around everything closes the gap
			CHECK(application.physics->Raycast({ 0.0f, 3.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f).has_value() == (type == ModelShapeType::Convex));

			CHECK(DropBall(application, 2.0f, 0.3f) == doctest::Approx(0.75f).epsilon(0.05));
		}
	}

	TEST_CASE("Flat parts get a thickness behind their front")
	{
		// a floor, a thin plate which already has a volume, and a box
		const ModelData model = MakeModel({ Floor(50.0f, 0.0f), Box({ 20.0f, 0.0001f, 20.0f }, { 0.0f, -3.0f, 0.0f }), Box({ 0.5f, 0.5f, 0.5f }, { 8.0f, 0.5f, 0.0f }) });

		TestApplication application;
		const std::unique_ptr<PhysicsBody> body = AddStatic(application, ModelShapes::Build(model, Describe(ModelShapeType::ConvexParts)));
		application.Step(0.0f);

		const auto hit = application.physics->Raycast({ 1.0f, 3.0f, 2.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f);
		REQUIRE(hit.has_value());
		CHECK(hit->distance == doctest::Approx(3.0f).epsilon(0.001));

		CHECK(DropBall(application, 1.0f, 2.0f) == doctest::Approx(0.25f).epsilon(0.05));

		const ModelData flat = MakeModel({ Floor(2.0f, 0.0f) });
		CHECK_THROWS_WITH(ModelShapes::Build(flat, Describe(ModelShapeType::Convex)), doctest::Contains("Built.gltf"));
		CHECK(ModelShapes::Build(flat, Describe(ModelShapeType::Mesh)) != nullptr);
		CHECK(ModelShapes::Build(flat, Describe(ModelShapeType::ConvexParts)) != nullptr);
	}

	TEST_CASE("Triangles without area are left out")
	{
		MeshData mesh = Floor(1.0f, 0.0f);
		mesh.positions.push_back(mesh.positions.front());
		mesh.positions.push_back({ 7.0f, 7.0f, 7.0f });
		mesh.indices.insert(mesh.indices.end(), { 1, 1, 5, 0, 4, 5 });

		const std::shared_ptr<const PhysicsShape> shape = ModelShapes::Build(MakeModel({ mesh }), Describe(ModelShapeType::Mesh));
		CHECK(AsMesh(shape).GetIndices().size() == 6);
		CHECK(AsMesh(shape).GetVertices().size() == 4);

		// a line of distinct points has no area either, it is left out of the hulls
		MeshData line;
		line.positions = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 2.0f, 0.0f, 0.0f } };
		line.indices = { 0, 1, 2 };

		const std::shared_ptr<const PhysicsShape> parts = ModelShapes::Build(MakeModel({ line, Box({ 1.0f, 1.0f, 1.0f }) }), Describe(ModelShapeType::ConvexParts));
		CHECK(static_cast<const PhysicsCompoundShape&>(*parts).GetParts().size() == 1);

		CHECK_THROWS_WITH(ModelShapes::Build(MakeModel({ line }), Describe(ModelShapeType::ConvexParts)), doctest::Contains("Built.gltf"));
	}

	TEST_CASE("Models without triangles and skinned ones are refused")
	{
		for (const ModelShapeType type : { ModelShapeType::Mesh, ModelShapeType::Convex, ModelShapeType::ConvexParts })
		{
			CHECK_THROWS_WITH(ModelShapes::Build(MakeModel({ MeshData() }), Describe(type)), doctest::Contains("Built.gltf"));

			ModelData skinned = MakeModel({ Box({ 1.0f, 1.0f, 1.0f }) });
			skinned.skins[1] = {};
			CHECK_THROWS_WITH(ModelShapes::Build(skinned, Describe(type)), doctest::Contains("capsule"));
		}

		TestApplication application;
		const Entity entity = application.scene.CreateEntity("Empty");
		CHECK_THROWS_WITH(ModelShapes::GetShared(application.scene.GetRegistry(), entity, ModelShapeType::Mesh), doctest::Contains("ModelComponent"));
	}

	TEST_CASE("Shapes are shared while someone holds them")
	{
		ModelShapeDescription description;
		description.path = duckPath;
		description.importScale = 0.5f;

		std::shared_ptr<const PhysicsShape> shape = ModelShapes::GetShared(description);

		ModelShapeDescription other = description;
		other.path = "assets\\models\\gltf\\duck\\.\\gltf\\DUCK.gltf";
		CHECK(ModelShapes::GetShared(other) == shape);

		// the scale of the file, given or not
		const XMFLOAT3 fileScale = ModelShapes::GetFileRootScale(ModelContent::Load(duckPath));
		other.rootScale = fileScale;
		CHECK(ModelShapes::GetShared(other) == shape);

		TestApplication application;
		const Entity root = application.scene.CreateEntity("Duck");
		ModelComponent& component = application.scene.GetRegistry().Add<ModelComponent>(root);
		component.filePath = duckPath;
		component.importScale = 0.5f;
		application.GetTransform(root).SetScale(fileScale);
		CHECK(ModelShapes::GetShared(application.scene.GetRegistry(), root, ModelShapeType::Mesh) == shape);

		other.rootScale = XMFLOAT3{ 2.0f, 2.0f, 2.0f };
		CHECK(ModelShapes::GetShared(other) != shape);

		other = description;
		other.importScale = 1.0f;
		CHECK(ModelShapes::GetShared(other) != shape);

		other = description;
		other.type = ModelShapeType::Convex;
		CHECK(ModelShapes::GetShared(other) != shape);

		const std::optional<ModelShapeDescription> found = ModelShapes::FindDescription(*shape);
		REQUIRE(found.has_value());
		CHECK(found->path == duckPath);
		CHECK(found->importScale == 0.5f);
		CHECK(found->type == ModelShapeType::Mesh);
		REQUIRE(found->rootScale.has_value());
		CHECK(found->rootScale->x == fileScale.x);
		CHECK_FALSE(ModelShapes::FindDescription(PhysicsSphereShape(1.0f)).has_value());

		const std::weak_ptr<const PhysicsShape> released = shape;
		shape.reset();
		CHECK(released.expired());

		shape = ModelShapes::GetShared(description);
		CHECK(ModelShapes::FindDescription(*shape).has_value());
	}

	TEST_CASE("The same description gives identical triangles")
	{
		ModelShapeDescription description = Describe(ModelShapeType::Mesh, 0.3f);
		description.path = helmetPath;

		const std::shared_ptr<const PhysicsShape> first = ModelShapes::Build(ModelContent::Load(helmetPath), description);
		const std::shared_ptr<const PhysicsShape> second = ModelShapes::Build(ModelContent::Load(helmetPath), description);

		const std::vector<XMFLOAT3>& vertices = AsMesh(first).GetVertices();
		REQUIRE(AsMesh(second).GetVertices().size() == vertices.size());
		CHECK(std::memcmp(AsMesh(second).GetVertices().data(), vertices.data(), vertices.size() * sizeof(XMFLOAT3)) == 0);
		CHECK(AsMesh(second).GetIndices() == AsMesh(first).GetIndices());
	}

	TEST_CASE("Rays hit imported models where their triangles are")
	{
		for (const std::string& path : { duckPath, helmetPath })
		{
			CAPTURE(path);

			const ModelData model = ModelContent::Load(path);

			TestApplication application;
			const std::vector<Entity> entities = AddEntities(application, model, 1.0f);

			const TransformComponent& root = application.GetTransform(entities.front());
			const std::vector<XMFLOAT3> corners = GetDrawnCorners(application, model, 1.0f, entities);

			PhysicsBodyDescription bodyDescription;
			ModelShapeDescription description;
			description.path = path;
			bodyDescription.shape = ModelShapes::GetShared(description);
			bodyDescription.motionType = PhysicsMotionType::Static;
			bodyDescription.position = root.GetPosition();
			XMStoreFloat4(&bodyDescription.rotation, root.GetQuaternionRotation());

			const std::unique_ptr<PhysicsBody> body = application.physics->CreateBody(bodyDescription);
			application.Step(0.0f);

			XMVECTOR low = XMLoadFloat3(&corners.front());
			XMVECTOR high = low;

			for (const XMFLOAT3& corner : corners)
			{
				low = XMVectorMin(low, XMLoadFloat3(&corner));
				high = XMVectorMax(high, XMLoadFloat3(&corner));
			}

			XMFLOAT3 minimum, size;
			XMStoreFloat3(&minimum, low);
			XMStoreFloat3(&size, high - low);

			int hits = 0;
			int wrong = 0;

			for (int x = 0; x < 10; x++)
				for (int z = 0; z < 10; z++)
				{
					const XMFLOAT3 origin = { minimum.x + size.x * (static_cast<float>(x) + 0.513f) / 10.0f, minimum.y + size.y * 2.0f, minimum.z + size.z * (static_cast<float>(z) + 0.487f) / 10.0f };

					const std::optional<float> expected = CastDown(corners, origin);
					const auto hit = application.physics->Raycast(origin, { 0.0f, -1.0f, 0.0f }, size.y * 3.0f);

					hits += expected.has_value();

					// welding may move an edge by a millimetre
					if (expected.has_value() != hit.has_value() || (hit && std::abs(hit->distance - *expected) > 0.005f))
						wrong++;
				}

			CHECK(hits > 30);
			CHECK(wrong <= 1);
		}
	}
}
