#include "WorldCheck.h"
#include "WorldMap.h"
#include "WorldSession.h"

#include "HeadlessApplication.h"
#include "Physics/PhysicsShape.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <thread>

namespace
{
	constexpr float step = 1.0f / 60.0f;
	constexpr float ballRadius = 0.5f;

	// players on the map: one drives the car along the main road, the others walk over other borders
	class Check : public HeadlessApplication
	{
	public:
		Check()
			:
			HeadlessApplication(std::nullopt)
		{}

		bool Run()
		{
			m_session = std::make_unique<WorldSession>(scene, jobs, SceneLoadContext{ nullptr, physics.get(), nullptr });

			const std::array<DirectX::XMFLOAT3, 3> home = { At(WorldMap::carStartX, WorldMap::GetRoadZ(WorldMap::carStartX)), At(-600.0f, -600.0f), At(500.0f, -400.0f) };

			SetPoints(home);
			m_session->GetStreaming().LoadNow();
			Initialize();
			Settle(home);

			Check_(m_session->GetCar() != nullptr, "the car is there");

			// only what is near, without what stays loaded between the radii
			Reload(home);

			const State before = GetState();
			Print("at the start", before);

			Drive();
			CheckBodies();

			Check_(m_session->IsCarReleased(), "the car was released when it left its region");
			const WorldStreamingCounts away = m_session->GetStreaming().GetCounts();
			std::printf("away: %zu regions, car at %.0f, %.0f\n", away.loaded, m_session->GetCarPosition().x, m_session->GetCarPosition().z);

			// back, with the car
			const float z = WorldMap::GetRoadZ(WorldMap::carStartX) - 4.0f;
			m_session->GetCar()->GetVehicle().Teleport({ WorldMap::carStartX, WorldMap::GetHeight(WorldMap::carStartX, z) + 1.0f, z }, DirectX::XM_PIDIV2);

			Reload(home);

			const State after = GetState();
			Print("after the round trip", after);

			Check_(after.regions == before.regions, "as many regions as at the start");
			Check_(after.materials == before.materials, "as many materials as at the start");
			Check_(after.entities == before.entities, "as many entities as at the start");
			Check_(after.bodies == before.bodies, "as many bodies as at the start");
			Check_(m_session->GetIssues().empty(), "nothing failed to load");
			Check_(m_session->GetStreaming().GetCounts().failed == 0, "no region failed");

			for (const std::string& issue : m_session->GetIssues())
				std::printf("  %s\n", issue.c_str());

			std::printf("regions created %u, unloaded %u\n", m_session->GetLoadCount(), m_session->GetUnloadCount());

			return m_isRight;
		}

	protected:
		virtual void OnFixedUpdate(float fixedDeltaTime) override
		{
			VehicleInput input;

			if (m_isDriving && m_session->GetCar() != nullptr)
				input = m_session->GetCar()->DriveTo(WorldMap::crossEndX, 25.0f);

			m_session->FixedUpdate(fixedDeltaTime, input);
		}

	private:
		struct State
		{
			size_t regions = 0;
			size_t entities = 0;
			size_t bodies = 0;
			size_t materials = 0;
		};

		static DirectX::XMFLOAT3 At(float x, float z)
		{
			return { x, 0.0f, z };
		}

		void Check_(bool isRight, const char* what)
		{
			std::printf("%s: %s\n", isRight ? "ok  " : "FAIL", what);
			m_isRight &= isRight;
		}

		State GetState()
		{
			return { m_session->GetStreaming().GetCounts().loaded, scene.GetRegistry().GetEntityCount(),
				scene.GetRegistry().Count<PhysicsComponent>(), scene.GetMaterialNames().size() };
		}

		static void Print(const char* title, const State& state)
		{
			std::printf("%s: %zu regions, %zu entities, %zu bodies, %zu materials\n", title, state.regions, state.entities, state.bodies, state.materials);
		}

		void SetPoints(std::span<const DirectX::XMFLOAT3> points)
		{
			m_points.assign(points.begin(), points.end());
		}

		// one frame. The jobs get the time they need, so that a fast run finds the ground like a slow one
		void Frame()
		{
			WorldStreaming& streaming = m_session->GetStreaming();
			streaming.SetPoints(m_points);

			do
			{
				m_session->Update();
				jobs.UpdateMainThread(0.002f);

				if (streaming.GetProgress() < 1.0f)
					std::this_thread::sleep_for(std::chrono::microseconds(200));
			} while (streaming.GetProgress() < 1.0f);

			Step(step);
		}

		void Reload(std::span<const DirectX::XMFLOAT3> points)
		{
			m_session->GetStreaming().UnloadAll();
			SetPoints(points);
			m_session->GetStreaming().SetPoints(points);
			m_session->GetStreaming().LoadNow();
			Settle(points);
		}

		void Settle(std::span<const DirectX::XMFLOAT3> points)
		{
			SetPoints(points);

			// everything which is too far goes, one region a frame
			for (int i = 0; i < 120; i++)
				Frame();
		}

