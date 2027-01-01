#include "ModelShapes.h"

#include "Assets/AssetLibrary.h"
#include "Assets/ModelContent.h"
#include "Ecs/Registry.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysicsShape.h"
#include "Scene/ModelData.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <format>
#include <map>
#include <tuple>

namespace
{
	using namespace DirectX;

	// of the hull of a flat part. PhysX gets the surface of a large hull wrong by millimetres
	// when it is thinner than about a thousandth of its size
	constexpr float minFlatThickness = 0.02f;
	constexpr float flatThicknessRatio = 0.001f;

	// triangles of one mesh of one node in the space of the root, only with the vertices which they use
	struct Part
	{
		std::vector<XMFLOAT3> vertices;
		std::vector<std::uint32_t> indices;
	};

	[[noreturn]] void Fail(const std::string& path, const char* reason)
	{
		const std::string message = std::format("Can't make a collision shape of the model {}: {}", path, reason);
		THROW_INTERNAL_ERROR(message.c_str());
	}

	bool IsSame(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return a.x == b.x && a.y == b.y && a.z == b.z;
	}

	// local matrix of an entity which gets the transform of a node
	XMMATRIX GetEntityMatrix(FXMMATRIX transform, float importScale, const std::string& path)
	{
		XMVECTOR scale, rotation, position;

		// checked first, so that the error names the model
		if (!XMMatrixDecompose(&scale, &rotation, &position, transform))
			Fail(path, "a node has a transform which can't be decomposed, such as a scale of zero");

		TransformComponent component;
		component.SetFromMatrix(transform, { 0.0f, 0.0f, 0.0f }, importScale);

		return component.CalculateLocalTransform();
	}

	// matrices from the vertices of each node to the root entity, the same as the drawn entities have
	std::vector<XMMATRIX> GetNodeMatrices(const ModelData& model, const ModelShapeDescription& description, const XMFLOAT3& rootScale)
	{
		const XMMATRIX root = XMMatrixScaling(rootScale.x, rootScale.y, rootScale.z);
		std::vector<XMMATRIX> result(model.nodes.size());

		if (!model.animations)
		{
			// one entity for each node, node 0 is the root
			for (size_t i = 0; i < model.nodes.size(); i++)
			{
				const ModelNodeData& node = model.nodes[i];

				if (i == 0)
				{
					result[i] = root;
					continue;
				}

				result[i] = GetEntityMatrix(XMLoadFloat4x4(&node.transform), description.importScale, description.path);

				if (node.parent != ModelNodeData::noParent)
					result[i] = result[i] * result[node.parent];
			}

			return result;
		}

		// entities of animated models are children of an extra root and follow the joints, here in the rest pose
		const std::vector<Joint>& joints = model.animations->skeleton.GetJoints();

		if (joints.size() != model.nodes.size())
			Fail(description.path, "joints and nodes differ in number");

		std::vector<XMMATRIX> jointMatrices(joints.size());

		for (size_t i = 0; i < joints.size(); i++)
		{
			const JointTransform& bind = joints[i].bindTransform;

			jointMatrices[i] =
				XMMatrixScaling(bind.scale.x, bind.scale.y, bind.scale.z) *
				XMMatrixRotationQuaternion(XMLoadFloat4(&bind.rotation)) *
				XMMatrixTranslation(bind.position.x * description.importScale, bind.position.y * description.importScale, bind.position.z * description.importScale);

			if (joints[i].parent != Joint::none)
				jointMatrices[i] = jointMatrices[i] * jointMatrices[joints[i].parent];

			XMVECTOR scale, rotation, position;

			// flattened to nothing like the drawn entity, its triangles are left out later
			if (XMMatrixDecompose(&scale, &rotation, &position, jointMatrices[i]))
				result[i] = GetEntityMatrix(jointMatrices[i], 1.0f, description.path) * root;
			else
				result[i] = XMMatrixScaling(0.0f, 0.0f, 0.0f);
		}

		return result;
	}

