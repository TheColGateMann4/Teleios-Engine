#include "WorldSampleApplication.h"
#include "WorldBuilder.h"
#include "WorldMap.h"

#include "Macros/ErrorMacros.h"
#include "Scene/EntityFactory.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <imgui.h>

#include <dxgi1_4.h>
#include <intrin.h>
#include <psapi.h>
#include <wrl.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace
{
	constexpr float cameraSpeed = 50.0f; // of "-cross"
	constexpr float carSpeed = 25.0f;
	constexpr float longFrame = 1000.0f / 60.0f;

	constexpr double megabyte = 1024.0 * 1024.0;

	// value after an argument, empty without it
	std::string GetArgument(std::string_view commandLine, std::string_view argument)
	{
		const std::string words = " " + std::string(commandLine) + " ";
		const size_t found = words.find(" " + std::string(argument) + " ");

		if (found == std::string::npos)
			return {};

		const size_t begin = words.find_first_not_of(' ', found + argument.size() + 2);

		return begin == std::string::npos ? std::string() : words.substr(begin, words.find(' ', begin) - begin);
	}

	bool HasArgument(std::string_view commandLine, std::string_view argument)
	{
		return (" " + std::string(commandLine) + " ").find(" " + std::string(argument) + " ") != std::string::npos;
	}

	// numbers which commas separate
	std::vector<float> ParseNumbers(const std::string& text, size_t count)
	{
		std::vector<float> numbers;
		const char* next = text.data();
		const char* const end = next + text.size();

		while (next < end)
		{
			float value = 0.0f;
			const std::from_chars_result result = std::from_chars(next, end, value);

			THROW_INTERNAL_ERROR_IF("An argument of the world sample needs numbers which commas separate", result.ec != std::errc{});

			numbers.push_back(value);
			next = result.ptr + (result.ptr < end ? 1 : 0);
		}

		THROW_INTERNAL_ERROR_IF("An argument of the world sample has the wrong count of numbers", numbers.size() != count);

		return numbers;
	}

	double GetMemory()
	{
		PROCESS_MEMORY_COUNTERS_EX counters = {};
		GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));

		return static_cast<double>(counters.PrivateUsage) / megabyte;
	}

	// video memory which this program uses, on the adapter where it uses the most
	double GetVideoMemory()
	{
		Microsoft::WRL::ComPtr<IDXGIFactory1> pFactory;

		if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&pFactory))))
			return 0.0;

		UINT64 usage = 0;
		Microsoft::WRL::ComPtr<IDXGIAdapter1> pAdapter;

		for (UINT i = 0; pFactory->EnumAdapters1(i, &pAdapter) == S_OK; i++)
		{
			Microsoft::WRL::ComPtr<IDXGIAdapter3> pAdapter3;
			DXGI_QUERY_VIDEO_MEMORY_INFO info = {};

			if (SUCCEEDED(pAdapter.As(&pAdapter3)) && SUCCEEDED(pAdapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
				usage = (std::max)(usage, info.CurrentUsage);
		}

		return static_cast<double>(usage) / megabyte;
	}

	// the three steps which took most of the last frame themselves, without waits
	std::string GetLongestSteps(const CPUProfiler& profiler)
	{
		const std::vector<CPUProfiler::Node>& nodes = profiler.GetNodes();
		std::vector<std::pair<float, size_t>> times;

		for (size_t i = 0; i < nodes.size(); i++)
		{
			float own = nodes[i].lastFrameTime;

			for (const CPUProfiler::Node& child : nodes)
				if (child.parent == static_cast<int>(i))
					own -= child.lastFrameTime;

			if (!nodes[i].isWait)
				times.push_back({ own, i });
		}

		std::ranges::sort(times, std::ranges::greater{});

		std::string result;

		for (size_t i = 0; i < times.size() && i < 3; i++)
		{
			char text[96];
			std::snprintf(text, sizeof(text), " %s %.2f", nodes[times[i].second].name, times[i].first);
			result += text;
		}

		return result;
	}
}