		Entity AddBall(float x, float z, float speed)
		{
			PhysicsBodyDescription description;
			description.shape = std::make_shared<PhysicsSphereShape>(ballRadius);
			description.mass = 5.0f;

			const Entity ball = scene.CreateEntity("Ball");
			scene.GetRegistry().Get<TransformComponent>(ball).SetPosition({ x, WorldMap::GetHeight(x, z) + ballRadius + 0.05f, z });
			scene.AddPhysicsBody(ball, *physics, description);
			scene.GetRegistry().Get<PhysicsComponent>(ball).body->SetLinearVelocity({ speed, 0.0f, 0.0f });

			return ball;
		}

		// the car over seven regions, the other players across borders along x and z with balls rolling at them
		void Drive()
		{
			m_isDriving = true;

			WorldCar* const car = m_session->GetCar();
			car->GetVehicle().SetSpeedLimit(27.0f);

			// to the western end of the road, which releases it before its region is unloaded
			{
				const float x = WorldMap::crossStartX;
				const float z = WorldMap::GetRoadZ(x);
				car->GetVehicle().Teleport({ x, WorldMap::GetHeight(x, z) + 1.2f, z }, DirectX::XM_PIDIV2);
				m_session->Update();

				const DirectX::XMFLOAT3 point = At(x, z);
				m_session->GetStreaming().SetPoints(std::span(&point, 1));
				m_session->GetStreaming().LoadNow();
			}

			std::vector<Entity> balls;

			float lowest = 100.0f;
			float highest = -100.0f;
			float farthest = 0.0f;
			unsigned int borders = 0;
			int lastRegion = m_session->GetStreaming().GetCoordinates(m_session->GetCarPosition()).x;
			unsigned int frames = 0;

			for (; frames < 60 * 90 && m_session->GetCarPosition().x < WorldMap::crossEndX; frames++)
			{
				const float walked = static_cast<float>(frames) * step * 12.0f;
				const DirectX::XMFLOAT3 position = m_session->GetCarPosition();

				const std::array<DirectX::XMFLOAT3, 3> points = { At(position.x, position.z), At(-600.0f + walked, -600.0f), At(500.0f, -400.0f + walked) };
				SetPoints(points);

				// rolling over the borders next to the walking players, every few seconds
				if (frames % 240 == 0)
				{
					const float border = std::floor(points[1].x / WorldMap::regionSize) * WorldMap::regionSize + WorldMap::regionSize;

					balls.push_back(AddBall(border - 4.0f, points[1].z, 6.0f));
				}

				Frame();

				// the middle of the body above the ground
				if (frames > 60)
				{
					const float above = m_session->GetCarPosition().y - WorldMap::GetHeight(m_session->GetCarPosition().x, m_session->GetCarPosition().z);
					lowest = (std::min)(lowest, above);
					highest = (std::max)(highest, above);
					farthest = (std::max)(farthest, std::abs(m_session->GetCarPosition().z - WorldMap::GetRoadZ(m_session->GetCarPosition().x)));
				}

				const int region = m_session->GetStreaming().GetCoordinates(m_session->GetCarPosition()).x;
				borders += region != lastRegion;
				lastRegion = region;

				// balls at a player who has left would fall where nothing is loaded
				if (balls.size() > 2)
				{
					scene.DestroyEntity(balls.front());
					balls.erase(balls.begin());
				}

				for (const Entity ball : balls)
				{
					const DirectX::XMFLOAT3 place = scene.GetRegistry().Get<TransformComponent>(ball).GetPosition();
					m_lowestBall = (std::min)(m_lowestBall, place.y - WorldMap::GetHeight(place.x, place.z));
				}
			}

			for (const Entity ball : balls)
				scene.DestroyEntity(ball);

			m_isDriving = false;

			std::printf("drove to x %.0f in %.1f s over %u borders, %.2f to %.2f m above the ground, at most %.1f m from the road, lowest ball %.2f m\n",
				m_session->GetCarPosition().x, static_cast<float>(frames) * step, borders, lowest, highest, farthest, m_lowestBall);

			Check_(m_session->GetCarPosition().x >= WorldMap::crossEndX, "the car arrived");
			Check_(borders >= 6, "the car crossed at least six borders");
			Check_(lowest > 0.4f && highest < 2.5f, "the car stayed on the ground");
			Check_(m_lowestBall > 0.0f, "balls stayed on the ground over the borders");
		}

		// the dynamic bodies of the loaded regions, such as crates
		void CheckBodies()
		{
			size_t dynamic = 0;
			size_t below = 0;

			scene.GetRegistry().ForEach<PhysicsComponent, TransformComponent>([&](Entity, PhysicsComponent& component, TransformComponent& transform)
				{
					if (component.body == nullptr || component.body->GetMotionType() != PhysicsMotionType::Dynamic)
						return;

					const DirectX::XMFLOAT3 position = transform.GetPosition();

					dynamic++;
					below += position.y < WorldMap::GetHeight(position.x, position.z) - 0.2f;
				});

			std::printf("%zu dynamic bodies, %zu below the ground\n", dynamic, below);
			Check_(dynamic > 0 && below == 0, "dynamic bodies of the regions lie on the ground");
		}

	private:
		std::unique_ptr<WorldSession> m_session;
		std::vector<DirectX::XMFLOAT3> m_points;
		bool m_isDriving = false;
		bool m_isRight = true;
		float m_lowestBall = 100.0f;
	};
}

bool RunWorldCheck()
{
	Check check;
	const bool isRight = check.Run();
	std::fflush(stdout);

	return isRight;
}
