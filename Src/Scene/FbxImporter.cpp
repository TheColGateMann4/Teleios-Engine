#include "FbxImporter.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <assimp/scene.h>
#include <assimp/material.h>

#include <ufbx.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <set>
#include <tuple>

namespace
{
	struct UfbxDeleter
	{
		void operator()(ufbx_scene* scene) const { ufbx_free_scene(scene); }
		void operator()(ufbx_baked_anim* bake) const { ufbx_free_baked_anim(bake); }
	};

	// all fields are four bytes wide, so there is no padding which ufbx_generate_indices would compare
	struct Vertex
	{
		aiVector3D position;
		aiVector3D normal;
		aiVector3D textureCoords;
		aiVector3D tangent;
		aiVector3D bitangent;
		aiColor4D color;
		std::uint32_t source = 0; // vertex of the file, which has the skin weights
	};

	struct MeshData
	{
		std::vector<Vertex> vertices;
		std::vector<std::uint32_t> indices;
	};

	std::string ToString(ufbx_string text)
	{
		return std::string(text.data, text.length);
	}

	aiVector3D ToVector(const ufbx_vec3& value)
	{
		return { static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z) };
	}

	// both use column vectors
	aiMatrix4x4 ToMatrix(const ufbx_matrix& m)
	{
		return aiMatrix4x4(
			static_cast<float>(m.m00), static_cast<float>(m.m01), static_cast<float>(m.m02), static_cast<float>(m.m03),
			static_cast<float>(m.m10), static_cast<float>(m.m11), static_cast<float>(m.m12), static_cast<float>(m.m13),
			static_cast<float>(m.m20), static_cast<float>(m.m21), static_cast<float>(m.m22), static_cast<float>(m.m23),
			0.0f, 0.0f, 0.0f, 1.0f);
	}

	std::string MakeUnique(std::string name, const char* fallback, std::set<std::string>& used)
	{
		if (name.empty())
			name = fallback;

		std::string result = name;

		for (unsigned int i = 1; !used.insert(result).second; i++)
			result = name + '#' + std::to_string(i);

		return result;
	}

	// zeroed, the count of an array of an aiMesh does not include the element past the end
	template<class T>
	T* MakeVertexArray(const std::vector<Vertex>& vertices, T Vertex::* member)
	{
		T* result = new T[vertices.size() + 1]{};

		for (size_t i = 0; i < vertices.size(); i++)
			result[i] = vertices[i].*member;

		return result;
	}

	// the same directions as aiProcess_CalcTangentSpace: along u, and against v
	void CalculateTangents(MeshData& mesh)
	{
		const auto project = [](const aiVector3D& direction, const aiVector3D& normal)
			{
				aiVector3D result = direction - normal * (direction * normal);
				const float length = result.Length();

				return length > 0.0f ? result / length : aiVector3D();
			};

		for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
		{
			Vertex& a = mesh.vertices[mesh.indices[i]];
			Vertex& b = mesh.vertices[mesh.indices[i + 1]];
			Vertex& c = mesh.vertices[mesh.indices[i + 2]];

			const aiVector3D v = b.position - a.position;
			const aiVector3D w = c.position - a.position;
			float sx = b.textureCoords.x - a.textureCoords.x;
			float sy = b.textureCoords.y - a.textureCoords.y;
			float tx = c.textureCoords.x - a.textureCoords.x;
			float ty = c.textureCoords.y - a.textureCoords.y;
			const float direction = (tx * sy - ty * sx) < 0.0f ? -1.0f : 1.0f;

			if (sx * ty == sy * tx)
			{
				sx = 0.0f;
				sy = 1.0f;
				tx = 1.0f;
				ty = 0.0f;
			}

			const aiVector3D tangent = (w * sy - v * ty) * direction;
			const aiVector3D bitangent = (w * sx - v * tx) * direction;

			for (Vertex* vertex : { &a, &b, &c })
			{
				vertex->tangent += project(tangent, vertex->normal);
				vertex->bitangent += project(bitangent, vertex->normal);
			}
		}

		for (Vertex& vertex : mesh.vertices)
		{
			vertex.tangent = project(vertex.tangent, vertex.normal);
			vertex.bitangent = project(vertex.bitangent, vertex.normal);
		}
	}

	// triangles of the faces of one material
	MeshData BuildMeshData(const ufbx_mesh& mesh, const ufbx_uint32_list* faces)
	{
		const bool hasTextureCoords = mesh.vertex_uv.exists;
		const bool hasColors = mesh.vertex_color.exists;
		const bool hasTangents = hasTextureCoords && mesh.vertex_tangent.exists && mesh.vertex_bitangent.exists;

		std::vector<Vertex> corners;
		std::vector<std::uint32_t> triangles(mesh.max_face_triangles * 3);

		const size_t faceCount = faces != nullptr ? faces->count : mesh.faces.count;

		for (size_t i = 0; i < faceCount; i++)
		{
			const ufbx_face face = mesh.faces.data[faces != nullptr ? faces->data[i] : i];
			const std::uint32_t count = ufbx_triangulate_face(triangles.data(), triangles.size(), &mesh, face);

			for (std::uint32_t corner = 0; corner < count * 3; corner++)
			{
				const std::uint32_t index = triangles[corner];
				Vertex& vertex = corners.emplace_back();

				vertex.source = mesh.vertex_indices.data[index];
				vertex.position = ToVector(ufbx_get_vertex_vec3(&mesh.vertex_position, index));
				vertex.normal = ToVector(ufbx_get_vertex_vec3(&mesh.vertex_normal, index));

				if (hasTextureCoords)
				{
					const ufbx_vec2 uv = ufbx_get_vertex_vec2(&mesh.vertex_uv, index);
					vertex.textureCoords = { static_cast<float>(uv.x), 1.0f - static_cast<float>(uv.y), 0.0f };
				}

				if (hasColors)
				{
					const ufbx_vec4 color = ufbx_get_vertex_vec4(&mesh.vertex_color, index);
					vertex.color = { static_cast<float>(color.x), static_cast<float>(color.y), static_cast<float>(color.z), static_cast<float>(color.w) };
				}

				if (hasTangents)
				{
					vertex.tangent = ToVector(ufbx_get_vertex_vec3(&mesh.vertex_tangent, index));
					vertex.bitangent = ToVector(ufbx_get_vertex_vec3(&mesh.vertex_bitangent, index));
				}
			}
		}

		MeshData result;

		if (corners.empty())
			return result;

		result.indices.resize(corners.size());

		const ufbx_vertex_stream stream = { corners.data(), corners.size(), sizeof(Vertex) };
		ufbx_error error = {};
		const size_t vertexCount = ufbx_generate_indices(&stream, 1, result.indices.data(), result.indices.size(), nullptr, &error);

		THROW_INTERNAL_ERROR_IF("Failed to generate indices of an FBX mesh", error.type != UFBX_ERROR_NONE);

		corners.resize(vertexCount);
		result.vertices = std::move(corners);

		if (hasTextureCoords && !hasTangents)
			CalculateTangents(result);

		return result;
	}

	// the four largest weights of each vertex, with a sum of one
	void FillBones(aiMesh& target, const ufbx_mesh& mesh, const MeshData& data, const std::map<const ufbx_node*, std::string>& nodeNames)
	{
		if (mesh.skin_deformers.count == 0)
			return;

		const ufbx_skin_deformer& skin = *mesh.skin_deformers.data[0];
		std::vector<std::vector<aiVertexWeight>> weights(skin.clusters.count);
		std::vector<std::pair<float, std::uint32_t>> influences; // weight and cluster

		for (size_t i = 0; i < data.vertices.size(); i++)
		{
			const std::uint32_t source = data.vertices[i].source;

			if (source >= skin.vertices.count)
				continue;

			const ufbx_skin_vertex& vertex = skin.vertices.data[source];
			influences.clear();

			for (std::uint32_t j = 0; j < vertex.num_weights; j++)
			{
				const ufbx_skin_weight& weight = skin.weights.data[vertex.weight_begin + j];

				if (skin.clusters.data[weight.cluster_index]->bone_node != nullptr && weight.weight > 0.0)
					influences.emplace_back(static_cast<float>(weight.weight), weight.cluster_index);
			}

			std::ranges::stable_sort(influences, [](const auto& a, const auto& b) { return a.first > b.first; });
			influences.resize(std::min<size_t>(influences.size(), 4));

			float sum = 0.0f;

			for (const auto& [weight, cluster] : influences)
				sum += weight;

			for (const auto& [weight, cluster] : influences)
				weights[cluster].emplace_back(static_cast<unsigned int>(i), weight / sum);
		}

		const size_t boneCount = static_cast<size_t>(std::ranges::count_if(weights, [](const auto& bone) { return !bone.empty(); }));

		if (boneCount == 0)
			return;

		target.mBones = new aiBone * [boneCount] {};

		for (size_t i = 0; i < weights.size(); i++)
		{
			if (weights[i].empty())
				continue;

			const ufbx_skin_cluster& cluster = *skin.clusters.data[i];

			aiBone* bone = new aiBone;
			target.mBones[target.mNumBones++] = bone;

			bone->mName = nodeNames.at(cluster.bone_node);
			bone->mOffsetMatrix = ToMatrix(cluster.geometry_to_bone);
			bone->mNumWeights = static_cast<unsigned int>(weights[i].size());
			bone->mWeights = new aiVertexWeight[weights[i].size()];
			std::ranges::copy(weights[i], bone->mWeights);
		}
	}

	aiMesh* CreateMesh(const MeshData& data, const ufbx_mesh& source)
	{
		std::unique_ptr<aiMesh> mesh = std::make_unique<aiMesh>();

		mesh->mPrimitiveTypes = aiPrimitiveType_TRIANGLE;
		mesh->mNumVertices = static_cast<unsigned int>(data.vertices.size());
		mesh->mVertices = MakeVertexArray(data.vertices, &Vertex::position);
		mesh->mNormals = MakeVertexArray(data.vertices, &Vertex::normal);

		if (source.vertex_uv.exists)
		{
			mesh->mNumUVComponents[0] = 2;
			mesh->mTextureCoords[0] = MakeVertexArray(data.vertices, &Vertex::textureCoords);
			mesh->mTangents = MakeVertexArray(data.vertices, &Vertex::tangent);
			mesh->mBitangents = MakeVertexArray(data.vertices, &Vertex::bitangent);
		}

		if (source.vertex_color.exists)
			mesh->mColors[0] = MakeVertexArray(data.vertices, &Vertex::color);

		mesh->mNumFaces = static_cast<unsigned int>(data.indices.size() / 3);
		mesh->mFaces = new aiFace[mesh->mNumFaces];

		for (unsigned int i = 0; i < mesh->mNumFaces; i++)
		{
			mesh->mFaces[i].mNumIndices = 3;
			mesh->mFaces[i].mIndices = new unsigned int[3] { data.indices[i * 3], data.indices[i * 3 + 1], data.indices[i * 3 + 2] };
		}

		return mesh.release();
	}

	// path of the texture from the folder of the model, empty if there is no file which can be loaded
	std::string FindTexture(const ufbx_texture* texture, const std::filesystem::path& folder)
	{
		if (texture == nullptr)
			return {};

		if (texture->type != UFBX_TEXTURE_FILE && texture->file_textures.count > 0)
			texture = texture->file_textures.data[0];

		const auto toPath = [](ufbx_string text)
			{
				return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data), text.length));
			};

		const std::filesystem::path relative = toPath(texture->relative_filename);
		const std::filesystem::path absolute = toPath(texture->absolute_filename.length > 0 ? texture->absolute_filename : texture->filename);

		std::error_code error;
		const auto isFile = [&](const std::filesystem::path& path) { return !path.empty() && std::filesystem::is_regular_file(path, error); };

		std::filesystem::path result;

		if (relative.is_relative() && isFile(folder / relative))
			result = relative;
		else if (absolute.is_absolute() && isFile(absolute))
			result = std::filesystem::relative(absolute, folder, error); // empty on another drive

		if (result.empty())
		{
			const std::filesystem::path name = (relative.empty() ? absolute : relative).filename();

			if (name.empty())
				return {};

			if (isFile(folder / name))
				result = name;
			else if (isFile(folder / "textures" / name))
				result = std::filesystem::path("textures") / name;
			else
				return {};
		}

		// Texture throws on other formats
		std::string extension = result.extension().string();
		std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

		constexpr std::array<const char*, 10> supported = { { ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tif", ".tiff", ".tga", ".hdr", ".dds" } };

		if (std::ranges::find(supported, extension, [](const char* text) { return std::string(text); }) == supported.end())
			return {};

		return result.generic_string();
	}

	double GetReal(const ufbx_material_map& map, double fallback)
	{
		return map.has_value ? static_cast<double>(map.value_real) : fallback;
	}

	float GetOpacity(const ufbx_material& material)
	{
		double opacity = 1.0;

		if (material.shader_type == UFBX_SHADER_FBX_PHONG || material.shader_type == UFBX_SHADER_FBX_LAMBERT || material.shader_type == UFBX_SHADER_UNKNOWN)
		{
			// FBX stores how transparent a surface is, ufbx does not turn that into an opacity
			if (const ufbx_prop* prop = ufbx_find_prop(&material.props, "Opacity"))
				opacity = prop->value_real;
			else if (material.fbx.transparency_factor.has_value && material.fbx.transparency_color.has_value)
			{
				const ufbx_vec3 color = material.fbx.transparency_color.value_vec3;
				opacity = 1.0 - material.fbx.transparency_factor.value_real * (color.x + color.y + color.z) / 3.0;
			}
		}
		else
			opacity = GetReal(material.pbr.opacity, 1.0);

		// some exporters write full transparency for opaque materials, and an invisible one is of no use
		return opacity <= 0.0 ? 1.0f : static_cast<float>(std::min(opacity, 1.0));
	}

	// material can be null. Properties are the ones which ModelImporter reads
	aiMaterial* CreateMaterial(const ufbx_material* source, const std::string& name, const std::filesystem::path& folder, bool allowTextures)
	{
		std::unique_ptr<aiMaterial> material = std::make_unique<aiMaterial>();

		const aiString materialName(name);
		material->AddProperty(&materialName, AI_MATKEY_NAME);

		aiColor4D baseColor(0.6f, 0.6f, 0.6f, 1.0f);
		float metalness = 0.0f;
		float roughness = 1.0f;

		if (source != nullptr)
		{
			const bool isPbr = source->pbr.base_color.has_value;
			const ufbx_material_map& color = isPbr ? source->pbr.base_color : source->fbx.diffuse_color;
			const double factor = GetReal(isPbr ? source->pbr.base_factor : source->fbx.diffuse_factor, 1.0);

			if (color.has_value)
				baseColor = { static_cast<float>(color.value_vec3.x * factor), static_cast<float>(color.value_vec3.y * factor), static_cast<float>(color.value_vec3.z * factor), 1.0f };

			metalness = static_cast<float>(GetReal(source->pbr.metalness, 0.0));
			roughness = static_cast<float>(GetReal(source->pbr.roughness, 1.0));

			const bool twoSided = source->features.double_sided.enabled;
			material->AddProperty(&twoSided, 1, AI_MATKEY_TWOSIDED);

			const float opacity = GetOpacity(*source);
			material->AddProperty(&opacity, 1, AI_MATKEY_OPACITY);

			if (allowTextures)
			{
				const auto addTexture = [&](aiTextureType type, const ufbx_texture* texture)
					{
						const std::string path = FindTexture(texture, folder);

						if (path.empty())
							return false;

						const aiString value(path);
						material->AddProperty(&value, AI_MATKEY_TEXTURE(type, 0));

						return true;
					};

				addTexture(aiTextureType_DIFFUSE, color.texture != nullptr ? color.texture : source->fbx.diffuse_color.texture);

				if (!addTexture(aiTextureType_NORMALS, source->pbr.normal_map.texture))
					if (!addTexture(aiTextureType_NORMALS, source->fbx.normal_map.texture))
						addTexture(aiTextureType_NORMALS, source->fbx.bump.texture);

				addTexture(aiTextureType_METALNESS, source->pbr.metalness.texture);

				// in the FBX shading models the map of this is the shininess, which is the opposite
				const bool isGlossiness = source->shader_type == UFBX_SHADER_FBX_PHONG || source->shader_type == UFBX_SHADER_FBX_LAMBERT ||
					source->shader_type == UFBX_SHADER_UNKNOWN || source->features.roughness_as_glossiness.enabled;

				if (!isGlossiness)
					addTexture(aiTextureType_DIFFUSE_ROUGHNESS, source->pbr.roughness.texture);
			}
		}

		material->AddProperty(&baseColor, 1, AI_MATKEY_BASE_COLOR);
		material->AddProperty(&baseColor, 1, AI_MATKEY_COLOR_DIFFUSE);
		material->AddProperty(&metalness, 1, AI_MATKEY_METALLIC_FACTOR);
		material->AddProperty(&roughness, 1, AI_MATKEY_ROUGHNESS_FACTOR);

		return material.release();
	}

	// meshes and materials, with the meshes of each node
	void BuildMeshes(aiScene& result, const ufbx_scene& source, const std::map<const ufbx_node*, std::string>& nodeNames,
		const std::map<const ufbx_node*, aiNode*>& nodes, const std::string& file)
	{
		std::vector<std::unique_ptr<aiMesh>> meshes;
		std::vector<const ufbx_material*> materials;
		std::vector<bool> allowTextures;
		std::map<const ufbx_material*, unsigned int> materialIndices;
		std::map<std::tuple<std::uint32_t, size_t, const ufbx_material*>, int> meshIndices; // -1 for parts without triangles

		for (const ufbx_node* node : source.nodes)
		{
			const ufbx_mesh* mesh = node->mesh;

			if (mesh == nullptr || !mesh->vertex_position.exists || !mesh->vertex_normal.exists)
				continue;

			std::vector<unsigned int> nodeMeshes;
			const size_t partCount = std::max<size_t>(mesh->material_parts.count, 1);

			for (size_t part = 0; part < partCount; part++)
			{
				// each instance of a mesh can have its own materials
				const ufbx_material* material = part < node->materials.count ? node->materials.data[part] :
					part < mesh->materials.count ? mesh->materials.data[part] : nullptr;

				const auto [entry, isNew] = meshIndices.try_emplace({ mesh->typed_id, part, material }, -1);

				if (isNew)
				{
					const MeshData data = BuildMeshData(*mesh, mesh->material_parts.count > 0 ? &mesh->material_parts.data[part].face_indices : nullptr);

					if (!data.indices.empty())
					{
						const auto [materialEntry, isNewMaterial] = materialIndices.try_emplace(material, static_cast<unsigned int>(materials.size()));

						if (isNewMaterial)
						{
							materials.push_back(material);
							allowTextures.push_back(true);
						}

						// shaders of textured materials need texture coordinates
						if (!mesh->vertex_uv.exists)
							allowTextures[materialEntry->second] = false;

						std::unique_ptr<aiMesh> newMesh(CreateMesh(data, *mesh));
						FillBones(*newMesh, *mesh, data, nodeNames);

						// the key of the geometry cache, so it differs between files too
						newMesh->mName = file + '#' + std::to_string(mesh->typed_id) + '#' + std::to_string(meshes.size());
						newMesh->mMaterialIndex = materialEntry->second;

						entry->second = static_cast<int>(meshes.size());
						meshes.push_back(std::move(newMesh));
					}
				}

				if (entry->second >= 0)
					nodeMeshes.push_back(static_cast<unsigned int>(entry->second));
			}

			if (!nodeMeshes.empty())
			{
				aiNode& target = *nodes.at(node);
				target.mMeshes = new unsigned int[nodeMeshes.size()];
				target.mNumMeshes = static_cast<unsigned int>(nodeMeshes.size());
				std::ranges::copy(nodeMeshes, target.mMeshes);
			}
		}

		if (!meshes.empty())
		{
			result.mMeshes = new aiMesh * [meshes.size()] {};
			result.mNumMeshes = static_cast<unsigned int>(meshes.size());

			for (size_t i = 0; i < meshes.size(); i++)
				result.mMeshes[i] = meshes[i].release();
		}

		if (!materials.empty())
		{
			const std::filesystem::path folder = std::filesystem::path(file).has_parent_path() ? std::filesystem::path(file).parent_path() : std::filesystem::path(".");
			std::set<std::string> names;

			result.mMaterials = new aiMaterial * [materials.size()] {};
			result.mNumMaterials = static_cast<unsigned int>(materials.size());

			for (size_t i = 0; i < materials.size(); i++)
			{
				const std::string name = materials[i] != nullptr ?
					MakeUnique(ToString(materials[i]->name), "Material", names) : MakeUnique({}, "DefaultMaterial", names);

				result.mMaterials[i] = CreateMaterial(materials[i], name, folder, allowTextures[i]);
			}
		}
	}

	// nullptr if no node moves
	std::unique_ptr<aiAnimation> CreateAnimation(const ufbx_scene& source, const ufbx_anim_stack& stack,
		const std::map<const ufbx_node*, std::string>& nodeNames, const std::string& file)
	{
		ufbx_bake_opts options = {};
		options.trim_start_time = true;
		options.key_reduction_enabled = true;

		ufbx_error error = {};
		const std::unique_ptr<ufbx_baked_anim, UfbxDeleter> bake(ufbx_bake_anim(&source, stack.anim, &options, &error));

		THROW_INTERNAL_ERROR_IF(("Failed to bake an animation of " + file + ": " + ToString(error.description)).c_str(), bake == nullptr);

		const bool isMoving = std::any_of(bake->nodes.data, bake->nodes.data + bake->nodes.count, [](const ufbx_baked_node& node)
			{
				return !node.constant_translation || !node.constant_rotation || !node.constant_scale;
			});

		if (!isMoving)
			return nullptr;

		std::unique_ptr<aiAnimation> animation = std::make_unique<aiAnimation>();
		animation->mTicksPerSecond = 1.0;
		animation->mDuration = bake->playback_duration > 0.0 ? bake->playback_duration : bake->key_time_max;
		animation->mChannels = new aiNodeAnim * [bake->nodes.count] {};

		for (const ufbx_baked_node& node : bake->nodes)
		{
			aiNodeAnim* channel = new aiNodeAnim;
			animation->mChannels[animation->mNumChannels++] = channel;

			channel->mNodeName = nodeNames.at(source.nodes.data[node.typed_id]);

			// constant tracks need one key, which still can differ from the pose of the file
			const auto count = [](size_t keys, bool isConstant) { return static_cast<unsigned int>(isConstant ? std::min<size_t>(keys, 1) : keys); };

			channel->mNumPositionKeys = count(node.translation_keys.count, node.constant_translation);
			channel->mPositionKeys = new aiVectorKey[channel->mNumPositionKeys];

			for (unsigned int i = 0; i < channel->mNumPositionKeys; i++)
				channel->mPositionKeys[i] = aiVectorKey(node.translation_keys.data[i].time, ToVector(node.translation_keys.data[i].value));

			channel->mNumRotationKeys = count(node.rotation_keys.count, node.constant_rotation);
			channel->mRotationKeys = new aiQuatKey[channel->mNumRotationKeys];

			for (unsigned int i = 0; i < channel->mNumRotationKeys; i++)
			{
				const ufbx_quat& value = node.rotation_keys.data[i].value;

				channel->mRotationKeys[i] = aiQuatKey(node.rotation_keys.data[i].time,
					aiQuaternion(static_cast<float>(value.w), static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z)));
			}

			channel->mNumScalingKeys = count(node.scale_keys.count, node.constant_scale);
			channel->mScalingKeys = new aiVectorKey[channel->mNumScalingKeys];

			for (unsigned int i = 0; i < channel->mNumScalingKeys; i++)
				channel->mScalingKeys[i] = aiVectorKey(node.scale_keys.data[i].time, ToVector(node.scale_keys.data[i].value));
		}

		return animation;
	}

	// the node and its children, parents get their pointers to the children right away so the scene frees them
	void BuildNode(aiNode& target, const ufbx_node& source, std::map<const ufbx_node*, std::string>& nodeNames,
		std::map<const ufbx_node*, aiNode*>& nodes, std::set<std::string>& usedNames)
	{
		// bones and animations find their nodes by name
		const std::string name = MakeUnique(ToString(source.name), source.is_root ? "RootNode" : "Node", usedNames);

		target.mName = name;
		target.mTransformation = ToMatrix(source.node_to_parent);
		nodeNames[&source] = name;
		nodes[&source] = &target;

		if (source.children.count == 0)
			return;

		target.mChildren = new aiNode * [source.children.count] {};
		target.mNumChildren = static_cast<unsigned int>(source.children.count);

		for (size_t i = 0; i < source.children.count; i++)
		{
			target.mChildren[i] = new aiNode;
			target.mChildren[i]->mParent = &target;

			BuildNode(*target.mChildren[i], *source.children.data[i], nodeNames, nodes, usedNames);
		}
	}
}