WorldSampleApplication::WorldSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_isCross(HasArgument(commandLine, "-cross")),
	m_isExiting(HasArgument(commandLine, "-quit")),
	m_hasGrass(!HasArgument(commandLine, "-nograss")),
	m_hasFog(!HasArgument(commandLine, "-nofog")),
	m_place(GetArgument(commandLine, "-at"))
{
	if (const std::string text = GetArgument(commandLine, "-stand"); !text.empty())
		m_standDuration = ParseNumbers(text, 1)[0];

	if (const std::string text = GetArgument(commandLine, "-trips"); !text.empty())
		m_trips = static_cast<int>(ParseNumbers(text, 1)[0]);

	if (const std::string text = GetArgument(commandLine, "-far"); !text.empty())
		m_farZ = ParseNumbers(text, 1)[0];

	if (const std::string text = GetArgument(commandLine, "-radius"); !text.empty())
	{
		const std::vector<float> radii = ParseNumbers(text, 2);
		m_loadRadius = radii[0];
		m_unloadRadius = radii[1];
	}
}

std::string WorldSampleApplication::GetReportDetails() const
{
	const WorldStreamingCounts counts = m_session->GetStreaming().GetCounts();

	char text[256];
	std::snprintf(text, sizeof(text), "regions %zu, entities %zu, bodies %zu, grass fields %zu with %zu copies, first load %.0f ms, memory %.0f MB, video memory %.0f MB",
		counts.loaded, scene.GetRegistry().GetEntityCount(), scene.GetRegistry().Count<PhysicsComponent>(), m_grass.GetFieldCount(),
		m_grass.GetCopyCount(), m_firstLoadMilliseconds, GetMemory(), GetVideoMemory());

	return text;
}

void WorldSampleApplication::InitializeScene()
{
	CreateEnvironment();

	// comes from the side, so that hills and trees show their shape
	EntityFactory::CreateDirectionalLight(scene, { 0.7f, 0.9f, 0.0f }, { 3.6f, 3.4f, 3.0f });

	{
		CameraSettings settings;
		settings.farZ = m_farZ;

		const Entity camera = EntityFactory::CreateCamera(graphics, scene, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, &settings);

		FreeCameraComponent& freeCamera = scene.GetRegistry().Get<FreeCameraComponent>(camera);
		freeCamera.speed = 25.0f;
		freeCamera.fastSpeed = cameraSpeed;
		scene.SetActiveCamera(camera);
	}

	WorldStreamingOptions options;
	options.loadRadius = m_loadRadius;
	options.unloadRadius = m_unloadRadius;

	m_session = std::make_unique<WorldSession>(scene, jobs, SceneLoadContext{ &graphics, physics.get(), audio.get() }, options);

	// above the car, which the first load brings
	const float x = WorldMap::carStartX - 14.0f;
	const float z = WorldMap::GetRoadZ(x) - 14.0f;

	const auto start = std::chrono::steady_clock::now();
	Teleport({ x, WorldMap::GetHeight(x, z) + 7.0f, z }, 0.9f, 0.25f, false);
	m_firstLoadMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

	if (!m_place.empty())
	{
		const std::vector<float> place = ParseNumbers(m_place, 5);

		Teleport({ place[0], WorldMap::GetHeight(place[0], place[2]) + place[1], place[2] }, place[3], place[4], false);
	}

	std::printf("world: first load %.0f ms, issues %zu\n", m_firstLoadMilliseconds, m_session->GetIssues().size());

	for (const std::string& issue : m_session->GetIssues())
		std::printf("world:   %s\n", issue.c_str());

	std::fflush(stdout);

	if (m_isCross)
		StartCross();
	else if (m_standDuration > 0.0f)
		m_isMeasuring = true;
}

