#include "AnimationSampleApplication.h"

#include "Animation/AnimationPose.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/JointAttachmentComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Error/ErrorHandler.h"
#include "Macros/ErrorMacros.h"
#include "System/Log.h"
#include "Networking/NetworkSampleHeadless.h" // console output and command line words

#include <imgui.h>

#include <charconv>
#include <format>

namespace
{
	constexpr const char* foxModel = "Assets/Models/glTF/Fox/glTF/Fox.gltf";
	constexpr float foxScale = 0.0127f; // about 1 m tall

	const DirectX::XMFLOAT3 walkerCenter = { 0.0f, 0.0f, 6.5f };
	constexpr float walkerRadius = 3.0f;
	constexpr float walkSpeed = 0.8f; // metres per second which the clips look right at
	constexpr float runSpeed = 2.8f;

	constexpr unsigned int crowdColumns = 40;

	const char* const checkNames[] =
	{
		"Head joint moves",
		"Box follows the head of the fox",
		"Cross-fade ends with one clip",
		"Culling box follows the pose and holds the head",
		"Crowd is drawn by the same jobs"
	};

	DirectX::XMFLOAT3 GetTranslation(DirectX::FXMMATRIX matrix)
	{
		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, matrix.r[3]);

		return result;
	}

	float Distance(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b)
	{
		return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
	}

	std::string GetClipName(const AnimationSet& animations, std::uint32_t clip)
	{
		return animations.clips[clip].name.empty() ? "clip " + std::to_string(clip) : animations.clips[clip].name;
	}
}

AnimationSampleApplication::AnimationSampleApplication(unsigned int width, unsigned int height, const char* name, std::optional<float> duration)
	:
	Application(width, height, name),
	m_duration(duration)
{

}

void AnimationSampleApplication::InitializeScene()
{
	EntityFactory::CreateCamera(graphics, scene, { 0.0f, 2.6f, -5.0f }, { 0.28f, 0.0f, 0.0f });

	// reaches far enough for the crowd
	const Entity light = EntityFactory::CreatePointLight(graphics, scene, { -1.5f, 7.0f, -3.0f }, { 9.0f, 8.5f, 7.8f });
	PointLightComponent& pointLight = scene.GetRegistry().Get<PointLightComponent>(light);
	pointLight.attenuationQuadratic = 0.02f;
	pointLight.attenuationLinear = 0.02f;

	scene.AddMaterial("ground", Material::CreateColored(graphics, { 0.42f, 0.44f, 0.48f }, 0.85f, 0.0f));
	scene.AddMaterial("headBox", Material::CreateColored(graphics, { 0.9f, 0.1f, 0.05f }, 0.5f, 0.0f));

	EntityFactory::CreateCube(graphics, scene, "ground", { 80.0f, 1.0f, 100.0f }, { 0.0f, -0.5f, 30.0f }, EntityFactory::noRotation, "Ground");

	const float side = DirectX::XM_PIDIV2;

	m_fox = AddCharacter("Fox", foxModel, foxScale, { -2.1f, 0.0f, 0.3f }, side * 0.6f, 0);
	AddCharacter("CesiumMan", "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf", 1.0f, { -0.7f, 0.0f, 0.0f }, side, 0);
	AddCharacter("RiggedFigure", "Assets/Models/glTF/RiggedFigure/glTF/RiggedFigure.gltf", 1.0f, { 0.4f, 0.0f, 0.0f }, 0.0f, 0);
	AddCharacter("BrainStem", "Assets/Models/glTF/BrainStem/glTF/BrainStem.gltf", 0.9f, { 1.5f, 0.0f, 0.0f }, 0.0f, 0);
	AddCharacter("AnimatedCube", "Assets/Models/glTF/AnimatedCube/glTF/AnimatedCube.gltf", 0.3f, { 2.7f, 0.6f, 0.0f }, 0.0f, 0);

	CreateHeadBox(m_fox);

	m_walker = AddCharacter("Walking fox", foxModel, foxScale, walkerCenter, 0.0f, 1);
}

Entity AnimationSampleApplication::AddCharacter(const std::string& name, const char* model, float scale, DirectX::XMFLOAT3 position, float yaw, std::uint32_t clip)
{
	const Entity root = scene.AddModelFromFile(graphics, model, scale);

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(root);
	transform.SetPosition(position);
	transform.SetEulerRotation({ 0.0f, yaw, 0.0f });

	scene.GetRegistry().Get<AnimatorComponent>(root).Play(clip);

	m_characters.push_back({ name, root });

	return root;
}

