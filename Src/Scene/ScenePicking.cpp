#include "ScenePicking.h"

#include "Scene/Scene.h"
#include "Scene/MeshGeometry.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/ModelData.h"

#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/LodComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/WaterComponent.h"

#include "Assets/ModelContent.h"
#include "System/Log.h"
#include "Macros/ErrorMacros.h"
#include "Error/ErrorHandler.h"

#include <algorithm>

namespace
{
	// of barycentric coordinates, so that rays don't slip between two triangles
	constexpr float edgeTolerance = 0.00001f;

	DirectX::XMFLOAT3 ToFloat3(DirectX::FXMVECTOR vector)
	{
		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, vector);

		return result;
	}

	DirectX::XMVECTOR GetPoint(const PickRay& ray, float distance)
	{
		return DirectX::XMVectorMultiplyAdd(DirectX::XMLoadFloat3(&ray.direction), DirectX::XMVectorReplicate(distance), DirectX::XMLoadFloat3(&ray.origin));
	}

	// distance in lengths of the direction, which doesn't have to be 1
	std::optional<float> IntersectTriangle(DirectX::FXMVECTOR origin, DirectX::FXMVECTOR direction, DirectX::FXMVECTOR a, DirectX::GXMVECTOR b, DirectX::HXMVECTOR c)
	{
		const DirectX::XMVECTOR first = DirectX::XMVectorSubtract(b, a);
		const DirectX::XMVECTOR second = DirectX::XMVectorSubtract(c, a);
		const DirectX::XMVECTOR p = DirectX::XMVector3Cross(direction, second);
		const float determinant = DirectX::XMVectorGetX(DirectX::XMVector3Dot(first, p));

		// along the triangle, or it has no area
		if (std::fabs(determinant) < 1e-12f)
			return std::nullopt;

		const float inverse = 1.0f / determinant;
		const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(origin, a);
		const float u = DirectX::XMVectorGetX(DirectX::XMVector3Dot(offset, p)) * inverse;

		if (u < -edgeTolerance || u > 1.0f + edgeTolerance)
			return std::nullopt;

		const DirectX::XMVECTOR q = DirectX::XMVector3Cross(offset, first);
		const float v = DirectX::XMVectorGetX(DirectX::XMVector3Dot(direction, q)) * inverse;

		if (v < -edgeTolerance || u + v > 1.0f + edgeTolerance)
			return std::nullopt;

		const float distance = DirectX::XMVectorGetX(DirectX::XMVector3Dot(second, q)) * inverse;

		if (distance < 0.0f)
			return std::nullopt;

		return distance;
	}

	// turned to the side the ray comes from
	DirectX::XMFLOAT3 GetFacingNormal(DirectX::FXMVECTOR normal, const PickRay& ray)
	{
		const DirectX::XMVECTOR unit = DirectX::XMVector3Normalize(normal);
		const bool isAway = DirectX::XMVectorGetX(DirectX::XMVector3Dot(unit, DirectX::XMLoadFloat3(&ray.direction))) > 0.0f;

		return ToFloat3(isAway ? DirectX::XMVectorNegate(unit) : unit);
	}

	void KeepNearest(std::optional<RayHit>& nearest, const std::optional<RayHit>& hit)
	{
		if (hit && (!nearest || hit->distance < nearest->distance))
			nearest = hit;
	}

	// range of the ray inside of the box
	bool Clip(const float (&origin)[3], const float (&direction)[3], const float (&low)[3], const float (&high)[3], float& enter, float& exit, int& enterAxis)
	{
		enter = 0.0f;
		exit = FLT_MAX;
		enterAxis = -1;

		for (int axis = 0; axis < 3; axis++)
		{
			if (std::fabs(direction[axis]) < 1e-12f)
			{
				if (origin[axis] < low[axis] || origin[axis] > high[axis])
					return false;

				continue;
			}

			float first = (low[axis] - origin[axis]) / direction[axis];
			float second = (high[axis] - origin[axis]) / direction[axis];

			if (first > second)
				std::swap(first, second);

			if (first > enter)
			{
				enter = first;
				enterAxis = axis;
			}

			exit = (std::min)(exit, second);
		}

		return enter <= exit;
	}
}