void WorldSampleApplication::CreateEnvironment()
{
	PostProcessSettings& postProcess = scene.GetPostProcess();
	postProcess.toneMapping = ToneMapping::Neutral;
	postProcess.ambientOcclusion.enabled = true;
	postProcess.ambientOcclusion.radius = 1.0f;

	SceneEnvironment& environment = scene.GetEnvironment();
	environment.ambientSky = { 0.2f, 0.25f, 0.34f };
	environment.ambientGround = { 0.1f, 0.09f, 0.07f };

	// the fog hides where the far plane and the loaded area end, so what is behind it has its color
	const DirectX::XMFLOAT3 haze = { 0.55f, 0.65f, 0.8f };

	environment.sky.mode = SkyMode::Gradient;
	environment.sky.horizon = haze;
	environment.sky.ground = haze;
	environment.fog.enabled = m_hasFog;
	environment.fog.color = haze;
	environment.fog.density = 0.013f;
	environment.fog.startDistance = 80.0f;
	environment.fog.heightFalloff = 0.006f;
}

void WorldSampleApplication::OnFixedUpdate(float fixedDeltaTime)
{
	VehicleInput input;

	if (m_isCrossing && m_session->GetCar() != nullptr)
		input = m_session->GetCar()->DriveTo(WorldMap::crossEndX, carSpeed);
	else if (m_isDriving)
		input = m_input;

	m_session->FixedUpdate(fixedDeltaTime, input);
}

void WorldSampleApplication::OnUpdate(float deltaTime)
{
	RecordFrame(deltaTime);

	if (m_isCrossing)
		UpdateCross(deltaTime);
	else
	{
		ReadKeys();

		if (m_isDriving)
			FollowCar(deltaTime);
	}

	UpdateTrips();

	CPUProfiler& profiler = graphics.GetProfiler().GetCPUProfiler();

	{
		CPUProfilerScope profilerScope(profiler, "Streaming");

		SetPoints();

		const unsigned int loads = m_session->GetLoadCount();
		const unsigned int unloads = m_session->GetUnloadCount();

		m_session->Update();

		if (loads != m_session->GetLoadCount() || unloads != m_session->GetUnloadCount())
			m_grass.ForgetGround();
	}

	if (WorldCar* car = m_session->GetCar())
		car->UpdateEntities(scene, physics->GetInterpolationAlpha());

	if (m_hasGrass)
	{
		CPUProfilerScope profilerScope(profiler, "Grass");

		const WorldStreaming& streaming = m_session->GetStreaming();

		m_grass.Update(scene, jobs, GetCameraPosition(), [&streaming](float x, float z)
			{
				// its corners too, as a square reaches over the border of a region
				for (const float offsetX : { -16.0f, 15.9f })
					for (const float offsetZ : { -16.0f, 15.9f })
						if (const WorldRegionCoordinates region = streaming.GetCoordinates({ x + offsetX, 0.0f, z + offsetZ });
							streaming.HasRegion(region) && streaming.GetState(region) != WorldRegionState::Loaded)
							return false;

				return true;
			});
	}

	DrawPanel();
}

DirectX::XMFLOAT3 WorldSampleApplication::GetCameraPosition()
{
	return scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera()).GetPosition();
}

void WorldSampleApplication::SetCamera(DirectX::XMFLOAT3 position, float yaw, float pitch)
{
	const Entity camera = scene.GetActiveCamera();

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(camera);
	transform.SetPosition(position);
	transform.SetEulerRotation({ pitch, yaw, 0.0f });

	// so that the free camera goes on from here
	FreeCameraComponent& freeCamera = scene.GetRegistry().Get<FreeCameraComponent>(camera);
	freeCamera.pitch = pitch;
	freeCamera.yaw = yaw;
}

// the camera, and the car while somebody drives it
void WorldSampleApplication::SetPoints()
{
	std::array<DirectX::XMFLOAT3, 2> points = { GetCameraPosition() };
	size_t count = 1;

	if (m_session->GetCar() != nullptr && (m_isDriving || m_isCrossing))
		points[count++] = m_session->GetCarPosition();

	m_session->GetStreaming().SetPoints(std::span(points.data(), count));
}