void AnimationSampleApplication::CreateHeadBox(Entity fox)
{
	const AnimationSet& animations = *scene.GetRegistry().Get<AnimatorComponent>(fox).GetAnimations();

	m_headJoint = animations.skeleton.FindJoint("b_Head_05");
	THROW_INTERNAL_ERROR_IF("Fox has no head joint", m_headJoint == Joint::none);

	AnimationPose pose;
	pose.SetBindPose(animations.skeleton);

	std::vector<DirectX::XMMATRIX> joints;
	pose.CalculateModelMatrices(animations.skeleton, joints);

	// the box stands above the head in the bind pose, whatever the axes of the joint are
	const DirectX::XMFLOAT3 head = GetTranslation(joints[m_headJoint]);
	const DirectX::XMMATRIX box = DirectX::XMMatrixTranslation(head.x, head.y + 0.22f, head.z);

	m_headBox = EntityFactory::CreateCube(graphics, scene, "headBox", { 0.16f, 0.16f, 0.16f }, { 0.0f, 0.0f, 0.0f }, EntityFactory::noRotation, "Box on the head");
	scene.SetParent(m_headBox, fox);

	JointAttachmentComponent& attachment = scene.GetRegistry().Add<JointAttachmentComponent>(m_headBox);
	attachment.animator = fox;
	attachment.joint = m_headJoint;
	attachment.offset = box * DirectX::XMMatrixInverse(nullptr, joints[m_headJoint]);
}

void AnimationSampleApplication::SetCrowd(unsigned int count)
{
	for (const Entity root : m_crowd)
		scene.DestroyEntity(root);

	m_crowd.clear();

	if (count == 0)
		return;

	m_crowd = scene.AddModelsFromFile(graphics, foxModel, foxScale, count);

	for (unsigned int i = 0; i < count; i++)
	{
		const Entity root = m_crowd[i];

		const float x = (float(i % crowdColumns) - float(crowdColumns - 1) * 0.5f) * 1.0f;
		const float z = 11.0f + float(i / crowdColumns) * 2.2f;

		TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(root);
		transform.SetPosition({ x, 0.0f, z });
		transform.SetEulerRotation({ 0.0f, float(i % 7) * 0.2f - 0.6f, 0.0f });

		AnimatorComponent& animator = scene.GetRegistry().Get<AnimatorComponent>(root);
		animator.Play((i * 7) % static_cast<std::uint32_t>(animator.GetAnimations()->clips.size()));
		animator.SetTime(float(i) * 0.137f);
		animator.SetSpeed(0.8f + 0.05f * float(i % 9));
	}
}

void AnimationSampleApplication::OnUpdate(float deltaTime)
{
	// the first frame includes the whole loading
	if (m_isFirstFrame)
	{
		m_isFirstFrame = false;
		deltaTime = 0.0f;

		if (m_duration)
			NetworkSampleConsole::Print("ready");
	}

	if (window.input.GetKeyDown(KEY_M))
		SetCrowd(m_crowd.empty() ? 100 : m_crowd.size() == 100 ? 500 : m_crowd.size() == 500 ? 1000 : 0);

	if (window.input.GetKeyDown(KEY_P))
	{
		AnimatorComponent& animator = scene.GetRegistry().Get<AnimatorComponent>(m_characters[m_selected].root);
		animator.SetPaused(!animator.IsPaused());
	}

	if (m_duration)
		RunScript((std::min)(deltaTime, 0.1f));

	UpdateWalker(deltaTime);
	DrawPanel();
}

void AnimationSampleApplication::OnLateUpdate(float deltaTime)
{
	UpdateChecks();
}