std::unique_ptr<aiScene> FbxImporter::Read(const std::string& file)
{
	ufbx_load_opts options = {};
	options.file_format = UFBX_FILE_FORMAT_FBX;
	options.target_axes = ufbx_axes_left_handed_y_up;
	options.target_unit_meters = 1.0f;
	// mirrored like assimp does it for glTF, so no node gets a negative scale
	options.handedness_conversion_axis = UFBX_MIRROR_AXIS_Z;
	// units are converted in the geometry, so nodes and bones don't get a scale
	options.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
	options.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_MODIFY_GEOMETRY;
	options.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_COMPENSATE;
	options.generate_missing_normals = true;
	options.normalize_normals = true;
	options.normalize_tangents = true;
	options.clean_skin_weights = true;
	options.use_blender_pbr_material = true;
	options.ignore_embedded = true;

	ufbx_error error = {};
	const std::unique_ptr<ufbx_scene, UfbxDeleter> source(ufbx_load_file_len(file.data(), file.size(), &options, &error));

	if (source == nullptr)
	{
		char description[1024] = {};
		ufbx_format_error(description, sizeof(description), &error);

		const std::string message = "Failed to load FBX file " + file + ": " + description;

		THROW_INTERNAL_ERROR(message.c_str());
	}

	std::unique_ptr<aiScene> result = std::make_unique<aiScene>();

	std::map<const ufbx_node*, std::string> nodeNames;
	std::map<const ufbx_node*, aiNode*> nodes;
	std::set<std::string> usedNames;

	result->mRootNode = new aiNode;
	BuildNode(*result->mRootNode, *source->root_node, nodeNames, nodes, usedNames);

	BuildMeshes(*result, *source, nodeNames, nodes, file);

	// animations
	{
		std::vector<std::unique_ptr<aiAnimation>> animations;
		std::set<std::string> names;

		for (const ufbx_anim_stack* stack : source->anim_stacks)
			if (std::unique_ptr<aiAnimation> animation = CreateAnimation(*source, *stack, nodeNames, file))
			{
				animation->mName = MakeUnique(ToString(stack->name), "Take", names);
				animations.push_back(std::move(animation));
			}

		if (!animations.empty())
		{
			result->mAnimations = new aiAnimation * [animations.size()] {};
			result->mNumAnimations = static_cast<unsigned int>(animations.size());

			for (size_t i = 0; i < animations.size(); i++)
				result->mAnimations[i] = animations[i].release();
		}
	}

	return result;
}