void WorldSampleApplication::Teleport(DirectX::XMFLOAT3 position, float yaw, float pitch, bool takesCar)
{
	if (takesCar && m_session->GetCar() != nullptr)
	{
		const float x = position.x;
		const float z = WorldMap::GetRoadZ(x);

		m_session->GetCar()->GetVehicle().Teleport({ x, WorldMap::GetHeight(x, z) + 1.2f, z }, yaw);

		// releases it before its region is unloaded
		m_session->Update();
		m_followYaw = yaw;
	}

	SetCamera(position, yaw, pitch);
	SetPoints();
	m_session->GetStreaming().LoadNow();

	m_grass.Clear(scene);
	m_grass.ForgetGround();

	scene.ResetTemporalHistory();
	scene.TeleportListener();
}

void WorldSampleApplication::ReadKeys()
{
	const Input& input = window.input;

	if (input.IsKeyboardCaptured())
	{
		m_input = {};
		return;
	}

	WorldCar* const car = m_session->GetCar();

	if (window.input.GetKeyDown(KEY_V) && car != nullptr)
	{
		m_isDriving = !m_isDriving;
		m_followYaw = scene.GetRegistry().Get<FreeCameraComponent>(scene.GetActiveCamera()).yaw;
	}

	m_input.throttle = float(window.input.GetKey(KEY_W)) - float(window.input.GetKey(KEY_S));
	m_input.steer = float(window.input.GetKey(KEY_D)) - float(window.input.GetKey(KEY_A));
	m_input.brake = window.input.GetKey(VK_SPACE);

	if (window.input.GetKeyDown(KEY_R) && car != nullptr)
	{
		const float x = m_session->GetCarPosition().x;
		const float z = WorldMap::GetRoadZ(x);

		car->GetVehicle().Teleport({ x, WorldMap::GetHeight(x, z) + 1.2f, z }, DirectX::XM_PIDIV2);
	}

	if (window.input.GetKeyDown(KEY_T))
	{
		// along the road to both ends, the cellar and back to the start
		constexpr float places[] = { 800.0f, -800.0f, WorldMap::holeX - 6.0f, WorldMap::carStartX };

		const float x = places[m_placeIndex++ % std::size(places)];
		const float z = x == WorldMap::holeX - 6.0f ? WorldMap::holeZ - 6.0f : WorldMap::GetRoadZ(x) - 6.0f;

		Teleport({ x, WorldMap::GetHeight(x, z) + 10.0f, z }, 0.9f, 0.4f, m_isDriving);
	}
}

void WorldSampleApplication::FollowCar(float deltaTime)
{
	WorldCar* const car = m_session->GetCar();

	if (car == nullptr)
	{
		m_isDriving = false;
		return;
	}

	const PhysicsPose pose = car->GetVehicle().GetInterpolatedPose(physics->GetInterpolationAlpha());

	DirectX::XMFLOAT3 forward;
	DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), DirectX::XMLoadFloat4(&pose.rotation)));

	m_followYaw += std::remainder(std::atan2(forward.x, forward.z) - m_followYaw, DirectX::XM_2PI) * (1.0f - std::exp(-4.0f * deltaTime));

	const DirectX::XMFLOAT3 position = { pose.position.x - 10.0f * std::sin(m_followYaw), pose.position.y + 3.5f, pose.position.z - 10.0f * std::cos(m_followYaw) };

	SetCamera({ position.x, (std::max)(position.y, WorldMap::GetHeight(position.x, position.z) + 1.5f), position.z }, m_followYaw, 0.25f);
}