void AnimationSampleApplication::UpdateWalker(float deltaTime)
{
	if (!scene.IsAlive(m_walker))
		return;

	m_walkerTime += deltaTime;

	if (m_isWalkerSpeedAutomatic)
		m_walkerSpeed = 1.8f - 1.2f * std::cos(m_walkerTime * 0.8f);

	m_walkerWeight = std::clamp((m_walkerSpeed - walkSpeed) / (runSpeed - walkSpeed), 0.0f, 1.0f);

	AnimatorComponent& animator = scene.GetRegistry().Get<AnimatorComponent>(m_walker);
	const AnimationSet& animations = *animator.GetAnimations();
	const std::uint32_t walk = animations.FindClip("Walk");
	const std::uint32_t run = animations.FindClip("Run");

	// both clips take the same time for a cycle, so the steps of the blend stay together
	const float walkDuration = animations.clips[walk].duration;
	const float runDuration = animations.clips[run].duration;
	const float cycle = std::lerp(walkDuration, runDuration, m_walkerWeight);
	const float rate = m_walkerSpeed / std::lerp(walkSpeed, runSpeed, m_walkerWeight);

	animator.SetBlend(walk, run, m_walkerWeight, rate * walkDuration / cycle, rate * runDuration / cycle);

	m_walkerAngle = std::fmod(m_walkerAngle + m_walkerSpeed / walkerRadius * deltaTime, DirectX::XM_2PI);

	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(m_walker);
	transform.SetPosition({ walkerCenter.x + walkerRadius * std::cos(m_walkerAngle), 0.0f, walkerCenter.z + walkerRadius * std::sin(m_walkerAngle) });
	transform.SetEulerRotation({ 0.0f, DirectX::XM_PI - m_walkerAngle, 0.0f }); // the model faces -z
}

void AnimationSampleApplication::RunScript(float deltaTime)
{
	m_time += deltaTime;

	const float fraction = m_time / *m_duration;

	struct Phase
	{
		float start;
		unsigned int crowd;
	};

	// parts of the duration, the last one reuses what the removed crowd had
	static constexpr Phase phases[] = { { 0.0f, 0 }, { 0.3f, 100 }, { 0.4f, 500 }, { 0.65f, 1000 }, { 0.9f, 100 } };

	if (m_phase + 1 < static_cast<int>(std::size(phases)) && fraction >= phases[m_phase + 1].start)
	{
		PrintPerformance("crowd " + std::to_string(m_crowd.size()));

		m_phase++;
		SetCrowd(phases[m_phase].crowd);

		// a view over the crowd
		const Entity camera = scene.GetActiveCamera();
		scene.GetRegistry().Get<TransformComponent>(camera).SetPosition({ 0.0f, 6.0f, -4.0f });
		scene.GetRegistry().Get<TransformComponent>(camera).SetEulerRotation({ 0.36f, 0.0f, 0.0f });

		if (FreeCameraComponent* freeCamera = scene.GetRegistry().TryGet<FreeCameraComponent>(camera))
			freeCamera->pitch = 0.36f;
	}

	// a cross-fade of the fox
	AnimatorComponent& fox = scene.GetRegistry().Get<AnimatorComponent>(m_fox);
	const std::uint32_t walk = fox.GetAnimations()->FindClip("Walk");

	if (m_checks[check_fade] == CheckResult::Waiting)
	{
		if (fraction >= 0.12f && fox.GetPlayingClips().back().clip != walk)
			fox.Play(walk, 0.5f);

		if (fraction >= 0.12f && m_time >= 0.12f * *m_duration + 0.8f)
			Decide(check_fade, fox.GetPlayingClips().size() == 1 && fox.GetPlayingClips().back().clip == walk && fox.GetPlayingClips().back().weight == 1.0f);
	}

	if (m_time >= *m_duration)
	{
		PrintPerformance("crowd " + std::to_string(m_crowd.size()));
		PrintChecks();

		m_duration.reset();
		PostQuitMessage(EXIT_SUCCESS);
	}
}