ScreenView ScenePicking::GetView(const CameraComponent& camera, unsigned int width, unsigned int height)
{
	ScreenView view;
	DirectX::XMStoreFloat4x4(&view.view, camera.view);
	DirectX::XMStoreFloat4x4(&view.projection, camera.projection);
	view.size = { static_cast<float>(width), static_cast<float>(height) };

	return view;
}

PickRay ScenePicking::GetRay(const ScreenView& view, DirectX::XMFLOAT2 point)
{
	THROW_INTERNAL_ERROR_IF("A screen view has to have a size", !(view.size.x > 0.0f) || !(view.size.y > 0.0f));

	DirectX::XMVECTOR determinant;
	const DirectX::XMMATRIX inverse = DirectX::XMMatrixInverse(&determinant, DirectX::XMLoadFloat4x4(&view.view) * DirectX::XMLoadFloat4x4(&view.projection));

	THROW_INTERNAL_ERROR_IF("A screen view has no camera matrices", DirectX::XMVectorGetX(determinant) == 0.0f);

	const float x = 2.0f * point.x / view.size.x - 1.0f;
	const float y = 1.0f - 2.0f * point.y / view.size.y;

	const DirectX::XMVECTOR nearPoint = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(x, y, 0.0f, 1.0f), inverse);
	const DirectX::XMVECTOR farPoint = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(x, y, 1.0f, 1.0f), inverse);

	PickRay ray;
	ray.origin = ToFloat3(nearPoint);
	ray.direction = ToFloat3(DirectX::XMVector3Normalize(DirectX::XMVectorSubtract(farPoint, nearPoint)));

	return ray;
}

std::optional<DirectX::XMFLOAT3> ScenePicking::ToScreen(const ScreenView& view, DirectX::XMFLOAT3 position)
{
	const DirectX::XMVECTOR inView = DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&position), DirectX::XMLoadFloat4x4(&view.view));

	DirectX::XMFLOAT4 clip;
	DirectX::XMStoreFloat4(&clip, DirectX::XMVector4Transform(DirectX::XMVectorSetW(inView, 1.0f), DirectX::XMLoadFloat4x4(&view.projection)));

	if (!(clip.w > 0.0f) || clip.z < 0.0f)
		return std::nullopt;

	return DirectX::XMFLOAT3{
		(clip.x / clip.w + 1.0f) * 0.5f * view.size.x,
		(1.0f - clip.y / clip.w) * 0.5f * view.size.y,
		DirectX::XMVectorGetZ(inView) };
}

float ScenePicking::GetWorldSize(const ScreenView& view, DirectX::XMFLOAT3 position, float pixels)
{
	const DirectX::XMVECTOR inView = DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&position), DirectX::XMLoadFloat4x4(&view.view));

	// w of the clip position: the depth with a perspective projection, 1 with an orthographic one
	const float w = DirectX::XMVectorGetZ(inView) * view.projection._34 + view.projection._44;

	return (std::max)(pixels * 2.0f * w / (view.projection._22 * view.size.y), 0.0f);
}

std::optional<RayHit> ScenePicking::IntersectBox(const PickRay& ray, const BoundingBox& box)
{
	const float origin[3] = { ray.origin.x, ray.origin.y, ray.origin.z };
	const float direction[3] = { ray.direction.x, ray.direction.y, ray.direction.z };
	const float low[3] = { box.min.x, box.min.y, box.min.z };
	const float high[3] = { box.max.x, box.max.y, box.max.z };

	// an empty box
	if (low[0] > high[0] || low[1] > high[1] || low[2] > high[2])
		return std::nullopt;

	float enter, exit;
	int axis;

	if (!Clip(origin, direction, low, high, enter, exit, axis))
		return std::nullopt;

	RayHit hit;
	hit.distance = enter;

	if (axis >= 0)
	{
		float normal[3] = {};
		normal[axis] = direction[axis] > 0.0f ? -1.0f : 1.0f;
		hit.normal = DirectX::XMFLOAT3{ normal[0], normal[1], normal[2] };
	}

	return hit;
}