void WorldSampleApplication::StartCross()
{
	m_startMemory = GetMemory();

	const float x = WorldMap::crossStartX;
	const float z = WorldMap::GetRoadZ(x) - 18.0f;

	m_cameraHeight = WorldMap::GetHeight(x, WorldMap::GetRoadZ(x)) + 16.0f;

	Teleport({ x, m_cameraHeight, z }, DirectX::XM_PIDIV2, 0.25f, true);

	THROW_INTERNAL_ERROR_IF("The car of the world was not loaded", m_session->GetCar() == nullptr);

	m_session->GetCar()->GetVehicle().SetSpeedLimit(carSpeed + 2.0f);
	m_isCrossing = true;
	m_isMeasuring = true;
}

void WorldSampleApplication::UpdateCross(float deltaTime)
{
	// what comes before the measured part is the start of the program
	if (m_warmUp > 0.0f)
		return;

	m_crossTime += deltaTime;
	m_crossDistance += cameraSpeed * deltaTime;

	// there and back over the whole length
	const float length = WorldMap::crossEndX - WorldMap::crossStartX;
	const float along = std::fmod(m_crossDistance, 2.0f * length);
	const bool isBack = along > length;
	const float x = WorldMap::crossStartX + (isBack ? 2.0f * length - along : along);
	const float z = WorldMap::GetRoadZ(x) - 18.0f;
	const float slope = WorldMap::GetRoadZ(x + 1.0f) - WorldMap::GetRoadZ(x - 1.0f);

	m_cameraHeight += (WorldMap::GetHeight(x, WorldMap::GetRoadZ(x)) + 16.0f - m_cameraHeight) * (1.0f - std::exp(-2.0f * deltaTime));

	SetCamera({ x, m_cameraHeight, z }, isBack ? std::atan2(-2.0f, -slope) : std::atan2(2.0f, slope), 0.25f);

	const DirectX::XMFLOAT3 car = m_session->GetCarPosition();

	m_farthestFromRoad = (std::max)(m_farthestFromRoad, std::abs(car.z - WorldMap::GetRoadZ(car.x)));

	if (car.x < WorldMap::crossEndX - 5.0f && m_crossTime < 120.0f)
		return;

	m_isCrossing = false;

	std::printf("cross: the car drove %.0f m in %.1f s, at most %.1f m from the middle of the road, %s\n",
		car.x - WorldMap::crossStartX, m_crossTime, m_farthestFromRoad, car.x >= WorldMap::crossEndX - 5.0f ? "arrived" : "DID NOT ARRIVE");

	PrintMeasurement("crossing");

	if (m_trips > 0)
		m_tripStep = 0;
	else if (m_isExiting)
		RequestExit(car.x >= WorldMap::crossEndX - 5.0f ? 0 : 1);
}

// called at the start of OnUpdate, where the profiler has the whole previous frame
void WorldSampleApplication::RecordFrame(float deltaTime)
{
	if (!m_isMeasuring)
		return;

	// Windows counts the cycles of a thread with the same clock as __rdtsc
	ULONG64 cycles = 0;
	QueryThreadCycleTime(GetCurrentThread(), &cycles);

	const std::uint64_t clock = __rdtsc();
	const double runningShare = clock == m_lastClock ? 0.0 : static_cast<double>(cycles - m_lastCycles) / static_cast<double>(clock - m_lastClock);

	m_lastCycles = cycles;
	m_lastClock = clock;

	if (m_warmUp > 0.0f)
	{
		m_warmUp -= deltaTime;
		m_lastLoads = m_session->GetLoadCount();
		m_lastUnloads = m_session->GetUnloadCount();

		return;
	}

	const CPUProfiler& profiler = graphics.GetProfiler().GetCPUProfiler();

	Frame frame;
	frame.work = profiler.GetLastWork();
	frame.running = static_cast<float>(runningShare * deltaTime * 1000.0);
	frame.time = m_measuredTime;
	frame.cameraX = GetCameraPosition().x;
	frame.loads = m_session->GetLoadCount() - m_lastLoads;
	frame.unloads = m_session->GetUnloadCount() - m_lastUnloads;

	if (frame.work > 6.0f)
		frame.steps = GetLongestSteps(profiler);

	m_frames.push_back(std::move(frame));

	m_lastLoads = m_session->GetLoadCount();
	m_lastUnloads = m_session->GetUnloadCount();
	m_measuredTime += deltaTime;

	if (const float gpu = graphics.GetProfiler().GetGPUProfiler().GetTotal().average; gpu > 0.0f)
	{
		m_gpuSum += gpu;
		m_gpuMaximum = (std::max)(m_gpuMaximum, graphics.GetProfiler().GetGPUProfiler().GetTotal().maximum);
		m_gpuCount++;
	}

	if (m_standDuration > 0.0f && !m_isCross && m_measuredTime >= m_standDuration)
	{
		PrintMeasurement("standing");

		if (m_isExiting)
			RequestExit(0);
	}
}

