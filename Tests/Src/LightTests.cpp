// the CPU part of the lights
#include "Scene/Scene.h"
#include "Scene/Systems/LightSystem.h"

#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <cmath>

namespace
{
	Entity AddCamera(Scene& scene, DirectX::XMMATRIX view = DirectX::XMMatrixIdentity())
	{
		const Entity entity = scene.CreateEntity("Camera");
		scene.GetRegistry().Add<CameraComponent>(entity).view = view;

		return entity;
	}

	template<class T>
	Entity AddLight(Scene& scene, DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f })
	{
		const Entity entity = scene.CreateEntity("Light");
		scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);
		scene.GetRegistry().Add<T>(entity);

		return entity;
	}

	void CheckNear(DirectX::XMFLOAT3 value, DirectX::XMFLOAT3 expected)
	{
		CHECK(value.x == doctest::Approx(expected.x).epsilon(0.001));
		CHECK(value.y == doctest::Approx(expected.y).epsilon(0.001));
		CHECK(value.z == doctest::Approx(expected.z).epsilon(0.001));
	}

	LightingData Write(Scene& scene, Entity camera)
	{
		scene.UpdateHeadless();
		LightSystem::Update(scene.GetRegistry(), false);

		LightingData lighting;
		LightSystem::WriteLighting(scene.GetRegistry(), camera, SceneEnvironment{}, lighting);

		return lighting;
	}
}

