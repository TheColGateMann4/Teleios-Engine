// FBX import. The files are small ASCII FBX texts written by the tests. None of it needs a GPU
#include "Importer/AnimationImporter.h"
#include "Animation/AnimationPose.h"
#include "Error/ErrorHandler.h"
#include "Importer/FbxImporter.h"
#include "Importer/ModelReader.h"

#include <doctest/doctest.h>

#include <assimp/scene.h>
#include <assimp/material.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <crtdbg.h>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace
{
	struct TemporaryFolder
	{
		std::filesystem::path path;

		TemporaryFolder()
		{
			static std::atomic<unsigned int> counter = 0;

			path = std::filesystem::temp_directory_path() /
				("TeleiosFbx_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));

			std::filesystem::create_directories(path);
		}

		TemporaryFolder(const TemporaryFolder&) = delete;
		TemporaryFolder& operator=(const TemporaryFolder&) = delete;

		~TemporaryFolder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}

		std::string Write(const std::string& name, const std::string& content) const
		{
			const std::filesystem::path file = path / name;

			std::filesystem::create_directories(file.parent_path());
			std::ofstream(file, std::ios::binary) << content;

			return file.string();
		}
	};

	struct Vec
	{
		float x = 0.0f, y = 0.0f, z = 0.0f;
	};

	Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	Vec operator*(Vec a, float s) { return { a.x * s, a.y * s, a.z * s }; }
	Vec Cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	Vec ToVec(const aiVector3D& value) { return { value.x, value.y, value.z }; }

	bool IsNear(Vec a, Vec b, float tolerance = 1e-3f)
	{
		return std::abs(a.x - b.x) < tolerance && std::abs(a.y - b.y) < tolerance && std::abs(a.z - b.z) < tolerance;
	}

	// ---- writing of ASCII FBX ----

	std::string Array(const std::string& name, const std::vector<double>& values)
	{
		std::string result = name + ": *" + std::to_string(values.size()) + " {\n a: ";

		for (size_t i = 0; i < values.size(); i++)
			result += (i == 0 ? "" : ",") + std::to_string(values[i]);

		return result + "\n }\n";
	}

	void Append(std::vector<double>& values, Vec value)
	{
		values.insert(values.end(), { value.x, value.y, value.z });
	}

	// right handed: up is Y (1) or Z (2), with the given size of one unit in centimetres
	std::string Document(int upAxis, double unit, const std::string& objects, const std::string& connections)
	{
		return "; FBX 7.4.0 project file\n"
			"FBXHeaderExtension:  {\n FBXHeaderVersion: 1003\n FBXVersion: 7400\n}\n"
			"GlobalSettings:  {\n Version: 1000\n Properties70:  {\n"
			" P: \"UpAxis\", \"int\", \"Integer\", \"\"," + std::to_string(upAxis) + "\n"
			" P: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
			" P: \"FrontAxis\", \"int\", \"Integer\", \"\"," + std::to_string(upAxis == 2 ? 1 : 2) + "\n"
			" P: \"FrontAxisSign\", \"int\", \"Integer\", \"\"," + std::to_string(upAxis == 2 ? -1 : 1) + "\n"
			" P: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n"
			" P: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
			" P: \"UnitScaleFactor\", \"double\", \"Number\", \"\"," + std::to_string(unit) + "\n"
			" }\n}\n"
			"Objects:  {\n" + objects + "}\nConnections:  {\n" + connections + "}\n";
	}

	std::string Connect(int child, int parent)
	{
		return " C: \"OO\"," + std::to_string(child) + "," + std::to_string(parent) + "\n";
	}

	std::string ConnectProperty(int child, int parent, const std::string& property)
	{
		return " C: \"OP\"," + std::to_string(child) + "," + std::to_string(parent) + ", \"" + property + "\"\n";
	}

	std::string Model(int id, const std::string& name, const std::string& type, Vec translation)
	{
		return " Model: " + std::to_string(id) + ", \"Model::" + name + "\", \"" + type + "\" {\n  Properties70:  {\n"
			"   P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\"," + std::to_string(translation.x) + "," +
			std::to_string(translation.y) + "," + std::to_string(translation.z) + "\n  }\n }\n";
	}

	std::string Material(int id, const std::string& name, Vec color)
	{
		return " Material: " + std::to_string(id) + ", \"Material::" + name + "\", \"\" {\n  ShadingModel: \"phong\"\n  Properties70:  {\n"
			"   P: \"DiffuseColor\", \"Color\", \"\", \"A\"," + std::to_string(color.x) + "," + std::to_string(color.y) + "," + std::to_string(color.z) + "\n"
			"  }\n }\n";
	}

	std::string Texture(int id, const std::string& absolute, const std::string& relative)
	{
		return " Texture: " + std::to_string(id) + ", \"Texture::t" + std::to_string(id) + "\", \"\" {\n  Type: \"TextureVideoClip\"\n"
			"  FileName: \"" + absolute + "\"\n  RelativeFilename: \"" + relative + "\"\n }\n";
	}

	std::string Layer(const std::string& element, const std::string& arrays, const char* mapping = "ByPolygonVertex", const char* reference = "Direct")
	{
		return "  " + element + ": 0 {\n   MappingInformationType: \"" + mapping + "\"\n   ReferenceInformationType: \"" + reference + "\"\n" + arrays + "  }\n";
	}

	std::string Geometry(int id, const std::vector<double>& positions, const std::vector<double>& indices, const std::string& layers)
	{
		std::string result = " Geometry: " + std::to_string(id) + ", \"Geometry::\", \"Mesh\" {\n" + Array("Vertices", positions) +
			Array("PolygonVertexIndex", indices) + layers + "  Layer: 0 {\n";

		for (const char* type : { "LayerElementNormal", "LayerElementUV", "LayerElementMaterial", "LayerElementTangent", "LayerElementBinormal" })
			if (layers.find(type) != std::string::npos)
				result += std::string("   LayerElement:  {\n    Type: \"") + type + "\"\n    TypedIndex: 0\n   }\n";

		return result + "  }\n }\n";
	}

	// ---- cube of 100 units with the centre at the origin ----

	struct Face
	{
		Vec normal, up;

		// to the right of a viewer who looks at the face, in the right handed space of the file
		Vec Right() const { return Cross(up, normal); }
	};

	const std::array<Face, 6> faces = { {
		{ { 1, 0, 0 }, { 0, 0, 1 } }, { { -1, 0, 0 }, { 0, 0, 1 } },
		{ { 0, 1, 0 }, { 0, 0, 1 } }, { { 0, -1, 0 }, { 0, 0, 1 } },
		{ { 0, 0, 1 }, { 0, 1, 0 } }, { { 0, 0, -1 }, { 0, 1, 0 } } } };

	// counter clockwise seen from outside, texture coordinates with v up
	constexpr float corners[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };

	Vec CornerPosition(const Face& face, int corner)
	{
		return (face.normal + face.Right() * (corners[corner][0] * 2 - 1) + face.up * (corners[corner][1] * 2 - 1)) * 50.0f;
	}

	std::string CubeGeometry(int id, bool hasTextureCoords, bool hasTangents, int materialCount)
	{
		std::vector<double> positions, indices, normals, uvs, tangents, binormals, materials;

		for (size_t i = 0; i < faces.size(); i++)
		{
			for (int corner = 0; corner < 4; corner++)
			{
				const int index = static_cast<int>(i) * 4 + corner;

				Append(positions, CornerPosition(faces[i], corner));
				Append(normals, faces[i].normal);
				Append(tangents, faces[i].Right());
				Append(binormals, faces[i].up);
				uvs.insert(uvs.end(), { corners[corner][0], corners[corner][1] });
				indices.push_back(corner == 3 ? -(index + 1) : index);
			}

			if (materialCount > 0)
				materials.push_back(static_cast<double>(i % materialCount));
		}

		std::string layers = Layer("LayerElementNormal", Array("Normals", normals));

		if (hasTextureCoords)
			layers += Layer("LayerElementUV", Array("UV", uvs));

		if (hasTangents)
			layers += Layer("LayerElementTangent", Array("Tangents", tangents)) + Layer("LayerElementBinormal", Array("Binormals", binormals));

		if (materialCount > 0)
			layers += Layer("LayerElementMaterial", Array("Materials", materials), "ByPolygon", "IndexToDirect");

		return Geometry(id, positions, indices, layers);
	}

	// Z up, centimetres, a mesh below a node which is moved by 1 m, 2 m and 3 m
	std::string Cube(bool hasTangents = false)
	{
		return Document(2, 1.0,
			Model(200, "parent", "Null", { 100, 200, 300 }) + Model(201, "cube", "Mesh", {}) + CubeGeometry(100, true, hasTangents, 1) +
			Material(300, "red", { 1, 0, 0 }),
			Connect(200, 0) + Connect(201, 200) + Connect(100, 201) + Connect(300, 201));
	}

	// the axes of the file in the space of the engine, for Z up files
	Vec FromZUp(Vec value)
	{
		return { value.x, value.z, value.y };
	}

	const aiNode& FindNode(const aiScene& scene, const char* name)
	{
		const aiNode* node = scene.mRootNode->FindNode(name);
		REQUIRE(node != nullptr);

		return *node;
	}

	aiMatrix4x4 GetWorld(const aiNode& node)
	{
		aiMatrix4x4 result = node.mTransformation;

		for (const aiNode* parent = node.mParent; parent != nullptr; parent = parent->mParent)
			result = parent->mTransformation * result;

		return result;
	}

	struct WorldVertex
	{
		Vec position, normal, tangent, bitangent;
		float u = 0.0f, v = 0.0f;
	};

	std::vector<WorldVertex> GetWorldVertices(const aiMesh& mesh, const aiMatrix4x4& world)
	{
		const aiMatrix3x3 rotation(world);
		std::vector<WorldVertex> result(mesh.mNumVertices);

		for (unsigned int i = 0; i < mesh.mNumVertices; i++)
		{
			result[i].position = ToVec(world * mesh.mVertices[i]);
			result[i].normal = ToVec(rotation * mesh.mNormals[i]);

			if (mesh.HasTangentsAndBitangents())
			{
				result[i].tangent = ToVec(rotation * mesh.mTangents[i]);
				result[i].bitangent = ToVec(rotation * mesh.mBitangents[i]);
			}

			if (mesh.HasTextureCoords(0))
			{
				result[i].u = mesh.mTextureCoords[0][i].x;
				result[i].v = mesh.mTextureCoords[0][i].y;
			}
		}

		return result;
	}

	// front faces are clockwise in the left handed space, so this cross product points out of the face
	bool IsFrontFacing(const aiMesh& mesh, const std::vector<WorldVertex>& vertices)
	{
		for (unsigned int i = 0; i < mesh.mNumFaces; i++)
		{
			const unsigned int* index = mesh.mFaces[i].mIndices;
			const WorldVertex& a = vertices[index[0]];
			const Vec normal = Cross(vertices[index[1]].position + a.position * -1.0f, vertices[index[2]].position + a.position * -1.0f);

			if (mesh.mFaces[i].mNumIndices != 3 || Dot(normal, a.normal) <= 0.0f)
				return false;
		}

		return true;
	}

	const WorldVertex* Find(const std::vector<WorldVertex>& vertices, Vec position, Vec normal)
	{
		for (const WorldVertex& vertex : vertices)
			if (IsNear(vertex.position, position) && IsNear(vertex.normal, normal))
				return &vertex;

		return nullptr;
	}

	void CheckCube(const aiScene& scene)
	{
		REQUIRE(scene.mNumMeshes == 1);
		const aiMesh& mesh = *scene.mMeshes[0];
		const std::vector<WorldVertex> vertices = GetWorldVertices(mesh, GetWorld(FindNode(scene, "cube")));

		CHECK(mesh.mNumVertices == 24);
		CHECK(mesh.mNumFaces == 12);
		CHECK(mesh.mPrimitiveTypes == aiPrimitiveType_TRIANGLE);
		CHECK(IsFrontFacing(mesh, vertices));

		const Vec offset = { 1.0f, 3.0f, 2.0f };

		for (const Face& face : faces)
			for (int corner = 0; corner < 4; corner++)
			{
				const WorldVertex* vertex = Find(vertices, FromZUp(CornerPosition(face, corner)) * 0.01f + offset, FromZUp(face.normal));

				REQUIRE(vertex != nullptr);
				CHECK(vertex->u == doctest::Approx(corners[corner][0]));
				CHECK(vertex->v == doctest::Approx(1.0f - corners[corner][1]));
				// along u and up in the image, as assimp has them
				CHECK(IsNear(vertex->tangent, FromZUp(face.Right())));
				CHECK(IsNear(vertex->bitangent, FromZUp(face.up)));
			}
	}

	std::string GetString(const aiString& value)
	{
		return std::string(value.data, value.length);
	}

	std::string GetTexture(const aiMaterial& material, aiTextureType type)
	{
		aiString path;

		return material.GetTexture(type, 0, &path) == aiReturn_SUCCESS ? GetString(path) : std::string();
	}

	std::string GetError(const std::string& file)
	{
		try
		{
			const ModelFile model(file);
		}
		catch (const ErrorHandler::Exception& error)
		{
			return error.what();
		}

		return {};
	}

	// ---- strip of two quads with two bones ----

	constexpr long long second = 46186158000LL;

	std::string Matrix(const std::string& name, Vec translation)
	{
		return Array(name, { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, translation.x, translation.y, translation.z, 1 });
	}

	std::string Cluster(int id, const std::vector<double>& indices, const std::vector<double>& weights, Vec transform, Vec transformLink)
	{
		return " Deformer: " + std::to_string(id) + ", \"SubDeformer::c" + std::to_string(id) + "\", \"Cluster\" {\n  Version: 100\n" +
			Array("Indexes", indices) + Array("Weights", weights) + Matrix("Transform", transform) + Matrix("TransformLink", transformLink) + " }\n";
	}

	// a stack which turns the node around Z from 0 to the angle within one second
	std::string Stack(int id, const std::string& name, double angle)
	{
		const std::string time = std::to_string(second);

		return " AnimationStack: " + std::to_string(id) + ", \"AnimStack::" + name + "\", \"\" {\n  Properties70:  {\n"
			"   P: \"LocalStart\", \"KTime\", \"Time\", \"\",0\n   P: \"LocalStop\", \"KTime\", \"Time\", \"\"," + time + "\n  }\n }\n"
			" AnimationLayer: " + std::to_string(id + 1) + ", \"AnimLayer::base\", \"\" {\n }\n"
			" AnimationCurveNode: " + std::to_string(id + 2) + ", \"AnimCurveNode::R\", \"\" {\n }\n"
			" AnimationCurve: " + std::to_string(id + 3) + ", \"AnimCurve::\", \"\" {\n  Default: 0\n  KeyVer: 4008\n"
			"  KeyTime: *2 {\n a: 0," + time + "\n }\n" + Array("KeyValueFloat", { 0, angle }) +
			"  KeyAttrFlags: *1 {\n a: 4\n }\n  KeyAttrDataFloat: *4 {\n a: 0,0,0,0\n }\n  KeyAttrRefCount: *1 {\n a: 2\n }\n }\n";
	}

	std::string StackConnections(int id, int node)
	{
		return Connect(id + 1, id) + Connect(id + 2, id + 1) + ConnectProperty(id + 2, node, "Lcl Rotation") + ConnectProperty(id + 3, id + 2, "d|Z");
	}

	// Y up, centimetres. The mesh node is moved, so the vertices of the bind pose differ from those of the mesh
	std::string Strip()
	{
		const std::vector<double> positions = { -50, 0, 0, 50, 0, 0, -50, 100, 0, 50, 100, 0, -50, 200, 0, 50, 200, 0 };
		const std::vector<double> indices = { 0, 1, 3, -3, 2, 3, 5, -5 };

		const std::string objects = Model(200, "strip", "Mesh", { 10, 0, 0 }) + Geometry(100, positions, indices, "") +
			Model(600, "root", "LimbNode", {}) + Model(601, "tip", "LimbNode", { 0, 100, 0 }) +
			" Deformer: 500, \"Deformer::skin\", \"Skin\" {\n  Version: 101\n }\n" +
			Cluster(501, { 0, 1, 2, 3 }, { 1, 1, 0.5, 0.5 }, { 10, 0, 0 }, {}) +
			Cluster(502, { 2, 3, 4, 5 }, { 0.5, 0.5, 1, 1 }, { 10, -100, 0 }, { 0, 100, 0 }) +
			Stack(800, "bend", 90) + Stack(900, "still", 0);

		const std::string connections = Connect(200, 0) + Connect(100, 200) + Connect(600, 0) + Connect(601, 600) +
			Connect(500, 100) + Connect(501, 500) + Connect(502, 500) + Connect(600, 501) + Connect(601, 502) +
			StackConnections(800, 601) + StackConnections(900, 601);

		return Document(1, 1.0, objects, connections);
	}

	std::vector<Vec> SkinOnCpu(const aiMesh& mesh, const SkinData& skin, const std::vector<DirectX::XMMATRIX>& joints)
	{
		std::vector<Vec> result(mesh.mNumVertices);

		for (unsigned int i = 0; i < mesh.mNumVertices; i++)
		{
			const VertexInfluences& vertex = skin.meshes[0][i];
			const DirectX::XMVECTOR position = DirectX::XMVectorSet(mesh.mVertices[i].x, mesh.mVertices[i].y, mesh.mVertices[i].z, 1.0f);

			for (size_t j = 0; j < vertex.weights.size(); j++)
			{
				if (vertex.weights[j] <= 0.0f)
					continue;

				const SkinPaletteEntry& entry = skin.palette[vertex.indices[j]];
				const DirectX::XMVECTOR skinned = DirectX::XMVector3Transform(position,
					DirectX::XMMatrixMultiply(DirectX::XMLoadFloat4x4(&entry.inverseBind), joints[entry.joint]));

				result[i] = result[i] + Vec{ DirectX::XMVectorGetX(skinned), DirectX::XMVectorGetY(skinned), DirectX::XMVectorGetZ(skinned) } * vertex.weights[j];
			}
		}

		return result;
	}

	// ---- a quad facing +Z, as glTF and as FBX ----

	std::string WriteGltfQuad(const TemporaryFolder& folder)
	{
		const std::array<float, 32> data = {
			-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0, // positions
			0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, // normals
			0, 1, 1, 1, 1, 0, 0, 0 }; // texture coordinates, v down
		const std::array<std::uint16_t, 6> indices = { 0, 1, 2, 0, 2, 3 };

		std::string buffer(reinterpret_cast<const char*>(data.data()), sizeof(data));
		buffer.append(reinterpret_cast<const char*>(indices.data()), sizeof(indices));
		folder.Write("quad.bin", buffer);

		return folder.Write("quad.gltf", R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0,"name":"quad"}],
"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3}]}],
"buffers":[{"uri":"quad.bin","byteLength":140}],
"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":48},
{"buffer":0,"byteOffset":96,"byteLength":32},{"buffer":0,"byteOffset":128,"byteLength":12}],
"accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","min":[-1,-1,0],"max":[1,1,0]},
{"bufferView":1,"componentType":5126,"count":4,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":4,"type":"VEC2"},
{"bufferView":3,"componentType":5123,"count":6,"type":"SCALAR"}]})");
	}

	std::string FbxQuad()
	{
		// metres, v up
		const std::string layers = Layer("LayerElementNormal", Array("Normals", { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 })) +
			Layer("LayerElementUV", Array("UV", { 0, 0, 1, 0, 1, 1, 0, 1 }));

		return Document(1, 100.0, Model(200, "quad", "Mesh", {}) + Geometry(100, { -1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0 }, { 0, 1, 2, -4 }, layers),
			Connect(200, 0) + Connect(100, 200));
	}
}