void WorldSampleApplication::PrintMeasurement(const char* title)
{
	m_isMeasuring = false;

	if (m_frames.empty())
		return;

	std::vector<Frame> frames = std::move(m_frames);
	m_frames.clear();

	std::ranges::sort(frames, std::ranges::greater{}, &Frame::work);

	const size_t count = frames.size();
	const size_t longCount = static_cast<size_t>(std::ranges::count_if(frames, [](const Frame& frame) { return frame.work > longFrame; }));

	std::printf("%s: %zu frames in %.1f s, CPU work median %.2f ms, 99th percentile %.2f ms, longest %.2f ms, over %.1f ms: %zu\n",
		title, count, m_measuredTime, frames[count / 2].work, frames[count / 100].work, frames[0].work, longFrame, longCount);
	std::printf("%s: GPU average %.2f ms, longest %.2f ms, window %ux%u\n", title, m_gpuCount == 0 ? 0.0 : m_gpuSum / m_gpuCount,
		m_gpuMaximum, graphics.GetWidth(), graphics.GetHeight());

	for (size_t i = 0; i < count && i < 12; i++)
		std::printf("%s:   %.2f ms (running %.2f ms) at %.1f s, x %.0f, regions +%u -%u,%s\n", title, frames[i].work, frames[i].running, frames[i].time, frames[i].cameraX,
			frames[i].loads, frames[i].unloads, frames[i].steps.c_str());

	std::printf("%s: %s, grass scattered in %.2f ms a square, memory at the start %.0f MB\n", title, GetReportDetails().c_str(),
		m_grass.GetScatterMilliseconds(), m_startMemory);
	std::fflush(stdout);
}

// jumps between both ends and the middle of the road, a few frames apart, so that unloaded things are released
void WorldSampleApplication::UpdateTrips()
{
	if (m_tripStep < 0 || ++m_tripFrames < 30)
		return;

	m_tripFrames = 0;

	constexpr float places[] = { WorldMap::crossStartX, 0.0f, WorldMap::crossEndX, 0.0f };

	if (m_tripStep % std::size(places) == 0)
	{
		std::printf("trips %d: %s, materials %zu\n", m_tripStep / static_cast<int>(std::size(places)), GetReportDetails().c_str(),
			scene.GetMaterialNames().size());
		std::fflush(stdout);
	}

	if (m_tripStep == m_trips * static_cast<int>(std::size(places)))
	{
		m_tripStep = -1;

		if (m_isExiting)
			RequestExit(0);

		return;
	}

	const float x = places[(m_tripStep + 1) % std::size(places)];
	const float z = WorldMap::GetRoadZ(x) - 18.0f;

	Teleport({ x, WorldMap::GetHeight(x, z) + 16.0f, z }, DirectX::XM_PIDIV2, 0.25f, false);
	m_tripStep++;
}