	std::vector<Part> GetParts(const ModelData& model, const ModelShapeDescription& description)
	{
		if (!model.skins.empty())
			Fail(description.path, "it has skinned meshes, use a capsule for it");

		if (model.nodes.empty())
			Fail(description.path, "it has no nodes");

		const XMFLOAT3 rootScale = description.rootScale ? *description.rootScale : ModelShapes::GetFileRootScale(model);
		const std::vector<XMMATRIX> matrices = GetNodeMatrices(model, description, rootScale);

		std::vector<Part> parts;

		for (size_t node = 0; node < model.nodes.size(); node++)
		{
			// mirroring turns the triangles inside out
			const bool isMirrored = XMVectorGetX(XMMatrixDeterminant(matrices[node])) < 0.0f;

			for (const std::uint32_t meshIndex : model.nodes[node].meshes)
			{
				const MeshData& mesh = model.meshes[meshIndex];

				std::vector<XMFLOAT3> positions(mesh.positions.size());

				for (size_t i = 0; i < positions.size(); i++)
				{
					const XMVECTOR position = XMVectorScale(XMLoadFloat3(&mesh.positions[i]), description.importScale);
					XMStoreFloat3(&positions[i], XMVector3Transform(position, matrices[node]));

					if (!std::isfinite(positions[i].x) || !std::isfinite(positions[i].y) || !std::isfinite(positions[i].z))
						Fail(description.path, "a vertex is not finite");
				}

				constexpr std::uint32_t unused = 0xFFFFFFFF;
				std::vector<std::uint32_t> remap(positions.size(), unused);
				Part part;

				for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
				{
					std::uint32_t corners[] = { mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2] };

					// equal indices have equal positions too
					if (IsSame(positions[corners[0]], positions[corners[1]]) || IsSame(positions[corners[1]], positions[corners[2]])
						|| IsSame(positions[corners[2]], positions[corners[0]]))
						continue;

					if (isMirrored)
						std::swap(corners[1], corners[2]);

					for (const std::uint32_t corner : corners)
					{
						if (remap[corner] == unused)
						{
							remap[corner] = static_cast<std::uint32_t>(part.vertices.size());
							part.vertices.push_back(positions[corner]);
						}

						part.indices.push_back(remap[corner]);
					}
				}

				if (!part.indices.empty())
					parts.push_back(std::move(part));
			}
		}

		if (parts.empty())
			Fail(description.path, "it has no triangles");

