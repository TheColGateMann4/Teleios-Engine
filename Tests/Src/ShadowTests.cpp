// which lights get shadow maps, and the cascades of a directional light
#include "Scene/Scene.h"
#include "Scene/Systems/LightSystem.h"
#include "Scene/Systems/ShadowCascades.h"
#include "Scene/Systems/ShadowSelection.h"

#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

namespace
{
	using ShadowSelection::Candidate;
	using ShadowSelection::noLight;

	using Slots = std::array<std::uint64_t, 2>;

	Slots Select(const std::vector<Candidate>& candidates, Slots slots = { noLight, noLight })
	{
		ShadowSelection::Select(candidates, slots);

		return slots;
	}

	ShadowCascades::Settings GetSettings(float yaw = 0.0f, DirectX::XMFLOAT3 position = {})
	{
		ShadowCascades::Settings settings;
		settings.cameraWorld = DirectX::XMMatrixRotationRollPitchYaw(0.2f, yaw, 0.0f) * DirectX::XMMatrixTranslation(position.x, position.y, position.z);
		settings.aspectRatio = 1.6f;
		DirectX::XMStoreFloat3(&settings.lightDirection, DirectX::XMVector3Normalize(DirectX::XMVectorSet(0.3f, -1.0f, 0.4f, 0.0f)));

		return settings;
	}

	Entity AddCamera(Scene& scene)
	{
		const Entity entity = scene.CreateEntity("Camera");
		CameraComponent& camera = scene.GetRegistry().Add<CameraComponent>(entity);
		camera.view = DirectX::XMMatrixIdentity();

		return entity;
	}

	template<class T>
	Entity AddLight(Scene& scene, float distance = 0.0f)
	{
		const Entity entity = scene.CreateEntity("Light");
		scene.GetRegistry().Get<TransformComponent>(entity).SetPosition({ 0.0f, 0.0f, distance });
		scene.GetRegistry().Add<T>(entity);

		return entity;
	}

	std::vector<ShadowView> Update(Scene& scene, Entity camera)
	{
		scene.UpdateHeadless();
		LightSystem::Update(scene.GetRegistry(), false, camera);

		std::vector<ShadowView> views;
		LightSystem::GetShadowViews(scene.GetRegistry(), views);

		return views;
	}
}

TEST_SUITE("ShadowSelection")
{
	TEST_CASE("The closest lights get the maps, up to the budget")
	{
		CHECK(Select({ { 1, 0, 30.0f }, { 2, 0, 10.0f }, { 3, 0, 20.0f } }) == Slots{ 2, 3 });
		CHECK(Select({ { 1, 0, 30.0f } }) == Slots{ 1, noLight });
	}

	TEST_CASE("Priority comes before distance")
	{
		CHECK(Select({ { 1, 0, 1.0f }, { 2, 0, 2.0f }, { 3, 5, 100.0f } }) == Slots{ 3, 1 });

		// also over a light which holds a map
		CHECK(Select({ { 1, 0, 1.0f }, { 2, 0, 2.0f }, { 3, 1, 100.0f } }, { 1, 2 }) == Slots{ 1, 3 });
	}

	TEST_CASE("A held map is only lost to a light which is clearly closer")
	{
		const std::vector<Candidate> slightly = { { 1, 0, 10.0f }, { 2, 0, 100.0f }, { 3, 0, 95.0f } };
		CHECK(Select(slightly, { 2, 1 }) == Slots{ 2, 1 });

		const std::vector<Candidate> clearly = { { 1, 0, 10.0f }, { 2, 0, 100.0f }, { 3, 0, 89.0f } };
		CHECK(Select(clearly, { 2, 1 }) == Slots{ 3, 1 });

		// also with the camera inside of the range
		CHECK(Select({ { 1, 0, -100.0f }, { 2, 0, -50.0f }, { 3, 0, -52.0f } }, { 1, 2 }) == Slots{ 1, 2 });
	}

	TEST_CASE("Lights which are gone free their slot")
	{
		CHECK(Select({ { 2, 0, 5.0f }, { 3, 0, 1.0f } }, { 1, 2 }) == Slots{ 3, 2 });
		CHECK(Select({}, { 1, 2 }) == Slots{ noLight, noLight });
	}

	TEST_CASE("Only lights which cast shadows get a slot, and keep it")
	{
		Scene scene;
		const Entity camera = AddCamera(scene);
		Registry& registry = scene.GetRegistry();

		std::vector<Entity> lights;

		for (unsigned int i = 0; i < SceneLimits::maxSpotShadows + 2; i++)
			lights.push_back(AddLight<SpotLightComponent>(scene, 100.0f * static_cast<float>(i + 1)));

		registry.Get<SpotLightComponent>(lights[0]).castsShadows = false;
		Update(scene, camera);

		CHECK(registry.Get<SpotLightComponent>(lights[0]).shadowSlot == -1);

		for (unsigned int i = 1; i <= SceneLimits::maxSpotShadows; i++)
			CHECK(registry.Get<SpotLightComponent>(lights[i]).shadowSlot == static_cast<int>(i - 1));

		CHECK(registry.Get<SpotLightComponent>(lights.back()).shadowSlot == -1);

		// the farthest one gets priority and takes the slot of the farthest holder
		registry.Get<SpotLightComponent>(lights.back()).shadowPriority = 1;
		Update(scene, camera);

		CHECK(registry.Get<SpotLightComponent>(lights.back()).shadowSlot == static_cast<int>(SceneLimits::maxSpotShadows - 1));
		CHECK(registry.Get<SpotLightComponent>(lights[1]).shadowSlot == 0);
		CHECK(registry.Get<SpotLightComponent>(lights[SceneLimits::maxSpotShadows]).shadowSlot == -1);
	}

	TEST_CASE("Shadow views take their own camera slots")
	{
		Scene scene;
		const Entity camera = AddCamera(scene);

		for (unsigned int i = 0; i < SceneLimits::maxPointShadows + 1; i++)
			AddLight<PointLightComponent>(scene);

		for (unsigned int i = 0; i < SceneLimits::maxSpotShadows + 1; i++)
			AddLight<SpotLightComponent>(scene);

		AddLight<DirectionalLightComponent>(scene);
		AddLight<DirectionalLightComponent>(scene);

		const std::vector<ShadowView> views = Update(scene, camera);

		REQUIRE(views.size() == SceneLimits::shadowCameraSlots);

		for (size_t i = 0; i < views.size(); i++)
			CHECK(views[i].cameraIndex == SceneLimits::maxCameras + i);

		LightingData lighting;
		LightSystem::WriteLighting(scene.GetRegistry(), camera, SceneEnvironment{}, lighting);

		CHECK(lighting.scene.directionalLights[0].shadowIndex == 0);
		CHECK(lighting.scene.directionalLights[1].shadowIndex == -1);
		CHECK(std::count_if(lighting.pointLights.begin(), lighting.pointLights.end(), [](const PointLightData& light) { return light.shadowIndex >= 0; }) == SceneLimits::maxPointShadows);
		CHECK(std::count_if(lighting.spotLights.begin(), lighting.spotLights.end(), [](const SpotLightData& light) { return light.shadowIndex < 0; }) == 1);
	}
}