void AnimationSampleApplication::UpdateChecks()
{
	const Registry& registry = scene.GetRegistry();

	if (!scene.IsAlive(m_fox) || !scene.IsAlive(m_headBox))
		return;

	const AnimatorComponent& animator = registry.Get<AnimatorComponent>(m_fox);

	if (animator.GetPoseRevision() == 0)
		return;

	const DirectX::XMMATRIX headMatrix = animator.GetModelMatrices()[m_headJoint];
	const DirectX::XMFLOAT3 head = GetTranslation(headMatrix);

	if (!m_headStart)
		m_headStart = head;

	m_headTravel = (std::max)(m_headTravel, Distance(head, *m_headStart));

	const DirectX::XMFLOAT3 expected = GetTranslation(registry.Get<JointAttachmentComponent>(m_headBox).offset * headMatrix);
	m_attachmentError = (std::max)(m_attachmentError, Distance(expected, registry.Get<TransformComponent>(m_headBox).GetPosition()));

	// the skin of the fox is its child
	for (const Entity child : registry.Get<HierarchyComponent>(m_fox).children)
	{
		const SkinComponent* skin = registry.TryGet<SkinComponent>(child);
		const MeshComponent* mesh = registry.TryGet<MeshComponent>(child);

		if (skin == nullptr || mesh == nullptr || !mesh->initialized || skin->revision == 0)
			continue;

		const BoundingBox& box = mesh->boundingBox;

		m_isBoxWrong = m_isBoxWrong || head.x < box.min.x || head.x > box.max.x || head.y < box.min.y || head.y > box.max.y || head.z < box.min.z || head.z > box.max.z;

		const float size = box.max.y - box.min.y + box.max.z - box.min.z;

		if (!m_boxStartWidth)
			m_boxStartWidth = size;

		m_boxWidthChange = (std::max)(m_boxWidthChange, std::abs(size - *m_boxStartWidth));
	}

	// decided after some seconds of animation
	if (m_walkerTime >= 2.0f)
	{
		Decide(check_joint, m_headTravel > 0.02f);
		Decide(check_attachment, m_headTravel > 0.02f && m_attachmentError < 0.001f);
		Decide(check_box, !m_isBoxWrong && m_boxWidthChange > 0.01f);
	}

	// statistics are those of the last drawn frame
	const DrawStatistics statistics = graphics.GetRenderer().GetDrawStatistics();

	if (m_crowd.empty())
	{
		m_jobsWithoutCrowd = statistics.jobs;
		m_instancesWithoutCrowd = statistics.instances;
	}
	else if (m_jobsWithoutCrowd != 0 && statistics.instances >= m_instancesWithoutCrowd + 100)
		Decide(check_crowd, statistics.jobs == m_jobsWithoutCrowd);
}

void AnimationSampleApplication::Decide(CheckType check, bool passed)
{
	// results are latched
	if (m_checks[check] == CheckResult::Waiting)
		m_checks[check] = passed ? CheckResult::Passed : CheckResult::Failed;
}

void AnimationSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 390.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(380.0f, 560.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Animation sample"))
	{
		ImGui::Text("M - crowd of 100 / 500 / 1000 / none");
		ImGui::Text("P - pause      Esc - mouse look");
		ImGui::Text("W S A E Space Ctrl Shift - move the camera");
		ImGui::Separator();

		if (ImGui::BeginCombo("Character", m_characters[m_selected].name.c_str()))
		{
			for (int i = 0; i < static_cast<int>(m_characters.size()); i++)
				if (ImGui::Selectable(m_characters[i].name.c_str(), i == m_selected))
					m_selected = i;

			ImGui::EndCombo();
		}

		DrawAnimatorControls(m_characters[m_selected].root);
		ImGui::Separator();

		ImGui::Checkbox("Walker changes speed", &m_isWalkerSpeedAutomatic);

		if (ImGui::SliderFloat("Walker m/s", &m_walkerSpeed, 0.1f, 3.5f, "%.2f"))
			m_isWalkerSpeedAutomatic = false;

		ImGui::Text("Walker: walk %.2f, run %.2f", 1.0f - m_walkerWeight, m_walkerWeight);
		ImGui::Separator();

		ImGui::Text("Crowd: %zu", m_crowd.size());

		for (const unsigned int count : { 0u, 100u, 500u, 1000u })
		{
			if (count != 0)
				ImGui::SameLine();

			if (ImGui::Button(std::to_string(count).c_str()))
				SetCrowd(count);
		}

		const DrawStatistics statistics = graphics.GetRenderer().GetDrawStatistics();
		ImGui::Text("Jobs %zu, draws %zu, instances %zu", statistics.jobs, statistics.draws, statistics.instances);
		ImGui::Separator();

		for (size_t i = 0; i < m_checks.size(); i++)
		{
			if (m_checks[i] == CheckResult::Waiting)
				ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.8f, 1.0f), "waiting  %s", checkNames[i]);
			else if (m_checks[i] == CheckResult::Passed)
				ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "PASS     %s", checkNames[i]);
			else
				ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "FAIL     %s", checkNames[i]);
		}
	}

	ImGui::End();
}

