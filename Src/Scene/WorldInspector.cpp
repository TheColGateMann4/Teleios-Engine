#include "WorldInspector.h"

#include "Scene.h"
#include "Components/DecalComponent.h"
#include "Components/FoliageComponent.h"
#include "Components/LodComponent.h"
#include "Components/WaterComponent.h"

#include <imgui.h>

namespace
{
	void DrawLod(Scene& scene, Entity entity, const LodComponent& lod)
	{
		if (!ImGui::CollapsingHeader("Levels of detail", ImGuiTreeNodeFlags_DefaultOpen))
			return;

		// the levels can't change after the meshes were initialized
		for (size_t i = 0; i < lod.levels.size(); i++)
			ImGui::Text("Level %zu: from %.3f of the screen, %zu meshes", i, lod.levels[i].minScreenSize, lod.levels[i].meshes.size());

		if (const std::optional<unsigned int> level = scene.GetLevelOfDetail(entity))
		{
			if (*level < lod.levels.size())
				ImGui::Text("Shown: level %u", *level);
			else
				ImGui::Text("Shown: none, too small");
		}
	}

	void DrawFoliage(FoliageComponent& foliage)
	{
		if (!ImGui::CollapsingHeader("Foliage", ImGuiTreeNodeFlags_DefaultOpen))
			return;

		ImGui::PushID("Foliage");

		ImGui::Text("Copies: %zu", foliage.field ? foliage.field->instances.size() : size_t(0));
		ImGui::Text("Cells: %zu", foliage.field ? foliage.field->cells.size() : size_t(0));

		FoliageSettings& settings = foliage.settings;
		ImGui::SliderFloat("fullDensityDistance", &settings.fullDensityDistance, 0.0f, 100.0f, "%.1f");
		ImGui::SliderFloat("endDistance", &settings.endDistance, 1.0f, 300.0f, "%.1f");
		ImGui::SliderFloat("endDensity", &settings.endDensity, 0.0f, 1.0f);
		ImGui::SliderFloat("fadeDistance", &settings.fadeDistance, 0.1f, 50.0f, "%.1f");
		ImGui::SliderFloat("windStrength", &settings.windStrength, 0.0f, 0.5f);
		ImGui::SliderFloat("windSpeed", &settings.windSpeed, 0.0f, 5.0f);
		ImGui::SliderFloat("roughness", &settings.roughness, 0.0f, 1.0f);

		ImGui::PopID();
	}

	void DrawDecal(DecalComponent& decal)
	{
		if (!ImGui::CollapsingHeader("Decal", ImGuiTreeNodeFlags_DefaultOpen))
			return;

		ImGui::PushID("Decal");

		ImGui::SliderFloat("opacity", &decal.opacity, 0.0f, 1.0f);
		ImGui::SliderAngle("fadeStartAngle", &decal.fadeStartAngle, 0.0f, 90.0f);
		ImGui::SliderAngle("fadeEndAngle", &decal.fadeEndAngle, 0.0f, 90.0f);
		ImGui::SliderFloat("normalStrength", &decal.normalStrength, 0.0f, 3.0f);
		ImGui::InputInt("sortOrder", &decal.sortOrder);

		ImGui::PopID();
	}

	void DrawWater(WaterComponent& water)
	{
		if (!ImGui::CollapsingHeader("Water", ImGuiTreeNodeFlags_DefaultOpen))
			return;

		ImGui::PushID("Water");

		ImGui::DragFloat2("size", &water.size.x, 0.1f, 0.0f, 1000.0f, "%.1f");
		ImGui::ColorEdit3("color", &water.color.x, ImGuiColorEditFlags_Float);
		ImGui::SliderFloat("clarity", &water.clarity, 0.1f, 30.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("waveSize", &water.waveSize, 0.1f, 20.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("waveStrength", &water.waveStrength, 0.0f, 0.5f);
		ImGui::SliderFloat("waveSpeed", &water.waveSpeed, 0.0f, 5.0f);
		ImGui::SliderFloat("roughness", &water.roughness, 0.045f, 1.0f);

		ImGui::PopID();
	}
}

void WorldInspector::Draw(Scene& scene, Entity entity)
{
	Registry& registry = scene.GetRegistry();

	if (const LodComponent* lod = registry.TryGet<LodComponent>(entity))
		DrawLod(scene, entity, *lod);

	if (FoliageComponent* foliage = registry.TryGet<FoliageComponent>(entity))
		DrawFoliage(*foliage);

	if (DecalComponent* decal = registry.TryGet<DecalComponent>(entity))
		DrawDecal(*decal);

	if (WaterComponent* water = registry.TryGet<WaterComponent>(entity))
		DrawWater(*water);
}