std::optional<RayHit> ScenePicking::IntersectSphere(const PickRay& ray, DirectX::XMFLOAT3 center, float radius)
{
	const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&ray.origin), DirectX::XMLoadFloat3(&center));
	const float along = DirectX::XMVectorGetX(DirectX::XMVector3Dot(offset, DirectX::XMLoadFloat3(&ray.direction)));
	const float outside = DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(offset)) - radius * radius;

	if (outside <= 0.0f)
		return RayHit{};

	const float discriminant = along * along - outside;

	// passes, or the sphere is behind
	if (discriminant < 0.0f || along > 0.0f)
		return std::nullopt;

	RayHit hit;
	hit.distance = -along - std::sqrt(discriminant);
	hit.normal = ToFloat3(DirectX::XMVector3Normalize(DirectX::XMVectorSubtract(GetPoint(ray, hit.distance), DirectX::XMLoadFloat3(&center))));

	return hit;
}

std::optional<RayHit> ScenePicking::IntersectTriangles(const PickRay& ray, std::span<const DirectX::XMFLOAT3> positions,
	std::span<const std::uint32_t> indices, const DirectX::XMMATRIX& transform)
{
	DirectX::XMVECTOR determinant;
	const DirectX::XMMATRIX inverse = DirectX::XMMatrixInverse(&determinant, transform);

	// scaled to nothing
	if (DirectX::XMVectorGetX(determinant) == 0.0f)
		return std::nullopt;

	// in the space of the vertices. Not normalized, so that distances stay those of the world
	const DirectX::XMVECTOR origin = DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&ray.origin), inverse);
	const DirectX::XMVECTOR direction = DirectX::XMVector3TransformNormal(DirectX::XMLoadFloat3(&ray.direction), inverse);

	float nearest = FLT_MAX;
	size_t nearestTriangle = 0;

	for (size_t i = 0; i + 2 < indices.size(); i += 3)
	{
		const std::optional<float> distance = IntersectTriangle(origin, direction, DirectX::XMLoadFloat3(&positions[indices[i]]),
			DirectX::XMLoadFloat3(&positions[indices[i + 1]]), DirectX::XMLoadFloat3(&positions[indices[i + 2]]));

		if (distance && *distance < nearest)
		{
			nearest = *distance;
			nearestTriangle = i;
		}
	}

	if (nearest == FLT_MAX)
		return std::nullopt;

	const DirectX::XMVECTOR a = DirectX::XMLoadFloat3(&positions[indices[nearestTriangle]]);
	const DirectX::XMVECTOR normal = DirectX::XMVector3Cross(
		DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&positions[indices[nearestTriangle + 1]]), a),
		DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&positions[indices[nearestTriangle + 2]]), a));

	RayHit hit;
	hit.distance = nearest;
	hit.normal = GetFacingNormal(DirectX::XMVector3TransformNormal(normal, DirectX::XMMatrixTranspose(inverse)), ray);

	return hit;
}

