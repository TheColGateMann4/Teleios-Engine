#include "EditorObjects.h"

#include "EditorWorld.h"

#include "Scene/Scene.h"
#include "Scene/SceneObjects.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <algorithm>
#include <cfloat>
#include <format>
#include <unordered_set>

namespace
{
	using DirectX::XMFLOAT3;


	Entity GetParent(const Scene& scene, Entity entity)
	{
		return scene.GetRegistry().Get<HierarchyComponent>(entity).parent;
	}

	// makes the group and moves the entities into it as one step
	class GroupCommand : public EditorCommand
	{
	public:
		GroupCommand(std::vector<std::uint64_t> ids)
			:
			m_ids(std::move(ids))
		{

		}

		virtual bool Do(EditorContext& context) override
		{
			if (!m_create)
				m_create = std::make_unique<EditorCreateCommand>([ids = m_ids](EditorContext& context) { return MakeGroup(context, ids); });

			if (!m_create->Do(context))
				return false;

			if (!m_move)
				m_move = std::make_unique<EditorReparentCommand>(m_ids, m_create->GetIds().front());

			m_move->Do(context);

			return true;
		}

		virtual void Undo(EditorContext& context) override
		{
			m_move->Undo(context);
			m_create->Undo(context);
		}

		virtual size_t GetSize() const override
		{
			return sizeof(*this) + (m_create ? m_create->GetSize() : 0) + (m_move ? m_move->GetSize() : 0);
		}

		virtual bool ChangesTree() const override
		{
			return true;
		}

		std::uint64_t GetId() const
		{
			return m_create->GetIds().front();
		}

	private:
		// an empty entity in the middle, beside the others if they have one parent
		static std::vector<Entity> MakeGroup(EditorContext& context, const std::vector<std::uint64_t>& ids)
		{
			Scene& scene = context.scene;

			std::vector<Entity> entities;

			for (const std::uint64_t id : ids)
				if (const Entity entity = context.find(id); !entity.IsNull())
					entities.push_back(entity);

			if (entities.empty())
				return {};

			DirectX::XMVECTOR middle = DirectX::XMVectorZero();
			Entity parent = GetParent(scene, entities.front());

			for (const Entity entity : entities)
			{
				middle = DirectX::XMVectorAdd(middle, EditorWorld::Get(scene.GetRegistry(), entity).r[3]);

				if (GetParent(scene, entity) != parent)
					parent = {};
			}

			middle = DirectX::XMVectorScale(middle, 1.0f / static_cast<float>(entities.size()));

			if (!parent.IsNull())
				middle = DirectX::XMVector3TransformCoord(middle, DirectX::XMMatrixInverse(nullptr, EditorWorld::Get(scene.GetRegistry(), parent)));

			const Entity group = scene.CreateEntity("Group");

			XMFLOAT3 position;
			DirectX::XMStoreFloat3(&position, middle);
			scene.GetRegistry().Get<TransformComponent>(group).SetPosition(position);

			if (!parent.IsNull())
				scene.SetParent(group, parent);

			return { group };
		}

	private:
		std::vector<std::uint64_t> m_ids;
		std::unique_ptr<EditorCreateCommand> m_create;
		std::unique_ptr<EditorReparentCommand> m_move;
	};
}

std::vector<Entity> EditorObjects::GetRoots(const Scene& scene, std::span<const Entity> entities)
{
	const std::unordered_set<Entity> listed(entities.begin(), entities.end());
	std::vector<Entity> roots;

	for (const Entity entity : entities)
	{
		Entity above = GetParent(scene, entity);

		while (!above.IsNull() && !listed.contains(above))
			above = GetParent(scene, above);

		if (above.IsNull())
			roots.push_back(entity);
	}

	return roots;
}

float EditorObjects::GetHeight(std::string_view name)
{
	if (name == "Point light" || name == "Spot light")
		return 2.5f;

	if (name == "Directional light")
		return 4.0f;

	if (name == "Camera")
		return 1.7f;

	if (name == "Sound" || name == "Particle effect")
		return 1.0f;

	// half of their size
	if (name == "Trigger box")
		return 0.5f;

	if (name == "Reverb volume")
		return 2.0f;

	// not in the surface itself
	if (name == "Plane" || name == "Water")
		return 0.01f;

	return 0.0f;
}

bool EditorObjects::Create(EditorDocument& document, std::string_view name, XMFLOAT3 point, std::string asset)
{
	SceneObjects::Options options;
	options.position = { point.x, point.y + GetHeight(name), point.z };
	options.asset = std::move(asset);

	return document.Create([name = std::string(name), options = std::move(options)](EditorContext& context)
		{
			SceneObjects::Result result = SceneObjects::Create(context.scene, name, context.load, options);

			for (std::string& issue : result.issues)
				context.issues.push_back(std::move(issue));

			return result.root.IsNull() ? std::vector<Entity>() : std::vector<Entity>{ result.root };
		});
}

