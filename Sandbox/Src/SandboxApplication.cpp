#include "SandboxApplication.h"

#include "Scene/EntityFactory.h"

void SandboxApplication::InitializeScene()
{
	EntityFactory::CreateCamera(graphics, scene, { 1.9f, 1.3f, -3.5f }, { 0.28f, -0.42f, 0.0f });
	EntityFactory::CreateCamera(graphics, scene);
	EntityFactory::CreateCamera(graphics, scene);
	//EntityFactory::CreateCube(graphics, scene, "material", { 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f });
	//scene.AddModelFromFile(graphics, "Assets/Models/nanosuit/nanosuit.obj");
	//scene.AddModelFromFile(graphics, "Assets/Models/sponza/sponza.obj", 1.0f / 40.0f);
	scene.AddModelFromFile(graphics, "Assets/Models/glTF/ABeautifulGame/glTF/ABeautifulGame.gltf", 10.0f);
	//scene.AddModelFromFile(graphics, "Assets/Models/intel_sponza/main1_sponza/NewSponza_Main_Yup_003.fbx", 1.0f);
	//scene.AddModelFromFile(graphics, "Assets/Models/intel_sponza/pkg_a_curtains/NewSponza_Curtains_FBX_YUp.fbx", 1.0f);

	//scene.AddModelFromFile(graphics, "Assets/Models/intel_sponza/main1_sponza/NewSponza_Main_glTF_003.gltf");
	//scene.AddModelFromFile(graphics, "Assets/Models/intel_sponza/pkg_a_curtains/NewSponza_Curtains_glTF.gltf");
	//scene.AddModelFromFile(graphics, "Assets/Models/intel_sponza/pkg_b_ivy/NewSponza_IvyGrowth_glTF.gltf");
	//scene.AddModelFromFile(graphics, "Assets/Models/intel_sponza/pkg_c_trees/NewSponza_CypressTree_glTF.gltf");

	EntityFactory::CreatePointLight(graphics, scene, { 3.2f, 3.0f, -3.6f }, { 60.0f, 54.0f, 44.0f });
	EntityFactory::CreatePointLight(graphics, scene, { -2.6f, 2.4f, 0.0f }, { 24.0f, 16.0f, 12.0f });

	PostProcessSettings& postProcess = scene.GetPostProcess();
	postProcess.toneMapping = ToneMapping::Aces;
	postProcess.ambientOcclusion.enabled = true;
}

void SandboxApplication::OnUpdate(float deltaTime)
{
	if (window.input.GetKeyDown(KEY_P))
		scene.AddModelFromFile(graphics, "Assets/Models/glTF/DamagedHelmet/glTF/DamagedHelmet.gltf");
}