void AnimationSampleApplication::DrawAnimatorControls(Entity root)
{
	if (!scene.IsAlive(root))
		return;

	AnimatorComponent& animator = scene.GetRegistry().Get<AnimatorComponent>(root);
	const AnimationSet& animations = *animator.GetAnimations();

	for (std::uint32_t clip = 0; clip < animations.clips.size(); clip++)
	{
		ImGui::PushID(static_cast<int>(clip));

		if (ImGui::Button(GetClipName(animations, clip).c_str()))
			animator.Play(clip, m_fadeTime);

		if (clip % 3 != 2 && clip + 1 < animations.clips.size())
			ImGui::SameLine();

		ImGui::PopID();
	}

	ImGui::SliderFloat("Fade time", &m_fadeTime, 0.0f, 2.0f, "%.2f s");

	float speed = animator.GetSpeed();

	if (ImGui::SliderFloat("Speed", &speed, -2.0f, 2.0f, "%.2f"))
		animator.SetSpeed(speed);

	bool isPaused = animator.IsPaused();

	if (ImGui::Checkbox("Paused", &isPaused))
		animator.SetPaused(isPaused);

	if (animator.GetPlayingClips().empty())
		return;

	float time = animator.GetTime();

	if (ImGui::SliderFloat("Time", &time, 0.0f, animations.clips[animator.GetPlayingClips().back().clip].duration, "%.2f s", ImGuiSliderFlags_AlwaysClamp))
		animator.SetTime(time);

	for (const AnimatorComponent::PlayingClip& playing : animator.GetPlayingClips())
		ImGui::Text("%s: %.2f s, weight %.2f", GetClipName(animations, playing.clip).c_str(), playing.time, playing.weight);
}

void AnimationSampleApplication::PrintPerformance(const std::string& label)
{
	const DrawStatistics statistics = graphics.GetRenderer().GetDrawStatistics();
	Profiler& profiler = graphics.GetProfiler();

	std::string text = std::format("performance, {}: CPU work {:.2f} ms", label, profiler.GetCPUProfiler().GetWork().average);

	for (const CPUProfiler::Node& node : profiler.GetCPUProfiler().GetNodes())
		for (const char* step : { "Animation", "Scene update", "Upload skins", "Upload transforms", "Visibility", "Render" })
			if (std::string_view(node.name) == step)
				text += std::format(", {} {:.3f}", node.name, node.statistics.average);

	text += std::format("; GPU {:.2f} ms", profiler.GetGPUProfiler().GetTotal().average);

	for (const GPUProfiler::Step& step : profiler.GetGPUProfiler().GetSteps())
		if (step.statistics.average >= 0.05f)
			text += std::format(", {} {:.2f}", step.name, step.statistics.average);

	text += std::format("; jobs {}, draws {}, instances {}", statistics.jobs, statistics.draws, statistics.instances);

	NetworkSampleConsole::Print(text);
}

void AnimationSampleApplication::PrintChecks()
{
	for (size_t i = 0; i < m_checks.size(); i++)
		NetworkSampleConsole::Print(std::format("{}  {}", m_checks[i] == CheckResult::Passed ? "PASS" : m_checks[i] == CheckResult::Failed ? "FAIL" : "not decided", checkNames[i]));

	NetworkSampleConsole::Print(std::format("head travel {:.3f} m, attachment error {:.6f} m, box size change {:.3f} m, jobs without crowd {}",
		m_headTravel, m_attachmentError, m_boxWidthChange, m_jobsWithoutCrowd));
}

int RunScriptedAnimationSample(const char* commandLine)
{
	NetworkSampleConsole::Initialize();

	try
	{
		std::optional<float> duration;

		const std::vector<std::string> words = SplitCommandLine(commandLine);

		for (size_t i = 0; i + 1 < words.size(); i++)
		{
			float value = 0.0f;

			if (words[i] == "-duration" && std::from_chars(words[i + 1].data(), words[i + 1].data() + words[i + 1].size(), value).ec == std::errc{} && value > 0.0f)
				duration = value;
		}

		if (!duration)
		{
			NetworkSampleConsole::Print("error: -duration needs a number of seconds");
			return EXIT_FAILURE;
		}

		// the same size as the other samples
		const unsigned int width = static_cast<unsigned int>(std::round(float(GetSystemMetrics(SM_CXSCREEN)) * 0.625f));
		const unsigned int height = static_cast<unsigned int>(std::round(float(GetSystemMetrics(SM_CYSCREEN)) * 0.83333333333f));

		return AnimationSampleApplication(width, height, "Teleios Engine", duration).Run();
	}
	// a scripted run has nobody who would close a box with an error
	catch (ErrorHandler::Exception& exception)
	{
		Log::Write(LogLevel::Error, "sandbox", exception.what());
		NetworkSampleConsole::Print("error: " + std::string(exception.what()));
	}
	catch (std::exception& exception)
	{
		Log::Write(LogLevel::Error, "sandbox", exception.what());
		NetworkSampleConsole::Print(std::string("error: ") + exception.what());
	}

	return EXIT_FAILURE;
}