		return parts;
	}

	// adds points behind the front of a flat part, or on both sides of one which faces both ways
	std::vector<XMFLOAT3> Thicken(const Part& part)
	{
		XMVECTOR sum = XMVectorZero();
		XMVECTOR largest = XMVectorZero();

		for (size_t i = 0; i < part.indices.size(); i += 3)
		{
			const XMVECTOR a = XMLoadFloat3(&part.vertices[part.indices[i]]);
			const XMVECTOR b = XMLoadFloat3(&part.vertices[part.indices[i + 1]]);
			const XMVECTOR c = XMLoadFloat3(&part.vertices[part.indices[i + 2]]);

			// points to the front, twice the area long
			const XMVECTOR normal = XMVector3Cross(b - a, c - a);
			sum += normal;

			if (XMVectorGetX(XMVector3LengthSq(normal)) > XMVectorGetX(XMVector3LengthSq(largest)))
				largest = normal;
		}

		if (XMVector3Equal(largest, XMVectorZero()))
			return part.vertices;

		XMVECTOR normal = XMVector3Normalize(largest);
		const float facing = XMVectorGetX(XMVector3Dot(sum, normal));

		if (facing < 0.0f)
			normal = XMVectorNegate(normal);

		XMVECTOR low = XMLoadFloat3(&part.vertices.front());
		XMVECTOR high = low;

		for (const XMFLOAT3& vertex : part.vertices)
		{
			low = XMVectorMin(low, XMLoadFloat3(&vertex));
			high = XMVectorMax(high, XMLoadFloat3(&vertex));
		}

		const float thickness = std::max(minFlatThickness, flatThicknessRatio * XMVectorGetX(XMVector3Length(high - low)));

		const bool isOneSided = std::fabs(facing) > 0.5f * XMVectorGetX(XMVector3Length(largest));
		const float front = isOneSided ? 0.0f : 0.5f * thickness;

		std::vector<XMFLOAT3> result;
		result.reserve(part.vertices.size() * 2);

		for (const XMFLOAT3& vertex : part.vertices)
			for (const float offset : { front, front - thickness })
			{
				XMFLOAT3& point = result.emplace_back();
				XMStoreFloat3(&point, XMLoadFloat3(&vertex) + XMVectorScale(normal, offset));
			}

		return result;
	}

	struct Cache
	{
		// asset, import scale, type, and the root scale if it was given
		using Key = std::tuple<AssetId, float, ModelShapeType, std::optional<std::tuple<float, float, float>>>;

		struct Entry
		{
			std::weak_ptr<const PhysicsShape> shape;
			ModelShapeDescription description;
		};

		std::map<Key, Entry> entries;
	};

	Cache& GetCache()
	{
		static Cache cache;

		return cache;
	}

	// throws for a model which isn't imported
	Cache::Key GetKey(const ModelShapeDescription& description, const std::optional<XMFLOAT3>& rootScale)
	{
		// the id is the same for every spelling of the path
		const AssetId asset = AssetLibrary::GetShared().Require(description.path, AssetType::Model);

		Cache::Key key{ asset, description.importScale, description.type, std::nullopt };

		if (rootScale)
			std::get<3>(key) = { rootScale->x, rootScale->y, rootScale->z };

		return key;
	}

	std::shared_ptr<const PhysicsShape> Find(const Cache::Key& key)
	{
		const auto found = GetCache().entries.find(key);

		return found == GetCache().entries.end() ? nullptr : found->second.shape.lock();
	}

	// values which are not numbers would break the order of the cache
	void CheckScales(const ModelShapeDescription& description)
	{
		const auto isFinite = [](const XMFLOAT3& value) { return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z); };

		if (!std::isfinite(description.importScale) || (description.rootScale && !isFinite(*description.rootScale)))
			Fail(description.path, "a scale is not finite");
	}
}

XMFLOAT3 ModelShapes::GetFileRootScale(const ModelData& model)
{
	XMFLOAT3 result = { 1.0f, 1.0f, 1.0f };

	// the root of an animated model is an entity of its own
	if (model.animations || model.nodes.empty())
		return result;

	XMVECTOR scale, rotation, position;

	if (XMMatrixDecompose(&scale, &rotation, &position, XMLoadFloat4x4(&model.nodes.front().transform)))
		XMStoreFloat3(&result, scale);

	return result;
}