TEST_SUITE("Fbx")
{
	TEST_CASE("A cube in centimetres and Z up arrives in metres in the space of the engine")
	{
		const TemporaryFolder folder;
		const ModelFile file(folder.Write("cube.fbx", Cube()));
		const aiScene& scene = file.GetScene();

		CheckCube(scene);

		CHECK(GetString(scene.mRootNode->mName) == "RootNode");
		const aiNode& node = FindNode(scene, "cube");
		REQUIRE(node.mParent != nullptr);
		CHECK(GetString(node.mParent->mName) == "parent");
		CHECK(node.mParent->mParent == scene.mRootNode);

		// units are converted in the geometry
		aiVector3D scale, position;
		aiQuaternion rotation;
		GetWorld(node).Decompose(scale, rotation, position);
		CHECK(IsNear(ToVec(scale), { 1.0f, 1.0f, 1.0f }));
		CHECK(scene.mNumAnimations == 0);
		CHECK(scene.mMeshes[0]->mNumBones == 0);

		REQUIRE(scene.mNumMaterials == 1);
		const aiMaterial& material = *scene.mMaterials[scene.mMeshes[0]->mMaterialIndex];
		CHECK(GetString(material.GetName()) == "red");

		aiColor4D color;
		REQUIRE(material.Get(AI_MATKEY_BASE_COLOR, color) == aiReturn_SUCCESS);
		CHECK(color.r == doctest::Approx(1.0f));
		CHECK(color.g == doctest::Approx(0.0f));

		float opacity = 0.0f;
		REQUIRE(material.Get(AI_MATKEY_OPACITY, opacity) == aiReturn_SUCCESS);
		CHECK(opacity == 1.0f);
	}

	TEST_CASE("Tangents of the file are turned like the geometry")
	{
		const TemporaryFolder folder;
		const std::unique_ptr<aiScene> scene = FbxImporter::Read(folder.Write("cube.fbx", Cube(true)));

		CheckCube(*scene);
	}

	TEST_CASE("The same quad as glTF and as FBX gives the same vertices and winding")
	{
		const TemporaryFolder folder;
		const ModelFile gltf(WriteGltfQuad(folder));
		const ModelFile fbx(folder.Write("quad.fbx", FbxQuad()));

		const aiMesh& expected = *gltf.GetScene().mMeshes[0];
		const aiMesh& actual = *fbx.GetScene().mMeshes[0];

		const std::vector<WorldVertex> expectedVertices = GetWorldVertices(expected, GetWorld(FindNode(gltf.GetScene(), "quad")));
		const std::vector<WorldVertex> vertices = GetWorldVertices(actual, GetWorld(FindNode(fbx.GetScene(), "quad")));

		REQUIRE(vertices.size() == expectedVertices.size());
		REQUIRE(expected.HasTangentsAndBitangents());
		CHECK(IsFrontFacing(expected, expectedVertices));
		CHECK(IsFrontFacing(actual, vertices));

		for (const WorldVertex& vertex : expectedVertices)
		{
			const WorldVertex* match = Find(vertices, vertex.position, vertex.normal);

			REQUIRE(match != nullptr);
			CHECK(match->u == doctest::Approx(vertex.u));
			CHECK(match->v == doctest::Approx(vertex.v));
			CHECK(IsNear(match->tangent, vertex.tangent));
			CHECK(IsNear(match->bitangent, vertex.bitangent));
		}
	}

	TEST_CASE("Material parts are meshes with unique names")
	{
		const TemporaryFolder folder;
		const std::string text = Document(2, 1.0,
			Model(201, "cube", "Mesh", {}) + Model(202, "cube", "Mesh", { 300, 0, 0 }) + CubeGeometry(100, false, false, 3) +
			Material(300, "same", { 1, 0, 0 }) + Material(301, "same", { 0, 1, 0 }) + Material(302, "other", { 0, 0, 1 }),
			Connect(201, 0) + Connect(202, 0) + Connect(100, 201) + Connect(100, 202) +
			Connect(300, 201) + Connect(301, 201) + Connect(302, 201) + Connect(300, 202) + Connect(301, 202) + Connect(302, 202));

		const ModelFile first(folder.Write("a.fbx", text));
		const ModelFile second_(folder.Write("b.fbx", text));
		const aiScene& scene = first.GetScene();

		// one mesh for each material, shared by both nodes
		REQUIRE(scene.mNumMeshes == 3);
		REQUIRE(scene.mNumMaterials == 3);

		std::set<std::string> meshNames, materialNames;

		for (unsigned int i = 0; i < 3; i++)
		{
			CHECK(scene.mMeshes[i]->mNumFaces == 4);
			CHECK_FALSE(scene.mMeshes[i]->HasTextureCoords(0));
			CHECK_FALSE(scene.mMeshes[i]->HasTangentsAndBitangents());
			meshNames.insert(GetString(scene.mMeshes[i]->mName));
			meshNames.insert(GetString(second_.GetScene().mMeshes[i]->mName));
			materialNames.insert(GetString(scene.mMaterials[i]->GetName()));
		}

		CHECK(meshNames.size() == 6);
		CHECK(materialNames.size() == 3);

		REQUIRE(scene.mRootNode->mNumChildren == 2);
		const aiNode& a = *scene.mRootNode->mChildren[0];
		const aiNode& b = *scene.mRootNode->mChildren[1];

		CHECK(GetString(a.mName) != GetString(b.mName));
		REQUIRE(a.mNumMeshes == 3);
		REQUIRE(b.mNumMeshes == 3);
		CHECK(a.mMeshes[0] == b.mMeshes[0]);
	}

	TEST_CASE("Textures are found beside the model, missing ones are left out")
	{
		const TemporaryFolder folder;
		folder.Write("model/wood.png", "x");
		folder.Write("model/textures/stone.png", "x");
		folder.Write("model/maps/normal.tga", "x");

		const std::string text = Document(2, 1.0,
			Model(201, "cube", "Mesh", {}) + CubeGeometry(100, true, false, 3) +
			Material(300, "wood", { 1, 1, 1 }) + Material(301, "stone", { 1, 1, 1 }) + Material(302, "missing", { 0, 1, 0 }) +
			Texture(400, "Q:\\elsewhere\\wood.png", "..\\elsewhere\\wood.png") + Texture(401, "/home/someone/stone.png", "stone.png") +
			Texture(402, "Q:\\elsewhere\\none.png", "none.png") + Texture(403, "", "maps\\normal.tga"),
			Connect(201, 0) + Connect(100, 201) + Connect(300, 201) + Connect(301, 201) + Connect(302, 201) +
			ConnectProperty(400, 300, "DiffuseColor") + ConnectProperty(403, 300, "NormalMap") +
			ConnectProperty(401, 301, "DiffuseColor") + ConnectProperty(402, 302, "DiffuseColor"));

		const ModelFile file(folder.Write("model/cube.fbx", text));
		const aiScene& scene = file.GetScene();

		REQUIRE(scene.mNumMaterials == 3);
		CHECK(GetTexture(*scene.mMaterials[0], aiTextureType_DIFFUSE) == "wood.png");
		CHECK(GetTexture(*scene.mMaterials[0], aiTextureType_NORMALS) == "maps/normal.tga");
		CHECK(GetTexture(*scene.mMaterials[1], aiTextureType_DIFFUSE) == "textures/stone.png");
		CHECK(GetTexture(*scene.mMaterials[2], aiTextureType_DIFFUSE).empty());

		aiColor4D color;
		REQUIRE(scene.mMaterials[2]->Get(AI_MATKEY_BASE_COLOR, color) == aiReturn_SUCCESS);
		CHECK(color.g == doctest::Approx(1.0f));
	}

	TEST_CASE("Bind pose of a skin gives back the vertices, the animation bends it")
	{
		const TemporaryFolder folder;
		const std::string path = folder.Write("strip.fbx", Strip());
		const ModelFile file(path);
		const aiScene& scene = file.GetScene();

		REQUIRE(scene.mNumMeshes == 1);
		const aiMesh& mesh = *scene.mMeshes[0];
		REQUIRE(mesh.mNumBones == 2);
		REQUIRE(mesh.mNumVertices == 6);
		CHECK(IsFrontFacing(mesh, GetWorldVertices(mesh, aiMatrix4x4())));

		std::vector<float> sums(mesh.mNumVertices, 0.0f);

		for (unsigned int i = 0; i < mesh.mNumBones; i++)
			for (unsigned int j = 0; j < mesh.mBones[i]->mNumWeights; j++)
				sums.at(mesh.mBones[i]->mWeights[j].mVertexId) += mesh.mBones[i]->mWeights[j].mWeight;

		for (const float sum : sums)
			CHECK(sum == doctest::Approx(1.0f));

		// the stack without movement is left out
		REQUIRE(scene.mNumAnimations == 1);
		CHECK(GetString(scene.mAnimations[0]->mName) == "bend");

		const std::shared_ptr<const AnimationSet> set = std::make_shared<const AnimationSet>(AnimationImporter::ReadAnimationSet(scene, path));
		REQUIRE(set->clips.size() == 1);
		CHECK(set->clips[0].duration == doctest::Approx(1.0f));

		const std::uint32_t joint = set->skeleton.FindJoint("strip");
		REQUIRE(joint != Joint::none);

		const aiMesh* meshes[] = { &mesh };
		const SkinData skin = AnimationImporter::BuildSkin(meshes, set->skeleton, joint, 1.0f);

		AnimationPose pose;
		std::vector<DirectX::XMMATRIX> matrices;

		pose.SetBindPose(set->skeleton);
		pose.CalculateModelMatrices(set->skeleton, matrices);

		const std::vector<Vec> bind = SkinOnCpu(mesh, skin, matrices);
		const aiMatrix4x4 world = GetWorld(FindNode(scene, "strip"));

		for (unsigned int i = 0; i < mesh.mNumVertices; i++)
			CHECK(IsNear(bind[i], ToVec(world * mesh.mVertices[i])));

		pose.Sample(set->skeleton, set->clips[0], 0.5f);
		pose.CalculateModelMatrices(set->skeleton, matrices);

		const std::vector<Vec> bent = SkinOnCpu(mesh, skin, matrices);
		const float c = std::sqrt(0.5f);

		for (unsigned int i = 0; i < mesh.mNumVertices; i++)
		{
			const float tipWeight = bind[i].y < 0.5f ? 0.0f : bind[i].y < 1.5f ? 0.5f : 1.0f;
			const float x = bind[i].x, y = bind[i].y - 1.0f;
			const Vec turned = { x * c - y * c, x * c + y * c + 1.0f, bind[i].z };

			CHECK(IsNear(bent[i], bind[i] * (1.0f - tipWeight) + turned * tipWeight));
		}
	}

	TEST_CASE("FBX files are read as plain model data")
	{
		const TemporaryFolder folder;
		const ModelData cube = ModelReader::Read(folder.Write("cube.fbx", Cube()));

		REQUIRE(cube.meshes.size() == 1);
		CHECK(cube.meshes[0].positions.size() == 24);
		CHECK(cube.meshes[0].indices.size() == 36);
		CHECK(cube.meshes[0].normals.size() == 24);
		CHECK(cube.meshes[0].textureCoords.size() == 24);
		CHECK(cube.animations == nullptr);
		REQUIRE(cube.materials.size() == 1);
		CHECK(cube.materials[0].name == "red");

		for (const std::uint32_t index : cube.meshes[0].indices)
			CHECK(index < 24);

		for (std::uint32_t i = 1; i < cube.nodes.size(); i++)
			CHECK(cube.nodes[i].parent < i);

		const ModelData strip = ModelReader::Read(folder.Write("strip.fbx", Strip()));

		REQUIRE(strip.animations != nullptr);
		CHECK(strip.animations->clips.size() == 1);
		REQUIRE(strip.skins.size() == 1);

		const auto& [node, skin] = *strip.skins.begin();
		CHECK(strip.nodes[node].name == "strip");
		REQUIRE(skin.meshes.size() == 1);
		CHECK(skin.meshes[0].size() == strip.meshes[strip.nodes[node].meshes[0]].positions.size());
	}

	TEST_CASE("Extensions are compared without case, unknown and binary glTF files are refused")
	{
		const TemporaryFolder folder;

		const ModelFile file(folder.Write("cube.FbX", Cube()));
		CHECK(file.GetScene().mNumMeshes == 1);

		CHECK(GetError(folder.Write("cube.glb", "x")).find(".glb") != std::string::npos);
		CHECK(GetError(folder.Write("cube.abc", "x")).find(".abc") != std::string::npos);
	}

	TEST_CASE("A broken file throws and names the file")
	{
		const TemporaryFolder folder;

		CHECK(GetError(folder.Write("broken.fbx", "this is no model")).find("broken.fbx") != std::string::npos);
		CHECK(GetError(folder.Write("half.fbx", Cube().substr(0, 900))).find("half.fbx") != std::string::npos);
		CHECK(GetError((folder.path / "absent.fbx").string()).find("absent.fbx") != std::string::npos);
	}

#ifdef _DEBUG
	TEST_CASE("Destroying a read scene frees all of its memory")
	{
		const TemporaryFolder folder;
		const std::string cube = folder.Write("cube.fbx", Cube());
		const std::string strip = folder.Write("strip.fbx", Strip());

		const auto read = [&]()
			{
				(void)FbxImporter::Read(cube);
				(void)FbxImporter::Read(strip);
			};

		read(); // whatever is allocated once

		_CrtMemState before = {}, after = {}, difference = {};
		_CrtMemCheckpoint(&before);

		read();

		_CrtMemCheckpoint(&after);
		_CrtMemDifference(&difference, &before, &after);

		CHECK(difference.lCounts[_NORMAL_BLOCK] == 0);
		CHECK(_CrtCheckMemory() != 0);
	}
#endif
}