TEST_SUITE("Lights")
{
	TEST_CASE("Positions and directions are in the view space of the camera")
	{
		Scene scene;

		// a camera at (0, 0, -5) which looks along +X
		const DirectX::XMMATRIX view = DirectX::XMMatrixLookAtLH(
			DirectX::XMVectorSet(0.0f, 0.0f, -5.0f, 1.0f),
			DirectX::XMVectorSet(1.0f, 0.0f, -5.0f, 1.0f),
			DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));

		const Entity camera = AddCamera(scene, view);
		AddLight<PointLightComponent>(scene, { 3.0f, 2.0f, -5.0f });
		const Entity spot = AddLight<SpotLightComponent>(scene, { 0.0f, 0.0f, -4.0f });
		const Entity sun = AddLight<DirectionalLightComponent>(scene);

		// along +X, and straight down
		scene.GetRegistry().Get<TransformComponent>(spot).SetEulerRotation({ 0.0f, DirectX::XM_PIDIV2, 0.0f });
		scene.GetRegistry().Get<TransformComponent>(sun).SetEulerRotation({ DirectX::XM_PIDIV2, 0.0f, 0.0f });

		const LightingData lighting = Write(scene, camera);

		REQUIRE(lighting.pointLights.size() == 1);
		REQUIRE(lighting.spotLights.size() == 1);
		CHECK(lighting.scene.pointLightCount == 1);
		CHECK(lighting.scene.spotLightCount == 1);
		CHECK(lighting.scene.directionalLightCount == 1);

		CheckNear(lighting.pointLights[0].position, { 0.0f, 2.0f, 3.0f });
		CheckNear(lighting.spotLights[0].position, { -1.0f, 0.0f, 0.0f });
		CheckNear(lighting.spotLights[0].direction, { 0.0f, 0.0f, 1.0f });
		CheckNear(lighting.scene.directionalLights[0].direction, { 0.0f, -1.0f, 0.0f });

		const SpotLightComponent& component = scene.GetRegistry().Get<SpotLightComponent>(spot);
		CHECK(lighting.spotLights[0].cosInnerAngle == doctest::Approx(std::cos(component.innerAngle)));
		CHECK(lighting.spotLights[0].cosOuterAngle == doctest::Approx(std::cos(component.outerAngle)));

		// the inverse view takes the camera back to its place
		CheckNear({ lighting.scene.inverseView._41, lighting.scene.inverseView._42, lighting.scene.inverseView._43 }, { 0.0f, 0.0f, -5.0f });
	}

	TEST_CASE("Slots follow the age of the lights")
	{
		Scene scene;
		const Entity camera = AddCamera(scene);

		const Entity first = AddLight<PointLightComponent>(scene, { 1.0f, 0.0f, 0.0f });
		const Entity second = AddLight<PointLightComponent>(scene, { 2.0f, 0.0f, 0.0f });
		const Entity third = AddLight<PointLightComponent>(scene, { 3.0f, 0.0f, 0.0f });

		LightingData lighting = Write(scene, camera);
		const Registry& registry = scene.GetRegistry();

		CHECK(registry.Get<PointLightComponent>(first).lightIndex == 0);
		CHECK(registry.Get<PointLightComponent>(second).lightIndex == 1);
		CHECK(registry.Get<PointLightComponent>(third).lightIndex == 2);
		CHECK(lighting.pointLights[2].position.x == 3.0f);

		scene.DestroyEntity(second);
		lighting = Write(scene, camera);

		REQUIRE(lighting.pointLights.size() == 2);
		CHECK(registry.Get<PointLightComponent>(third).lightIndex == 1);
		CHECK(lighting.pointLights[1].position.x == 3.0f);
	}

	TEST_CASE("Too many point or spot lights throw")
	{
		Scene scene;

		for (unsigned int i = 0; i < SceneLimits::maxPointLights; i++)
			AddLight<PointLightComponent>(scene);

		for (unsigned int i = 0; i < SceneLimits::maxSpotLights; i++)
			AddLight<SpotLightComponent>(scene);

		CHECK_NOTHROW(LightSystem::Update(scene.GetRegistry(), false));

		const Entity spot = AddLight<SpotLightComponent>(scene);
		CHECK_THROWS(LightSystem::Update(scene.GetRegistry(), false));

		scene.DestroyEntity(spot);
		scene.UpdateHeadless();
		AddLight<PointLightComponent>(scene);
		CHECK_THROWS(LightSystem::Update(scene.GetRegistry(), false));
	}

	TEST_CASE("At most two directional lights")
	{
		Scene scene;
		const Entity camera = AddCamera(scene);

		const Entity sun = AddLight<DirectionalLightComponent>(scene);
		const Entity moon = AddLight<DirectionalLightComponent>(scene);

		CHECK(Write(scene, camera).scene.directionalLightCount == 2);
		CHECK(scene.GetRegistry().Get<DirectionalLightComponent>(sun).lightIndex == 0);
		CHECK(scene.GetRegistry().Get<DirectionalLightComponent>(moon).lightIndex == 1);

		AddLight<DirectionalLightComponent>(scene);
		CHECK_THROWS(LightSystem::Update(scene.GetRegistry(), false));
	}

	TEST_CASE("The oldest point light which casts shadows has the shadow")
	{
		Scene scene;
		const Entity camera = AddCamera(scene);
		Registry& registry = scene.GetRegistry();

		const Entity first = AddLight<PointLightComponent>(scene);
		const Entity second = AddLight<PointLightComponent>(scene);
		const Entity third = AddLight<PointLightComponent>(scene);
		registry.Get<PointLightComponent>(first).castsShadows = false;

		CHECK(Write(scene, camera).scene.shadowPointLightIndex == 1);
		CHECK(LightSystem::GetShadowLight(registry) == second);
		CHECK(registry.Get<PointLightComponent>(second).shadowCameraIndex == SceneLimits::maxCameras);

		// marked lights are gone at once
		scene.DestroyEntity(second);
		CHECK(LightSystem::GetShadowLight(registry) == third);

		registry.Get<PointLightComponent>(third).castsShadows = false;
		CHECK(Write(scene, camera).scene.shadowPointLightIndex == -1);
		CHECK(LightSystem::GetShadowLight(registry).IsNull());
	}

	TEST_CASE("Shadow views change only when the shadow light moves")
	{
		Scene scene;
		const Entity camera = AddCamera(scene);
		const Entity light = AddLight<PointLightComponent>(scene);
		Registry& registry = scene.GetRegistry();

		Write(scene, camera);
		CHECK(registry.Get<PointLightComponent>(light).shadowChanged);

		Write(scene, camera);
		CHECK_FALSE(registry.Get<PointLightComponent>(light).shadowChanged);

		registry.Get<TransformComponent>(light).SetPosition({ 1.0f, 0.0f, 0.0f });
		Write(scene, camera);
		CHECK(registry.Get<PointLightComponent>(light).shadowChanged);
	}

	TEST_CASE("The brightest directional light has the cascades")
	{
		Scene scene;
		const Entity camera = AddCamera(scene);
		const Entity first = AddLight<DirectionalLightComponent>(scene);
		const Entity second = AddLight<DirectionalLightComponent>(scene);

		Registry& registry = scene.GetRegistry();
		registry.Get<DirectionalLightComponent>(first).color = { 0.1f, 0.1f, 0.1f };

		scene.UpdateHeadless();
		LightSystem::Update(registry, false, camera);

		CHECK_FALSE(registry.Get<DirectionalLightComponent>(first).hasCascades);
		CHECK(registry.Get<DirectionalLightComponent>(second).hasCascades);

		// equally bright, so the oldest
		registry.Get<DirectionalLightComponent>(first).color = registry.Get<DirectionalLightComponent>(second).color;
		LightSystem::Update(registry, false, camera);

		CHECK(registry.Get<DirectionalLightComponent>(first).hasCascades);
		CHECK_FALSE(registry.Get<DirectionalLightComponent>(second).hasCascades);

		// without shadows it is not chosen, however bright
		registry.Get<DirectionalLightComponent>(first).castsShadows = false;
		LightSystem::Update(registry, false, camera);

		CHECK(registry.Get<DirectionalLightComponent>(second).hasCascades);
	}
}