std::optional<RayHit> ScenePicking::IntersectTerrain(const PickRay& ray, const TerrainTileData& tile, DirectX::XMFLOAT3 corner)
{
	// in the space of the tile
	const float origin[3] = { ray.origin.x - corner.x, ray.origin.y - corner.y, ray.origin.z - corner.z };
	const float direction[3] = { ray.direction.x, ray.direction.y, ray.direction.z };
	const float low[3] = { 0.0f, tile.lowestHeight - 0.01f, 0.0f };
	const float high[3] = { tile.size, tile.lowestHeight + tile.heightRange + 0.01f, tile.size };

	float enter, exit;
	int axis;

	if (!Clip(origin, direction, low, high, enter, exit, axis))
		return std::nullopt;

	const int cellCount = static_cast<int>(tile.GetCellCount());
	const float cellSize = tile.GetCellSize();

	// along x and z: the cell, and the distance at which the ray leaves it
	int cell[2];
	int step[2];
	float next[2];
	float delta[2];

	for (int i = 0; i < 2; i++)
	{
		const int a = i * 2;

		cell[i] = std::clamp(static_cast<int>(std::floor((origin[a] + direction[a] * enter) / cellSize)), 0, cellCount - 1);
		step[i] = direction[a] > 0.0f ? 1 : -1;

		const bool isAlong = std::fabs(direction[a]) >= 1e-12f;
		next[i] = isAlong ? (static_cast<float>(cell[i] + (step[i] > 0 ? 1 : 0)) * cellSize - origin[a]) / direction[a] : FLT_MAX;
		delta[i] = isAlong ? cellSize / std::fabs(direction[a]) : FLT_MAX;
	}

	const DirectX::XMVECTOR localOrigin = DirectX::XMVectorSet(origin[0], origin[1], origin[2], 1.0f);
	const DirectX::XMVECTOR localDirection = DirectX::XMLoadFloat3(&ray.direction);

	while (cell[0] >= 0 && cell[0] < cellCount && cell[1] >= 0 && cell[1] < cellCount)
	{
		const std::uint32_t x = static_cast<std::uint32_t>(cell[0]);
		const std::uint32_t z = static_cast<std::uint32_t>(cell[1]);

		if (!tile.IsHoleCell(x, z))
		{
			const auto corners = [&](std::uint32_t atX, std::uint32_t atZ)
				{
					return DirectX::XMVectorSet(static_cast<float>(atX) * cellSize, tile.GetSampleHeight(atX, atZ), static_cast<float>(atZ) * cellSize, 1.0f);
				};

			const DirectX::XMVECTOR start = corners(x, z);
			const DirectX::XMVECTOR end = corners(x + 1, z + 1);
			std::optional<RayHit> nearest;

			for (const DirectX::XMVECTOR other : { corners(x + 1, z), corners(x, z + 1) })
			{
				const std::optional<float> distance = IntersectTriangle(localOrigin, localDirection, start, other, end);

				if (!distance || (nearest && nearest->distance <= *distance))
					continue;

				DirectX::XMVECTOR normal = DirectX::XMVector3Normalize(DirectX::XMVector3Cross(DirectX::XMVectorSubtract(other, start), DirectX::XMVectorSubtract(end, start)));

				if (DirectX::XMVectorGetY(normal) < 0.0f)
					normal = DirectX::XMVectorNegate(normal);

				nearest = RayHit{ *distance, ToFloat3(normal) };
			}

			if (nearest)
				return nearest;
		}

		const int nearer = next[0] < next[1] ? 0 : 1;

		if (next[nearer] > exit)
			break;

		cell[nearer] += step[nearer];
		next[nearer] += delta[nearer];
	}

	return std::nullopt;
}

