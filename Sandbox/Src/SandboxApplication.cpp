#include "SandboxApplication.h"

#include "Scene/EntityFactory.h"

void SandboxApplication::InitializeScene()
{
	EntityFactory::CreateCamera(graphics, scene);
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

	EntityFactory::CreatePointLight(graphics, scene);
}

void SandboxApplication::OnUpdate(float deltaTime)
{
	if (window.input.GetKeyDown(KEY_P))
		scene.AddModelFromFile(graphics, "Assets/Models/glTF/DamagedHelmet/glTF/DamagedHelmet.gltf");
}