bool EditorObjects::Settle(EditorDocument& document, std::span<const std::uint64_t> ids, float height)
{
	Scene& scene = document.GetScene();
	Registry& registry = scene.GetRegistry();

	for (const std::uint64_t id : ids)
	{
		const Entity root = document.Find(id);

		if (root.IsNull())
			continue;

		float lowest = FLT_MAX;
		std::vector<Entity> open = { root };

		for (size_t i = 0; i < open.size(); i++)
		{
			const std::vector<Entity>& children = registry.Get<HierarchyComponent>(open[i]).children;
			open.insert(open.end(), children.begin(), children.end());

			const MeshComponent* mesh = registry.TryGet<MeshComponent>(open[i]);

			if (mesh == nullptr || !scene.IsAlive(open[i]))
				continue;

			if (!mesh->initialized || mesh->sceneIndex >= scene.GetWorldBounds().size())
				return false;

			const BoundingBox& bounds = scene.GetWorldBounds()[mesh->sceneIndex];

			if (bounds.min.y <= bounds.max.y)
				lowest = (std::min)(lowest, bounds.min.y);
		}

		if (lowest == FLT_MAX || !GetParent(scene, root).IsNull())
			continue;

		TransformComponent& transform = registry.Get<TransformComponent>(root);
		XMFLOAT3 position = transform.GetPosition();
		position.y += height - lowest;
		transform.SetPosition(position);
		scene.MoveBodiesToEntities();
	}

	document.NotifyChanged();

	return true;
}

bool EditorObjects::Duplicate(EditorDocument& document)
{
	const std::vector<Entity> selected = document.GetSelectedEntities();

	if (selected.empty())
		return false;

	return document.Create([selected](EditorContext& context)
		{
			context.scene.MoveBodiesToEntities();

			SceneLoadResult result = SceneFragment::Capture(context.scene, selected, context.load.assets).Duplicate(context.scene, context.load);

			for (std::string& issue : result.issues)
				context.issues.push_back(std::move(issue));

			return result.roots;
		});
}

bool EditorObjects::Group(EditorDocument& document)
{
	const std::vector<Entity> roots = GetRoots(document.GetScene(), document.GetSelectedEntities());

	std::vector<std::uint64_t> ids;

	for (const Entity entity : roots)
	{
		if (document.GetScene().GetRegistry().Has<PhysicsComponent>(entity))
		{
			document.Report(std::format("{} has a physics body, which only entities without a parent can have: it can't be grouped",
				document.GetScene().GetDisplayName(entity)));
			return false;
		}

		ids.push_back(GetEntityId(document.GetScene(), entity));
	}

	if (ids.empty())
		return false;

	std::unique_ptr<GroupCommand> command = std::make_unique<GroupCommand>(std::move(ids));
	const GroupCommand* added = command.get();

	if (!document.Execute(std::move(command)))
		return false;

	document.Select(added->GetId());

	return true;
}

bool EditorClipboard::Copy(EditorDocument& document)
{
	const Scene& scene = document.GetScene();
	const std::vector<Entity> roots = EditorObjects::GetRoots(scene, document.GetSelectedEntities());

	if (roots.empty())
		return false;

	Clear();
	document.GetScene().MoveBodiesToEntities();

	try
	{
		m_fragment = SceneFragment::Capture(scene, roots, document.GetContext().assets);

		for (const std::string& issue : m_fragment->GetIssues())
			document.Report("Not copied: " + issue);

		for (const Entity entity : roots)
		{
			Root root;
			root.prefab = Prefab::CreateFromEntity(scene, entity, document.GetContext().assets).prefab;

			DirectX::XMVECTOR scale, rotation, position;

			if (DirectX::XMMatrixDecompose(&scale, &rotation, &position, EditorWorld::Get(scene.GetRegistry(), entity)))
			{
				DirectX::XMStoreFloat3(&root.scale, scale);
				DirectX::XMStoreFloat4(&root.rotation, rotation);
				DirectX::XMStoreFloat3(&root.position, position);
			}

			if (const Entity parent = GetParent(scene, entity); !parent.IsNull())
				root.parent = GetEntityId(scene, parent);

			m_roots.push_back(std::move(root));
		}
	}
	catch (const ErrorHandler::Exception& exception)
	{
		document.Report(std::format("It can't be copied: {}", exception.what()));
		Clear();

		return false;
	}

	m_loadCount = document.GetLoadCount();

	return true;
}

bool EditorClipboard::Paste(EditorDocument& document)
{
	if (IsEmpty())
		return false;

	const bool isSameScene = m_loadCount == document.GetLoadCount()
		&& std::ranges::all_of(m_roots, [&](const Root& root) { return !root.parent || !document.Find(*root.parent).IsNull(); });

	return document.Create([this, isSameScene](EditorContext& context)
		{
			if (isSameScene)
			{
				SceneLoadResult result = m_fragment->Duplicate(context.scene, context.load);

				for (std::string& issue : result.issues)
					context.issues.push_back(std::move(issue));

				return result.roots;
			}

			std::vector<Entity> roots;

			for (const Root& root : m_roots)
			{
				PrefabPlacement placement;
				placement.position = root.position;
				placement.rotation = root.rotation;

				PrefabInstance instance = root.prefab->Instantiate(context.scene, context.load, placement);

				for (std::string& issue : instance.issues)
					context.issues.push_back(std::move(issue));

				context.scene.GetRegistry().Get<TransformComponent>(instance.root).SetScale(root.scale);
				roots.push_back(instance.root);
			}

			return roots;
		});
}

bool EditorClipboard::IsEmpty() const
{
	return !m_fragment;
}

void EditorClipboard::Clear()
{
	m_fragment.reset();
	m_roots.clear();
}
