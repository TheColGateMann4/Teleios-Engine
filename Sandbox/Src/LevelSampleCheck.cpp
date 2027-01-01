#include "LevelSampleCheck.h"

#include "HeadlessApplication.h"
#include "Assets/AssetLibrary.h"
#include "Physics/PhysicsShape.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/AudioGeometryComponent.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>

namespace
{
	constexpr int serverSteps = 180;
	constexpr float serverStepTime = 1.0f / 60.0f;

	// FNV-1a
	struct Hash
	{
		std::uint64_t value = 14695981039346656037ull;

		void Add(const void* data, size_t size)
		{
			for (size_t i = 0; i < size; i++)
				value = (value ^ static_cast<const unsigned char*>(data)[i]) * 1099511628211ull;
		}

		// only for types without padding
		template<class T>
		void Add(const T& object)
		{
			Add(&object, sizeof(object));
		}

		template<class T>
		void Add(const std::vector<T>& objects)
		{
			Add(objects.size());
			Add(objects.data(), objects.size() * sizeof(T));
		}
	};

	void AddShape(Hash& hash, const PhysicsShape& shape)
	{
		hash.Add(shape.GetType());

		switch (shape.GetType())
		{
			case PhysicsShapeType::Box:
				hash.Add(static_cast<const PhysicsBoxShape&>(shape).GetHalfExtents());
				break;

			case PhysicsShapeType::Sphere:
				hash.Add(static_cast<const PhysicsSphereShape&>(shape).GetRadius());
				break;

			case PhysicsShapeType::Capsule:
				hash.Add(static_cast<const PhysicsCapsuleShape&>(shape).GetRadius());
				hash.Add(static_cast<const PhysicsCapsuleShape&>(shape).GetHeight());
				break;

			case PhysicsShapeType::Pyramid:
				hash.Add(static_cast<const PhysicsPyramidShape&>(shape).GetHalfExtents());
				break;

			case PhysicsShapeType::Convex:
				hash.Add(static_cast<const PhysicsConvexShape&>(shape).GetPoints());
				break;

			case PhysicsShapeType::Mesh:
				hash.Add(static_cast<const PhysicsMeshShape&>(shape).GetVertices());
				hash.Add(static_cast<const PhysicsMeshShape&>(shape).GetIndices());
				break;

			case PhysicsShapeType::HeightField:
				hash.Add(static_cast<const PhysicsHeightFieldShape&>(shape).GetHeights());
				break;

			case PhysicsShapeType::Compound:
				for (const PhysicsCompoundPart& part : static_cast<const PhysicsCompoundShape&>(shape).GetParts())
				{
					AddShape(hash, *part.shape);
					hash.Add(part.position);
					hash.Add(part.rotation);
				}
				break;

			default:
				THROW_INTERNAL_ERROR("Unknown physics shape type");
		}
	}

	std::vector<std::byte> GetLevelFile()
	{
		const AssetLibrary& library = AssetLibrary::GetShared();

		return library.Load(library.Require(LevelSample::scenePath, AssetType::Scene), AssetType::Scene, SceneFile::version);
	}

	class LevelServer : public HeadlessApplication
	{
	public:
		LevelServer(const std::optional<AudioSystemOptions>& audioOptions)
			:
			HeadlessApplication(audioOptions)
		{

		}

		LevelServer(const LevelServer&) = delete;
		LevelServer(LevelServer&&) = delete;
		LevelServer& operator=(const LevelServer&) = delete;
		LevelServer& operator=(LevelServer&&) = delete;

	public:
		using HeadlessApplication::scene;

		SceneLoadResult result;
		double loadSeconds = 0.0;

	protected:
		virtual void InitializeScene() override
		{
			const auto start = std::chrono::steady_clock::now();

			result = SceneFile::LoadAsset(scene, LevelSample::scenePath, { nullptr, physics.get(), audio.get() });

			loadSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		}
	};

	// moving bodies and the height of the lowest one
	std::pair<size_t, float> GetLowestBody(const Scene& scene)
	{
		std::pair<size_t, float> lowest = { 0, 0.0f };

		scene.GetRegistry().ForEach<PhysicsComponent>([&](Entity, const PhysicsComponent& physics)
			{
				if (physics.body->GetMotionType() != PhysicsMotionType::Dynamic)
					return;

				const float height = physics.body->GetPose().position.y;

				lowest.second = lowest.first == 0 ? height : (std::min)(lowest.second, height);
				lowest.first++;
			});

		return lowest;
	}