void WorldSampleApplication::DrawPanel()
{
	ImguiLayer& imguiLayer = graphics.GetRenderer().GetImguiLayer();

	if (!imguiLayer.IsVisible())
		return;

	ImGui::SetNextWindowSize(ImVec2(320.0f, 0.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("World"))
	{
		WorldStreaming& streaming = m_session->GetStreaming();

		constexpr float cell = 30.0f;
		constexpr float mapSize = cell * WorldMap::regionsPerSide;

		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImDrawList* const drawList = ImGui::GetWindowDrawList();

		// x to the right, z upwards
		for (int x = 0; x < WorldMap::regionsPerSide; x++)
			for (int z = 0; z < WorldMap::regionsPerSide; z++)
			{
				const WorldRegionState state = streaming.GetState({ x, z });
				const ImU32 color = state == WorldRegionState::Loaded ? IM_COL32(60, 140, 70, 255) : state == WorldRegionState::Preparing ? IM_COL32(200, 170, 50, 255)
					: state == WorldRegionState::Failed ? IM_COL32(190, 50, 40, 255) : IM_COL32(60, 60, 66, 255);

				const ImVec2 corner = { origin.x + cell * static_cast<float>(x), origin.y + mapSize - cell * static_cast<float>(z + 1) };
				drawList->AddRectFilled(corner, { corner.x + cell - 2.0f, corner.y + cell - 2.0f }, color);
			}

		const auto toMap = [&origin](DirectX::XMFLOAT3 position)
			{
				const float scale = cell / WorldMap::regionSize;

				return ImVec2{ origin.x + (position.x - WorldMap::origin) * scale, origin.y + mapSize - (position.z - WorldMap::origin) * scale };
			};

		drawList->AddCircle(toMap(GetCameraPosition()), m_loadRadius * cell / WorldMap::regionSize, IM_COL32(255, 255, 255, 90));
		drawList->AddCircleFilled(toMap(GetCameraPosition()), 4.0f, IM_COL32(255, 255, 255, 255));

		if (m_session->GetCar() != nullptr)
			drawList->AddCircleFilled(toMap(m_session->GetCarPosition()), 4.0f, IM_COL32(255, 60, 40, 255));

		ImGui::Dummy({ mapSize, mapSize });

		const WorldStreamingCounts counts = streaming.GetCounts();

		ImGui::Text("Regions %zu loaded, %zu preparing, %zu failed", counts.loaded, counts.preparing, counts.failed);
		ImGui::Text("Entities %zu, bodies %zu", scene.GetRegistry().GetEntityCount(), scene.GetRegistry().Count<PhysicsComponent>());
		ImGui::Text("Grass %zu fields, %zu copies, %.2f ms a square in a job", m_grass.GetFieldCount(), m_grass.GetCopyCount(), m_grass.GetScatterMilliseconds());
		ImGui::Text("Loads %u, unloads %u, first load %.0f ms", m_session->GetLoadCount(), m_session->GetUnloadCount(), m_firstLoadMilliseconds);

		bool isChanged = ImGui::SliderFloat("Load radius", &m_loadRadius, 100.0f, 900.0f, "%.0f m");
		isChanged |= ImGui::SliderFloat("Unload radius", &m_unloadRadius, 150.0f, 1100.0f, "%.0f m");

		if (isChanged)
		{
			m_unloadRadius = (std::max)(m_unloadRadius, m_loadRadius + 32.0f);
			streaming.SetRadii(m_loadRadius, m_unloadRadius);
		}

		ImGui::Checkbox("Fog", &scene.GetEnvironment().fog.enabled);

		ImGui::Separator();
		ImGui::TextUnformatted("WASD, Q, E and Shift fly, Escape frees the mouse");
		ImGui::TextUnformatted("V drives the car: W, S, A, D, Space brakes");
		ImGui::TextUnformatted("R puts the car on the road, T teleports");

		if (m_session->GetCar() != nullptr)
			ImGui::Text("Car %.0f m/s, %s", m_session->GetCar()->GetVehicle().GetForwardSpeed(),
				m_session->IsCarReleased() ? "left its region" : "in its region");
	}

	ImGui::End();
}