TEST_SUITE("ShadowCascades")
{
	TEST_CASE("Splits increase and end at the shadow distance")
	{
		ShadowCascades::Settings settings = GetSettings();
		ShadowCascades::Cascades cascades = ShadowCascades::Calculate(settings);

		for (size_t i = 0; i < cascades.size(); i++)
		{
			CHECK(cascades[i].begin < cascades[i].end);

			if (i > 0)
			{
				CHECK(cascades[i - 1].end < cascades[i].end);

				// overlaps the part of the previous one which fades
				CHECK(cascades[i].begin < cascades[i - 1].end);
			}
		}

		CHECK(cascades.back().end == doctest::Approx(settings.shadowDistance));

		settings.farZ = 50.0f;
		CHECK(ShadowCascades::Calculate(settings).back().end == doctest::Approx(50.0f));
	}

	TEST_CASE("Each cascade holds its part of the frustum")
	{
		const ShadowCascades::Settings settings = GetSettings(0.7f, { 13.0f, 4.0f, -27.0f });
		const float tanY = std::tan(settings.fovAngleY * 0.5f);
		const float tanX = tanY * settings.aspectRatio;

		for (const ShadowCascades::Cascade& cascade : ShadowCascades::Calculate(settings))
			for (const float depth : { cascade.begin, cascade.end })
				for (const float x : { -1.0f, 1.0f })
					for (const float y : { -1.0f, 1.0f })
					{
						const DirectX::XMVECTOR corner = DirectX::XMVector3Transform(DirectX::XMVectorSet(x * tanX * depth, y * tanY * depth, depth, 1.0f), settings.cameraWorld);

						DirectX::XMFLOAT3 clip;
						DirectX::XMStoreFloat3(&clip, DirectX::XMVector3Transform(corner, cascade.view * cascade.projection));

						CHECK(std::abs(clip.x) <= 1.0f);
						CHECK(std::abs(clip.y) <= 1.0f);
						CHECK(clip.z >= 0.0f);
						CHECK(clip.z <= 1.0f);
					}
	}

	TEST_CASE("Turning the camera doesn't change the sizes")
	{
		const ShadowCascades::Cascades first = ShadowCascades::Calculate(GetSettings(0.0f));

		for (const float yaw : { 0.3f, 1.9f, -2.5f })
		{
			const ShadowCascades::Cascades turned = ShadowCascades::Calculate(GetSettings(yaw));

			for (size_t i = 0; i < first.size(); i++)
			{
				CHECK(turned[i].radius == first[i].radius);
				CHECK(turned[i].texelSize == first[i].texelSize);
			}
		}
	}

	TEST_CASE("The maps move in whole texels")
	{
		const ShadowCascades::Cascades first = ShadowCascades::Calculate(GetSettings());
		const ShadowCascades::Cascades moved = ShadowCascades::Calculate(GetSettings(0.0f, { 1.2345f, 0.0f, 0.777f }));

		for (size_t i = 0; i < first.size(); i++)
		{
			// a point of the world moves by whole texels on the map
			const DirectX::XMVECTOR point = DirectX::XMVectorSet(1.0f, 2.0f, 3.0f, 1.0f);

			DirectX::XMFLOAT3 before;
			DirectX::XMFLOAT3 after;
			DirectX::XMStoreFloat3(&before, DirectX::XMVector3Transform(point, first[i].view * first[i].projection));
			DirectX::XMStoreFloat3(&after, DirectX::XMVector3Transform(point, moved[i].view * moved[i].projection));

			const float texel = 2.0f / static_cast<float>(SceneLimits::cascadeResolution);
			const float x = (after.x - before.x) / texel;
			const float y = (after.y - before.y) / texel;

			CHECK(std::abs(x - std::round(x)) < 0.02f);
			CHECK(std::abs(y - std::round(y)) < 0.02f);
		}
	}
}