std::shared_ptr<const PhysicsShape> ModelShapes::Build(const ModelData& model, const ModelShapeDescription& description)
{
	if (!(description.importScale > 0.0f) || !std::isfinite(description.importScale))
		Fail(description.path, "the import scale has to be positive");

	const std::vector<Part> parts = GetParts(model, description);

	switch (description.type)
	{
		case ModelShapeType::Mesh:
		{
			std::vector<XMFLOAT3> vertices;
			std::vector<std::uint32_t> indices;

			for (const Part& part : parts)
			{
				const std::uint32_t first = static_cast<std::uint32_t>(vertices.size());
				vertices.insert(vertices.end(), part.vertices.begin(), part.vertices.end());

				for (const std::uint32_t index : part.indices)
					indices.push_back(first + index);
			}

			return std::make_shared<PhysicsMeshShape>(vertices, indices);
		}

		case ModelShapeType::Convex:
		{
			std::vector<XMFLOAT3> points;

			for (const Part& part : parts)
				points.insert(points.end(), part.vertices.begin(), part.vertices.end());

			if (!PhysicsConvexShape::HasVolume(points))
				Fail(description.path, "it is flat, which a convex hull can't be. Use a mesh or convex parts");

			return std::make_shared<PhysicsConvexShape>(points);
		}

		case ModelShapeType::ConvexParts:
		{
			std::vector<PhysicsCompoundPart> hulls;

			for (const Part& part : parts)
			{
				const std::vector<XMFLOAT3> points = PhysicsConvexShape::HasVolume(part.vertices) ? part.vertices : Thicken(part);

				// still flat if its triangles have no area
				if (PhysicsConvexShape::HasVolume(points))
					hulls.push_back({ std::make_shared<PhysicsConvexShape>(points) });
			}

			if (hulls.empty())
				Fail(description.path, "its triangles have no area");

			return std::make_shared<PhysicsCompoundShape>(std::move(hulls));
		}
	}

	Fail(description.path, "unknown type of shape");
}

std::shared_ptr<const PhysicsShape> ModelShapes::GetShared(const ModelShapeDescription& description)
{
	return GetShared(description, [&description]() { return ModelContent::LoadShared(description.path); });
}

std::shared_ptr<const PhysicsShape> ModelShapes::GetShared(const ModelShapeDescription& description,
	const std::function<std::shared_ptr<const ModelData>()>& loadModel)
{
	CheckScales(description);

	const Cache::Key requested = GetKey(description, description.rootScale);

	Cache& cache = GetCache();
	std::erase_if(cache.entries, [](const auto& entry) { return entry.second.shape.expired(); });

	if (std::shared_ptr<const PhysicsShape> shape = Find(requested))
		return shape;

	const std::shared_ptr<const ModelData> loaded = loadModel();
	const ModelData& model = *loaded;

	ModelShapeDescription resolved = description;

	if (!resolved.rootScale)
		resolved.rootScale = GetFileRootScale(model);

	// the scale of the file, given or not, leads to the same shape
	std::shared_ptr<const PhysicsShape> shape = Find(GetKey(resolved, resolved.rootScale));

	if (!shape)
		shape = Build(model, resolved);

	return Share(description, resolved, std::move(shape));
}

std::shared_ptr<const PhysicsShape> ModelShapes::FindShared(const ModelShapeDescription& description)
{
	CheckScales(description);

	return Find(GetKey(description, description.rootScale));
}

std::shared_ptr<const PhysicsShape> ModelShapes::Share(const ModelShapeDescription& description, const ModelShapeDescription& resolved,
	std::shared_ptr<const PhysicsShape> shape)
{
	CheckScales(resolved);

	Cache& cache = GetCache();
	const Cache::Key key = GetKey(resolved, resolved.rootScale);

	if (std::shared_ptr<const PhysicsShape> shared = Find(key))
		shape = std::move(shared);
	else
		cache.entries[key] = { shape, resolved };

	if (!description.rootScale)
		cache.entries[GetKey(resolved, std::nullopt)] = { shape, resolved };

	return shape;
}

std::shared_ptr<const PhysicsShape> ModelShapes::GetShared(const Registry& registry, Entity root, ModelShapeType type)
{
	const ModelComponent* model = registry.TryGet<ModelComponent>(root);

	THROW_INTERNAL_ERROR_IF("Can't make a collision shape of an entity which has no ModelComponent", model == nullptr);

	return GetShared({ model->filePath, model->importScale, type, registry.Get<TransformComponent>(root).GetScale() });
}

std::optional<ModelShapeDescription> ModelShapes::FindDescription(const PhysicsShape& shape)
{
	for (const auto& [key, entry] : GetCache().entries)
		if (entry.shape.lock().get() == &shape)
			return entry.description;

	return std::nullopt;
}
