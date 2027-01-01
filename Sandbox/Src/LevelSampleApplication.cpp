#include "LevelSampleApplication.h"

#include "Assets/AssetFile.h"
#include "Scene/Prefab.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/TransformComponent.h"

#include <imgui.h>

#include <chrono>
#include <cstdio>

namespace
{
	constexpr float spawnDistance = 3.0f;

	std::filesystem::path GetSavePath()
	{
		return std::filesystem::temp_directory_path() / "teleios_level_sample.scene";
	}

	float GetMilliseconds(std::chrono::steady_clock::time_point start)
	{
		return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
	}
}

LevelSampleApplication::LevelSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine)
	:
	Application(width, height, name),
	m_isCheck((" " + std::string(commandLine) + " ").find(" -check ") != std::string::npos)
{

}

std::string LevelSampleApplication::GetReportDetails() const
{
	char text[96];
	std::snprintf(text, sizeof(text), "level loaded in %.1f ms, issues %zu", m_loadMilliseconds, m_issues.size());

	return text;
}

void LevelSampleApplication::InitializeScene()
{
	const auto start = std::chrono::steady_clock::now();

	const SceneLoadResult result = SceneFile::LoadAsset(scene, LevelSample::scenePath, GetLoadContext());

	m_loadMilliseconds = GetMilliseconds(start);
	m_issues = result.issues;

	// before anything moves or changes
	m_check = CheckLevel(scene);
	m_isSavedAsFile = IsSavedAsLevelFile(scene);

	std::printf("client: loaded in %.1f ms, issues %zu\n", m_loadMilliseconds, m_issues.size());

	for (const std::string& issue : m_issues)
		std::printf("client:   %s\n", issue.c_str());

	std::printf("client check: %s\n", m_check.ToText().c_str());
	std::printf("client: saves to the bytes of the file: %s\n", m_isSavedAsFile ? "yes" : "NO");
	std::fflush(stdout);

	FitCamera();

	m_crate = Prefab::GetShared(LevelSample::cratePath);
}

void LevelSampleApplication::OnUpdate(float deltaTime)
{
	if (m_isCheck)
	{
		RunCheck();
		return;
	}

	if (window.input.GetKeyDown(KEY_F) && !window.input.IsKeyboardCaptured())
		SpawnCrate();

	if (window.input.GetKeyDown(KEY_L) && !window.input.IsKeyboardCaptured())
		SaveAndLoad();

	DrawPanel();
}

SceneLoadContext LevelSampleApplication::GetLoadContext()
{
	return { &graphics, physics.get(), audio.get() };
}

void LevelSampleApplication::FitCamera()
{
	scene.OnResize(graphics.GetWidth(), graphics.GetHeight());
}

void LevelSampleApplication::SpawnCrate()
{
	const TransformComponent& camera = scene.GetRegistry().Get<TransformComponent>(scene.GetActiveCamera());
	const DirectX::XMVECTOR forward = DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), camera.GetQuaternionRotation());
	const DirectX::XMFLOAT3 cameraPosition = camera.GetPosition();

	DirectX::XMFLOAT3 position;
	DirectX::XMStoreFloat3(&position, DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&cameraPosition), DirectX::XMVectorScale(forward, spawnDistance)));

	PrefabPlacement placement;
	placement.position = position;

	m_crate->Instantiate(scene, GetLoadContext(), placement);
	m_spawned++;
}

void LevelSampleApplication::SaveAndLoad()
{
	const auto start = std::chrono::steady_clock::now();

	m_saveIssueCount = SceneFile::SaveToFile(scene, GetSavePath()).issues.size();
	m_saveMilliseconds = GetMilliseconds(start);

	const auto loadStart = std::chrono::steady_clock::now();

	scene.RemoveAllEntities(&graphics);
	m_issues = SceneFile::LoadFromFile(scene, GetSavePath(), GetLoadContext()).issues;
	m_reloadMilliseconds = GetMilliseconds(loadStart);

	// before the camera is fitted to the window, which changes what is saved
	m_isReloadSame = SceneFile::Save(scene).data == AssetFile::Read(GetSavePath(), AssetType::Scene, SceneFile::version);

	FitCamera();
}

void LevelSampleApplication::RunCheck()
{
	// some frames apart, so that what is removed and loaded has been drawn
	constexpr unsigned int spawnFrame = 5;
	constexpr unsigned int loadFrame = 10;
	constexpr unsigned int endFrame = 15;

	m_checkFrame++;

	if (m_checkFrame == spawnFrame)
		SpawnCrate();

	if (m_checkFrame == loadFrame)
	{
		SaveAndLoad();

		std::printf("client: saved in %.1f ms, loaded into its place in %.1f ms, issues %zu, same after loading: %s\n",
			m_saveMilliseconds, m_reloadMilliseconds, m_issues.size() + m_saveIssueCount, m_isReloadSame ? "yes" : "NO");
	}

	if (m_checkFrame != endFrame)
		return;

	LevelCheck serverCheck;
	const bool isServerRight = RunLevelServer(serverCheck);

	const bool isSame = serverCheck == m_check;
	const bool isRight = isServerRight && isSame && m_isSavedAsFile && m_isReloadSame && m_issues.empty() && m_saveIssueCount == 0;

	std::printf("client and server have the same level: %s\n", isSame ? "yes" : "NO");
	std::printf("level check %s\n", isRight ? "PASSED" : "FAILED");
	std::fflush(stdout);

	m_isCheck = false;
	RequestExit(isRight ? EXIT_SUCCESS : EXIT_FAILURE);
}

void LevelSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 390.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(380.0f, 270.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Level sample"))
	{
		ImGui::Text("F - spawn a crate    L - save and load");
		ImGui::Text("Esc - mouse look");
		ImGui::Text("W S A E Space Ctrl Shift - move the camera");
		ImGui::Separator();

		ImGui::Text("Level file loaded in %.1f ms", m_loadMilliseconds);
		ImGui::Text("Entities: %zu, bodies: %zu", m_check.entities, m_check.bodies);
		ImGui::TextWrapped("Saves to the bytes of the file: %s", m_isSavedAsFile ? "yes" : "NO");
		ImGui::Text("Crates spawned: %u", m_spawned);

		if (m_saveMilliseconds > 0.0f)
		{
			ImGui::Text("Saved in %.1f ms, loaded in %.1f ms", m_saveMilliseconds, m_reloadMilliseconds);
			ImGui::Text("Same after loading: %s", m_isReloadSame ? "yes" : "NO");
		}

		ImGui::Text("Issues: %zu of the load, %zu of the save", m_issues.size(), m_saveIssueCount);

		for (size_t i = 0; i < m_issues.size() && i < 5; i++)
			ImGui::TextWrapped("%s", m_issues[i].c_str());
	}

	ImGui::End();
}
