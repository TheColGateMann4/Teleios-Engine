// the CPU part of view models
#include "Scene/Scene.h"
#include "Scene/SceneLimits.h"
#include "Scene/RenderTechnique.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/ViewModelComponent.h"
#include "Scene/Systems/MeshSystem.h"

#include <doctest/doctest.h>

TEST_SUITE("ViewModel")
{
	TEST_CASE("View models are an entity with the component and its descendants")
	{
		Scene scene;

		const Entity camera = scene.CreateEntity("Camera");
		const Entity weapon = scene.CreateEntity("Weapon");
		const Entity part = scene.CreateEntity("Part");
		const Entity detail = scene.CreateEntity("Detail");

		scene.SetParent(weapon, camera);
		scene.SetParent(part, weapon);
		scene.SetParent(detail, part);
		scene.GetRegistry().Add<ViewModelComponent>(weapon);

		CHECK_FALSE(MeshSystem::IsViewModel(scene.GetRegistry(), camera));
		CHECK(MeshSystem::IsViewModel(scene.GetRegistry(), weapon));
		CHECK(MeshSystem::IsViewModel(scene.GetRegistry(), part));
		CHECK(MeshSystem::IsViewModel(scene.GetRegistry(), detail));

		scene.SetParent(part, camera);

		CHECK_FALSE(MeshSystem::IsViewModel(scene.GetRegistry(), detail));
	}

	TEST_CASE("A view model can't be added or removed once a lit mesh is initialized")
	{
		Scene scene;
		Registry& registry = scene.GetRegistry();

		const Entity entity = scene.CreateEntity("Mesh");

		MeshComponent component;
		component.meshes.emplace_back().AddTechnique(RenderTechnique(RenderJob::JobType::GBuffer));
		component.initialized = true;
		registry.Add<MeshComponent>(entity, std::move(component));

		CHECK_NOTHROW(MeshSystem::CheckViewModels(registry));

		registry.Add<ViewModelComponent>(entity);
		CHECK_THROWS(MeshSystem::CheckViewModels(registry));

		registry.Get<MeshComponent>(entity).meshes.front().GetTechniques().front().SetType(RenderJob::JobType::ViewModel);
		CHECK_NOTHROW(MeshSystem::CheckViewModels(registry));

		registry.Remove<ViewModelComponent>(entity);
		CHECK_THROWS(MeshSystem::CheckViewModels(registry));
	}

	TEST_CASE("The camera slot of view models is taken by no camera and no shadow view")
	{
		CHECK(SceneLimits::viewModelCameraSlot < SceneLimits::maxCameraSlots);
		CHECK(SceneLimits::viewModelCameraSlot >= SceneLimits::maxCameras);
		CHECK(SceneLimits::viewModelCameraSlot >= SceneLimits::firstSpotShadowSlot + SceneLimits::maxSpotShadows);
	}
}
