// tint and data of each instance, without a GPU
#include "Scene/ComponentTypes.h"
#include "Scene/InstancePropertiesStorage.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/MeshComponent.h"

#include <doctest/doctest.h>

using namespace DirectX;

namespace
{
	InstancePropertiesComponent Properties(float red, float amount = 0.0f)
	{
		InstancePropertiesComponent properties;
		properties.tint = { red, 1.0f, 1.0f, 0.5f };
		properties.data = { amount, 2.0f, 3.0f, 4.0f };

		return properties;
	}

	bool IsUploaded(InstancePropertiesStorage& storage, unsigned int index)
	{
		for (const ElementRange& range : storage.GetUploads())
			if (index >= range.begin && index < range.end)
				return true;

		return false;
	}

	void Frame(InstancePropertiesStorage& storage, unsigned int count, std::initializer_list<std::pair<unsigned int, InstancePropertiesComponent>> objects)
	{
		storage.ClearUploads();
		storage.BeginFrame(count);

		for (const auto& [index, properties] : objects)
			storage.Set(index, properties);

		storage.EndFrame();
	}
}

TEST_SUITE("InstanceProperties")
{
	TEST_CASE("Objects without the component have the defaults, and new places are uploaded once")
	{
		InstancePropertiesStorage storage;

		Frame(storage, 3, {});
		CHECK(storage.GetElements().size() == 3);
		CHECK(storage.GetElements()[2].tint.x == 1.0f);
		CHECK(storage.GetElements()[2].tint.w == 1.0f);
		CHECK(storage.GetElements()[2].data.x == 0.0f);
		CHECK(IsUploaded(storage, 0));
		CHECK(IsUploaded(storage, 2));

		Frame(storage, 3, {});
		CHECK(storage.GetUploads().empty());
		CHECK_FALSE(storage.HasChanged(0));
	}

	TEST_CASE("Only changes are uploaded, and data of the last frame follows one frame behind")
	{
		InstancePropertiesStorage storage;
		Frame(storage, 100, {});

		Frame(storage, 100, { { 5, Properties(0.25f, 1.0f) }, { 50, Properties(0.5f) } });
		CHECK(storage.HasChanged(5));
		CHECK(storage.HasChanged(50));
		CHECK_FALSE(storage.HasChanged(6));
		CHECK(IsUploaded(storage, 5));
		CHECK_FALSE(IsUploaded(storage, 6));
		CHECK(storage.GetElements()[5].tint.x == 0.25f);
		CHECK(storage.GetElements()[5].data.x == 1.0f);
		CHECK(storage.GetElements()[5].previousData.x == 0.0f);

		// the same values: nothing changed, but the previous data arrives
		Frame(storage, 100, { { 5, Properties(0.25f, 1.0f) }, { 50, Properties(0.5f) } });
		CHECK_FALSE(storage.HasChanged(5));
		CHECK(IsUploaded(storage, 5));
		CHECK(storage.GetElements()[5].previousData.x == 1.0f);

		Frame(storage, 100, { { 5, Properties(0.25f, 1.0f) }, { 50, Properties(0.5f) } });
		CHECK(storage.GetUploads().empty());

		// data which changes every frame
		Frame(storage, 100, { { 5, Properties(0.25f, 2.0f) }, { 50, Properties(0.5f) } });
		Frame(storage, 100, { { 5, Properties(0.25f, 3.0f) }, { 50, Properties(0.5f) } });
		CHECK(storage.GetElements()[5].data.x == 3.0f);
		CHECK(storage.GetElements()[5].previousData.x == 2.0f);
	}

	TEST_CASE("Removing the component gives the defaults back")
	{
		InstancePropertiesStorage storage;
		Frame(storage, 4, { { 1, Properties(0.25f, 1.0f) } });

		Frame(storage, 4, {});
		CHECK(storage.HasChanged(1));
		CHECK(storage.GetElements()[1].tint.x == 1.0f);
		CHECK(storage.GetElements()[1].data.x == 0.0f);

		Frame(storage, 4, {});
		CHECK_FALSE(storage.HasChanged(1));
	}

	TEST_CASE("A reused index inherits nothing")
	{
		InstancePropertiesStorage storage;
		Frame(storage, 4, { { 1, Properties(0.25f, 1.0f) }, { 2, Properties(0.25f, 1.0f) } });

		storage.ClearUploads();
		storage.Release(1);
		storage.Release(2);
		storage.Release(100); // never used

		CHECK(IsUploaded(storage, 1));

		// the next owner of 1 has no component, the one of 2 has other values
		storage.BeginFrame(4);
		storage.Set(2, Properties(0.75f));
		storage.EndFrame();

		CHECK(storage.GetElements()[1].tint.x == 1.0f);
		CHECK(storage.GetElements()[1].data.x == 0.0f);
		CHECK(storage.GetElements()[1].previousData.x == 0.0f);
		CHECK(storage.GetElements()[2].tint.x == 0.75f);
		CHECK(storage.GetElements()[2].previousData.x == 0.0f);

		// and it can be filled and emptied again
		Frame(storage, 4, { { 1, Properties(0.5f) } });
		CHECK(storage.GetElements()[1].tint.x == 0.5f);
		CHECK(storage.GetElements()[2].tint.x == 1.0f);
	}

	TEST_CASE("The component of a hierarchy goes to the entities with meshes")
	{
		Scene scene;
		Registry& registry = scene.GetRegistry();

		const Entity root = scene.CreateEntity("root");
		const Entity child = scene.CreateEntity("child");
		const Entity grandchild = scene.CreateEntity("grandchild");
		const Entity other = scene.CreateEntity("other");
		scene.SetParent(child, root);
		scene.SetParent(grandchild, child);

		registry.Add<MeshComponent>(root);
		registry.Add<MeshComponent>(grandchild);
		registry.Add<MeshComponent>(other);

		CHECK(SetInstancePropertiesInHierarchy(registry, root, Properties(0.25f)) == 2);
		CHECK(registry.Get<InstancePropertiesComponent>(root).tint.x == 0.25f);
		CHECK_FALSE(registry.Has<InstancePropertiesComponent>(child));
		CHECK_FALSE(registry.Has<InstancePropertiesComponent>(other));

		// again replaces them
		CHECK(SetInstancePropertiesInHierarchy(registry, root, Properties(0.5f)) == 2);
		CHECK(registry.Get<InstancePropertiesComponent>(grandchild).tint.x == 0.5f);
	}

	TEST_CASE("The component is saved in scene files")
	{
		CHECK(ComponentTypes::Find("InstanceProperties") != nullptr);

		Scene scene;
		const Entity entity = scene.CreateEntity("tinted");
		scene.GetRegistry().Add<InstancePropertiesComponent>(entity, Properties(0.25f, 7.0f));

		const SceneSaveResult saved = SceneFile::Save(scene);
		CHECK(saved.issues.empty());

		Scene loaded;
		CHECK(SceneFile::Load(loaded, saved.data).issues.empty());

		const Entity found = loaded.FindEntity("tinted");
		REQUIRE_FALSE(found.IsNull());

		const InstancePropertiesComponent& properties = loaded.GetRegistry().Get<InstancePropertiesComponent>(found);
		CHECK(properties.tint.x == 0.25f);
		CHECK(properties.tint.w == 0.5f);
		CHECK(properties.data.x == 7.0f);
		CHECK(properties.data.w == 4.0f);
		CHECK((SceneFile::Save(loaded).data == saved.data));
	}
}