std::vector<PickHit> ScenePicker::Pick(const Scene& scene, const ScreenView& view, DirectX::XMFLOAT2 point, const PickOptions& options)
{
	const PickRay ray = ScenePicking::GetRay(view, point);
	const Registry& registry = scene.GetRegistry();

	std::vector<std::pair<std::uint64_t, PickHit>> found; // with the id, for the order of equal distances

	registry.ForEach<TransformComponent>([&](Entity entity, const TransformComponent& transform)
		{
			if (!scene.IsAlive(entity) || (options.isPickable && !options.isPickable(entity)))
				return;

			const DirectX::XMMATRIX world = transform.GetWorldTransform();
			const DirectX::XMFLOAT3 position = ToFloat3(world.r[3]);

			std::optional<RayHit> nearest;
			PickAccuracy accuracy = PickAccuracy::Triangle;
			bool hasShape = false;
			unsigned int mesh = 0;

			if (const TerrainComponent* terrain = registry.TryGet<TerrainComponent>(entity); terrain != nullptr && terrain->tile != nullptr)
			{
				hasShape = true;
				nearest = ScenePicking::IntersectTerrain(ray, *terrain->tile, position);
			}
			else if (const WaterComponent* water = registry.TryGet<WaterComponent>(entity))
			{
				hasShape = true;

				// only turned around Y, never scaled
				const float yaw = std::atan2(-DirectX::XMVectorGetZ(world.r[0]), DirectX::XMVectorGetX(world.r[0]));
				const float x = water->size.x * 0.5f;
				const float z = water->size.y * 0.5f;

				const DirectX::XMFLOAT3 corners[4] = { { -x, 0.0f, -z }, { x, 0.0f, -z }, { x, 0.0f, z }, { -x, 0.0f, z } };
				constexpr std::uint32_t indices[6] = { 0, 1, 2, 0, 2, 3 };

				nearest = ScenePicking::IntersectTriangles(ray, corners, indices,
					DirectX::XMMatrixRotationY(yaw) * DirectX::XMMatrixTranslation(position.x, position.y, position.z));
			}
			else
				nearest = IntersectMeshes(scene, entity, ray, accuracy, hasShape, mesh);

			if (!hasShape && options.markerRadius > 0.0f)
			{
				const std::optional<DirectX::XMFLOAT3> onScreen = ScenePicking::ToScreen(view, position);

				// not what is behind or around the camera, such as the camera itself
				if (onScreen)
				{
					accuracy = PickAccuracy::Marker;
					nearest = ScenePicking::IntersectSphere(ray, position, ScenePicking::GetWorldSize(view, position, options.markerRadius));

					if (nearest)
						nearest->normal.reset();
				}
			}

			if (!nearest)
				return;

			PickHit hit;
			hit.entity = entity;
			hit.distance = nearest->distance;
			hit.point = ToFloat3(GetPoint(ray, nearest->distance));
			hit.normal = nearest->normal;
			hit.accuracy = accuracy;
			hit.mesh = mesh;

			const IdComponent* id = registry.TryGet<IdComponent>(entity);

			found.emplace_back(id != nullptr ? id->id : 0, hit);
		});

	std::ranges::sort(found, [](const auto& first, const auto& second)
		{
			return std::tie(first.second.distance, first.first) < std::tie(second.second.distance, second.first);
		});

	std::vector<PickHit> hits;
	hits.reserve(found.size());

	for (const auto& [id, hit] : found)
		hits.push_back(hit);

	return hits;
}

void ScenePicker::Clear()
{
	m_models.clear();
}