	void RemoveAudio(Scene& scene)
	{
		Registry& registry = scene.GetRegistry();

		for (const Entity entity : std::vector<Entity>(scene.GetRootEntities()))
		{
			std::vector<Entity> open = { entity };

			while (!open.empty())
			{
				const Entity current = open.back();
				open.pop_back();

				const std::vector<Entity>& children = registry.Get<HierarchyComponent>(current).children;
				open.insert(open.end(), children.begin(), children.end());

				if (registry.Has<AudioSourceComponent>(current))
					registry.Remove<AudioSourceComponent>(current);

				if (registry.Has<AudioGeometryComponent>(current))
					registry.Remove<AudioGeometryComponent>(current);

				if (registry.Has<AudioReverbVolumeComponent>(current))
					registry.Remove<AudioReverbVolumeComponent>(current);
			}
		}
	}
}

std::string LevelCheck::ToText() const
{
	return std::format("entities {} hash {:016x}, bodies {} hash {:016x}", entities, entityHash, bodies, bodyHash);
}

LevelCheck CheckLevel(const Scene& scene)
{
	const Registry& registry = scene.GetRegistry();

	std::vector<std::pair<std::uint64_t, Entity>> entities; // by id

	registry.ForEach<IdComponent>([&](Entity entity, const IdComponent& id)
		{
			if (scene.IsAlive(entity))
				entities.emplace_back(id.id, entity);
		});

	std::ranges::sort(entities, {}, [](const auto& entry) { return entry.first; });

	Hash entityHash;
	Hash bodyHash;
	LevelCheck check;

	for (const auto& [id, entity] : entities)
	{
		const std::string name = scene.GetDisplayName(entity);

		entityHash.Add(id);
		entityHash.Add(name.size());
		entityHash.Add(name.data(), name.size());
		check.entities++;

		const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity);

		if (physics == nullptr)
			continue;

		const PhysicsBody& body = *physics->body;
		const PhysicsPose pose = body.GetPose();

		bodyHash.Add(id);
		bodyHash.Add(body.GetMotionType());
		bodyHash.Add(body.GetLayer());
		bodyHash.Add(body.GetMass());
		AddShape(bodyHash, *physics->description.shape);
		bodyHash.Add(pose.position);
		bodyHash.Add(pose.rotation);
		check.bodies++;
	}

	check.entityHash = entityHash.value;
	check.bodyHash = bodyHash.value;

	return check;
}

bool IsSavedAsLevelFile(const Scene& scene)
{
	const SceneSaveResult saved = SceneFile::Save(scene);

	return saved.issues.empty() && saved.data == GetLevelFile();
}

bool RunLevelServer(LevelCheck& check)
{
	// the server has no audio system, so the audio components of the level are left out of it
	LevelServer server(std::nullopt);
	server.Initialize();

	check = CheckLevel(server.scene);

	std::printf("server: loaded in %.1f ms, issues %zu\n", server.loadSeconds * 1000.0, server.result.issues.size());

	for (const std::string& issue : server.result.issues)
		std::printf("server:   %s\n", issue.c_str());

	std::printf("server check: %s\n", check.ToText().c_str());

	// what the file has besides audio has to be in the scene of the server, bit for bit: the same file is loaded
	// with an offline audio system, which gives the bytes of the file, and again without its audio components
	LevelServer whole(HeadlessApplication::GetOfflineAudioOptions());
	whole.Initialize();

	const bool isWholeSame = IsSavedAsLevelFile(whole.scene);
	const bool hasSameCheck = CheckLevel(whole.scene) == check;

	RemoveAudio(whole.scene);
	const bool isServerSame = SceneFile::Save(whole.scene).data == SceneFile::Save(server.scene).data;

	std::printf("server: loaded with audio saves to the bytes of the file: %s\n", isWholeSame ? "yes" : "NO");
	std::printf("server: saves to the same bytes as that without its audio: %s, same check: %s\n",
		isServerSame ? "yes" : "NO", hasSameCheck ? "yes" : "NO");

	for (int i = 0; i < serverSteps; i++)
		server.Step(serverStepTime);

	// the ground is at height 0, what is far below fell through a collider
	const auto [movingCount, lowest] = GetLowestBody(server.scene);
	const bool isResting = movingCount > 0 && lowest > -0.5f;

	std::printf("server: %d steps, lowest of %zu moving bodies at %.2f m, above the ground: %s\n",
		serverSteps, movingCount, lowest, isResting ? "yes" : "NO");
	std::fflush(stdout);

	return isWholeSame && isServerSame && hasSameCheck && isResting;
}