std::optional<RayHit> ScenePicker::IntersectMeshes(const Scene& scene, Entity entity, const PickRay& ray, PickAccuracy& accuracy, bool& hasMesh,
	unsigned int& hitMesh)
{
	const Registry& registry = scene.GetRegistry();
	const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);
	const MeshComponent* mesh = registry.TryGet<MeshComponent>(entity);

	// the ball of a light and the lines of a camera only show where they are
	const auto isGizmo = [](const MeshSource& source)
		{
			return source.type == MeshSourceType::LightSphere || source.type == MeshSourceType::CameraFrustum;
		};

	if (sources != nullptr && !sources->meshes.empty() && std::ranges::all_of(sources->meshes, isGizmo))
		return std::nullopt;

	const bool isPlaced = mesh != nullptr && mesh->initialized && mesh->sceneIndex < scene.GetWorldBounds().size();

	if (sources == nullptr && !isPlaced)
		return std::nullopt;

	hasMesh = true;

	// of the level of detail which is shown
	std::vector<unsigned int> shown;

	if (const LodComponent* lod = registry.TryGet<LodComponent>(entity); lod != nullptr && !lod->levels.empty())
	{
		const unsigned int level = scene.GetLevelOfDetail(entity).value_or(0);

		if (level >= lod->levels.size())
			return std::nullopt; // culled

		shown = lod->levels[level].meshes;
	}

	std::optional<RayHit> box;

	if (isPlaced)
	{
		box = ScenePicking::IntersectBox(ray, scene.GetWorldBounds()[mesh->sceneIndex]);

		if (!box)
			return std::nullopt;
	}

	// skinned meshes and vertices which a shader moves are not where the data has them
	const bool isMoved = registry.Has<SkinComponent>(entity) || registry.Has<SurfaceShapeComponent>(entity);

	if (sources != nullptr && !isMoved)
	{
		const DirectX::XMMATRIX world = registry.Get<TransformComponent>(entity).GetWorldTransform();

		std::optional<RayHit> nearest;
		bool isComplete = true;

		for (unsigned int i = 0; i < sources->meshes.size(); i++)
		{
			const MeshSource& source = sources->meshes[i];

			if (!shown.empty() && std::ranges::find(shown, i) == shown.end())
				continue;

			const std::optional<float> before = nearest ? std::optional(nearest->distance) : std::nullopt;

			if (source.type == MeshSourceType::Primitive)
			{
				const AudioMeshDescription triangles = PrimitiveMesh::GetAudioMesh(source.primitive, {});

				KeepNearest(nearest, ScenePicking::IntersectTriangles(ray, triangles.vertices, triangles.indices, world));
			}
			else if (source.type == MeshSourceType::Generated && source.geometry != nullptr)
			{
				std::vector<DirectX::XMFLOAT3> positions;
				positions.reserve(source.geometry->GetVertices().size());

				for (const MeshVertex& vertex : source.geometry->GetVertices())
					positions.push_back(vertex.position);

				KeepNearest(nearest, ScenePicking::IntersectTriangles(ray, positions, source.geometry->GetIndices(), world));
			}
			else if (source.type == MeshSourceType::ModelMesh)
			{
				const ModelData* model = GetModel(source.path);
				std::uint32_t node = source.node;

				// the number of the node changes with the file, its name finds it
				if (model != nullptr && (node >= model->nodes.size() || model->nodes[node].name != source.nodeName))
					node = static_cast<std::uint32_t>(std::ranges::find(model->nodes, source.nodeName, &ModelNodeData::name) - model->nodes.begin());

				if (model == nullptr || node >= model->nodes.size() || source.mesh >= model->nodes[node].meshes.size())
				{
					isComplete = false;
					continue;
				}

				const MeshData& data = model->meshes[model->nodes[node].meshes[source.mesh]];

				KeepNearest(nearest, ScenePicking::IntersectTriangles(ray, data.positions, data.indices,
					DirectX::XMMatrixScaling(source.importScale, source.importScale, source.importScale) * world));
			}
			else
				isComplete = false;

			if (nearest && (!before || nearest->distance < *before))
				hitMesh = i;
		}

		if (isComplete || nearest)
			return nearest;
	}

	accuracy = PickAccuracy::Box;

	return box;
}

const ModelData* ScenePicker::GetModel(const std::string& path)
{
	const auto [entry, isNew] = m_models.try_emplace(path);

	if (isNew)
	{
		try
		{
			entry->second = ModelContent::LoadShared(path);
		}
		catch (ErrorHandler::Exception& error)
		{
			Log::Write(LogLevel::Warning, "picking", "Model is picked by its box, its triangles can't be loaded: " + std::string(error.what()));
		}
		catch (const std::exception& error)
		{
			Log::Write(LogLevel::Warning, "picking", "Model is picked by its box, its triangles can't be loaded: " + std::string(error.what()));
		}
	}

	return entry->second.get();
}
