#include "EditorTerrainPanel.h"

#include "Macros/ErrorMacros.h"
#include "Scene/DebugDraw.h"
#include "Scene/Scene.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Terrain/TerrainQueries.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	constexpr const char* dialogName = "Create terrain";

	constexpr std::pair<TerrainTool, const char*> tools[] = { { TerrainTool::Raise, "Raise" }, { TerrainTool::Smooth, "Smooth" },
		{ TerrainTool::Flatten, "Flatten" }, { TerrainTool::Hole, "Hole" }, { TerrainTool::Paint, "Paint" }, { TerrainTool::Foliage, "Plants" } };

	const char* GetHint(TerrainTool tool)
	{
		switch (tool)
		{
			case TerrainTool::Raise:
				return "Drag to raise, with Shift to lower";
			case TerrainTool::Smooth:
				return "Drag to even out";
			case TerrainTool::Flatten:
				return "Drag to level at the height where the stroke starts, or the typed one";
			case TerrainTool::Hole:
				return "Drag to cut a hole, with Shift to close it";
			case TerrainTool::Paint:
				return "Drag to paint the layer, with Shift the first one";
			case TerrainTool::Foliage:
				return "Drag to grow the plant, with Shift to erase it";
			case TerrainTool::None:
			default:
				return "Choose a brush, or press 1 to 6";
		}
	}
}

void EditorTerrainPanel::AskForTerrain(DirectX::XMFLOAT3 point)
{
	m_ask = point;
	m_isAskNew = true;
}

bool EditorTerrainPanel::IsAsking() const
{
	return m_ask.has_value();
}

void EditorTerrainPanel::Reset()
{
	tool.Reset();
	m_ask.reset();
	m_layer.reset();
	m_kind.reset();
	m_lastTile = 0;
}

void EditorTerrainPanel::Show()
{
	m_isFocusWanted = true;
}

Entity EditorTerrainPanel::GetTile(const EditorDocument& document) const
{
	const Registry& registry = document.GetScene().GetRegistry();

	for (const Entity entity : document.GetSelectedEntities())
		if (registry.Has<TerrainComponent>(entity))
			return entity;

	if (const std::optional<DirectX::XMFLOAT3> hit = tool.GetHit())
		if (const Entity entity = EditorTerrain::FindTileAt(document, hit->x, hit->z); !entity.IsNull())
			m_lastTile = registry.Get<IdComponent>(entity).id;

	if (const Entity entity = document.Find(m_lastTile); !entity.IsNull() && registry.Has<TerrainComponent>(entity))
		return entity;

	const std::vector<Entity> tiles = EditorTerrain::GetTiles(document);

	return tiles.empty() ? Entity() : tiles.front();
}

bool EditorTerrainPanel::HandleKey(EditorDocument& document, unsigned int key)
{
	if (key == VK_ESCAPE)
	{
		if (!tool.IsActive())
			return false;

		tool.Toggle(document, tool.tool);

		return true;
	}

	if (key < '1' || key >= '1' + std::size(tools))
		return false;

	tool.Toggle(document, tools[key - '1'].first);

	if (tool.IsActive())
		Show();

	return true;
}

void EditorTerrainPanel::ChangeByWheel(float notches, bool isControl, bool isShift)
{
	EditorBrushSettings& brush = tool.brush;

	if (isControl && isShift)
		brush.softness = std::clamp(brush.softness + notches * 0.05f, 0.0f, 1.0f);
	else if (isControl)
		brush.radius = std::clamp(brush.radius * std::pow(1.15f, notches), EditorBrushSettings::minRadius, EditorBrushSettings::maxRadius);
	else if (isShift)
		brush.strength = std::clamp(brush.strength + notches * 0.05f, 0.05f, 1.0f);
}

void EditorTerrainPanel::DrawRing(const EditorDocument& document, DebugDraw& debugDraw) const
{
	const std::optional<DirectX::XMFLOAT3> hit = tool.GetHit();

	if (!tool.IsActive() || !hit)
		return;

	const Scene& scene = document.GetScene();
	const std::vector<Entity> tiles = EditorTerrain::GetTiles(document);

	// the height of the ground as it is now, also over holes
	const auto place = [&](float x, float z)
		{
			for (const Entity entity : tiles)
			{
				const DirectX::XMFLOAT3 position = EditorTerrain::GetPosition(scene, entity);
				const TerrainTileData& tile = *scene.GetRegistry().Get<TerrainComponent>(entity).tile;

				if (const std::optional<float> height = TerrainQueries::GetHeight(tile, x - position.x, z - position.z))
					return DirectX::XMFLOAT3{ x, position.y + *height + 0.05f, z };
			}

			return DirectX::XMFLOAT3{ x, hit->y, z };
		};

	const auto circle = [&](float radius, const DebugColor& color)
		{
			const int count = std::clamp(static_cast<int>(radius * 8.0f), 32, 256);
			DirectX::XMFLOAT3 last = place(hit->x + radius, hit->z);

			for (int i = 1; i <= count; i++)
			{
				const float angle = DirectX::XM_2PI * static_cast<float>(i) / static_cast<float>(count);
				const DirectX::XMFLOAT3 next = place(hit->x + std::cos(angle) * radius, hit->z + std::sin(angle) * radius);

				debugDraw.Line(last, next, { color, 0.0f, DebugDepth::AlwaysVisible });
				last = next;
			}
		};

	circle(tool.brush.radius, { 1.0f, 0.75f, 0.1f });

	if (tool.brush.softness > 0.0f && tool.brush.softness < 1.0f)
		circle(tool.brush.radius * (1.0f - tool.brush.softness), { 1.0f, 0.75f, 0.1f, 0.5f });
}

void EditorTerrainPanel::Draw(EditorDocument& document, std::span<const AssetInfo> assets)
{
	if (m_isFocusWanted)
		ImGui::SetNextWindowFocus();

	m_isFocusWanted = false;

	if (ImGui::Begin(name))
	{
		if (EditorTerrain::GetTiles(document).empty())
		{
			ImGui::TextWrapped("The scene has no terrain: Create > Terrain...");
		}
		else
		{
			DrawBrush(document);

			if (ImGui::CollapsingHeader("Layers", ImGuiTreeNodeFlags_DefaultOpen))
				DrawLayers(document, assets);

			if (ImGui::CollapsingHeader("Plants", ImGuiTreeNodeFlags_DefaultOpen))
				DrawKinds(document, assets);

			if (ImGui::CollapsingHeader("Tiles"))
				DrawTiles(document);
		}
	}

	ImGui::End();
}

void EditorTerrainPanel::DrawBrush(EditorDocument& document)
{
	EditorBrushSettings& brush = tool.brush;

	for (size_t i = 0; i < std::size(tools); i++)
	{
		if (i % 3 != 0)
			ImGui::SameLine(static_cast<float>(i % 3) * 90.0f);

		if (ImGui::RadioButton(tools[i].second, tool.tool == tools[i].first))
			tool.Toggle(document, tools[i].first);
	}

	ImGui::TextWrapped("%s", GetHint(tool.tool));

	ImGui::PushItemWidth(-90.0f);
	ImGui::SliderFloat("radius", &brush.radius, EditorBrushSettings::minRadius, EditorBrushSettings::maxRadius, "%.1f m",
		ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("Ctrl + wheel");
	ImGui::SliderFloat("strength", &brush.strength, 0.05f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("Shift + wheel");
	ImGui::SliderFloat("softness", &brush.softness, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("Ctrl + Shift + wheel");
	ImGui::PopItemWidth();

	if (tool.tool == TerrainTool::Flatten)
	{
		ImGui::Checkbox("to a typed height", &brush.usesFixedHeight);

		if (brush.usesFixedHeight)
		{
			ImGui::SetNextItemWidth(-90.0f);
			ImGui::InputFloat("height", &brush.fixedHeight, 0.5f, 5.0f, "%.2f m");
		}
	}

	ImGui::Checkbox("Objects follow the ground", &brush.movesObjects);
}

bool EditorTerrainPanel::ChooseAsset(const char* label, std::string& path, std::span<const AssetInfo> assets, AssetType type)
{
	bool isChosen = false;
	const size_t slash = path.find_last_of('/');
	const std::string shown = path.empty() ? "none" : path.substr(slash == std::string::npos ? 0 : slash + 1);

	ImGui::PushID(label);

	if (ImGui::Button(shown.c_str(), ImVec2(-90.0f, 0.0f)))
	{
		m_search.clear();
		ImGui::OpenPopup("assets");
	}

	if (!path.empty())
		ImGui::SetItemTooltip("%s", path.c_str());

	ImGui::SameLine();
	ImGui::TextUnformatted(label);

	ImGui::SetNextWindowSize(ImVec2(520.0f, 320.0f), ImGuiCond_Appearing);

	if (ImGui::BeginPopup("assets"))
	{
		if (ImGui::IsWindowAppearing())
			ImGui::SetKeyboardFocusHere();

		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##search", "Search", &m_search);

		if (ImGui::Selectable("none"))
		{
			path.clear();
			isChosen = true;
		}

		for (const AssetInfo& asset : assets)
		{
			if (asset.type != type || (!m_search.empty()
				&& ImStristr(asset.path.c_str(), nullptr, m_search.c_str(), nullptr) == nullptr))
				continue;

			if (ImGui::Selectable(asset.path.c_str()))
			{
				path = asset.path;
				isChosen = true;
			}
		}

		ImGui::EndPopup();
	}

	ImGui::PopID();

	return isChosen;
}

void EditorTerrainPanel::DrawLayers(EditorDocument& document, std::span<const AssetInfo> assets)
{
	const Entity entity = GetTile(document);

	if (entity.IsNull())
		return;

	const Registry& registry = document.GetScene().GetRegistry();
	const std::uint64_t id = registry.Get<IdComponent>(entity).id;
	const std::vector<TerrainLayer> layers = registry.Get<TerrainComponent>(entity).tile->layers;
	std::uint32_t& chosen = tool.brush.layer;
	chosen = (std::min)(chosen, static_cast<std::uint32_t>(layers.size() - 1));

	for (std::uint32_t i = 0; i < layers.size(); i++)
	{
		ImGui::PushID(static_cast<int>(i));
		ImGui::ColorButton("##tint", ImVec4(layers[i].tint.x, layers[i].tint.y, layers[i].tint.z, 1.0f), ImGuiColorEditFlags_NoTooltip);
		ImGui::SameLine();

		if (ImGui::Selectable(layers[i].name.c_str(), chosen == i))
			chosen = i;

		ImGui::PopID();
	}

	if (layers.size() < TerrainTileData::maxLayers && ImGui::SmallButton("Add layer"))
	{
		TerrainLayer layer;
		layer.name = std::format("Layer {}", layers.size() + 1);
		layer.tint = { 0.3f, 0.3f, 0.3f };

		if (EditorTerrain::AddLayer(document, id, layer))
			chosen = static_cast<std::uint32_t>(layers.size());

		return;
	}

	ImGui::SameLine();

	if (layers.size() > 1 && ImGui::SmallButton("Remove layer"))
	{
		EditorTerrain::RemoveLayer(document, id, chosen);
		m_layer.reset();

		return;
	}

	// what is edited, else what the tile has
	if (!m_layer || m_layerIndex != chosen || !ImGui::IsAnyItemActive())
	{
		m_layer = layers[chosen];
		m_layerIndex = chosen;
	}

	TerrainLayer& layer = *m_layer;
	bool isDone = false;

	ImGui::PushItemWidth(-90.0f);
	ImGui::InputText("name", &layer.name);
	isDone |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::ColorEdit3("tint", &layer.tint.x);
	isDone |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("repeat", &layer.repeatSize, 0.1f, 0.1f, 1000.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
	isDone |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::PopItemWidth();

	isDone |= ImGui::Checkbox("hide repetition", &layer.hidesRepetition);
	isDone |= ChooseAsset("albedo", layer.albedoTexture, assets, AssetType::Texture);
	isDone |= ChooseAsset("normal", layer.normalTexture, assets, AssetType::Texture);
	isDone |= ChooseAsset("orm", layer.ormTexture, assets, AssetType::Texture);

	if (isDone && !layer.name.empty())
	{
		EditorTerrain::ChangeLayer(document, id, chosen, layer);
		m_layer.reset();

		return;
	}

	if (ImGui::TreeNode("Fill by slope and height"))
	{
		ImGui::PushItemWidth(-90.0f);
		ImGui::DragFloatRange2("slope", &m_rule.minSlope, &m_rule.maxSlope, 1.0f, 0.0f, 90.0f, "%.0f deg", "%.0f deg");
		ImGui::DragFloatRange2("height", &m_rule.minHeight, &m_rule.maxHeight, 0.5f, -1000.0f, 1000.0f, "%.1f m", "%.1f m");
		ImGui::DragFloat("blend", &m_rule.blend, 0.5f, 0.0f, 90.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::PopItemWidth();

		if (ImGui::Button("Paint this layer there"))
			EditorTerrain::FillLayer(document, id, chosen, m_rule);

		ImGui::TreePop();
	}
}

void EditorTerrainPanel::DrawKinds(EditorDocument& document, std::span<const AssetInfo> assets)
{
	const std::vector<std::shared_ptr<const FoliagePaintKind>> kinds = EditorTerrain::GetKinds(document);
	std::string& chosen = tool.brush.kind;

	if (!kinds.empty() && std::ranges::none_of(kinds, [&](const auto& kind) { return kind->name == chosen; }))
		chosen = kinds.front()->name;

	for (const auto& kind : kinds)
		if (ImGui::Selectable(kind->name.c_str(), kind->name == chosen))
			chosen = kind->name;

	const auto add = [&](FoliagePaintKind kind)
		{
			std::string added;

			if (EditorTerrain::AddKind(document, std::move(kind), &added))
				chosen = added;
		};

	if (ImGui::SmallButton("Add grass"))
		return add(EditorTerrain::MakeGrassKind());

	ImGui::SameLine();

	if (ImGui::SmallButton("Add flowers"))
		return add(EditorTerrain::MakeFlowerKind());

	ImGui::SameLine();

	if (ImGui::SmallButton("Add pine"))
		return add(EditorTerrain::MakePineKind());

	std::string model;

	if (ChooseAsset("add model", model, assets, AssetType::Model) && !model.empty())
	{
		try
		{
			add(EditorTerrain::MakeModelKind(model));
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			document.Report(std::format("{}: {}", model, exception.GetErrorString()));
		}
		catch (const ErrorHandler::Exception& exception)
		{
			document.Report(std::format("{}: {}", model, exception.what()));
		}

		return;
	}

	const auto found = std::ranges::find_if(kinds, [&](const auto& kind) { return kind->name == chosen; });

	if (found == kinds.end())
		return;

	ImGui::Separator();

	if (ImGui::SmallButton("Fill everywhere"))
		EditorTerrain::FillKind(document, chosen, true);

	ImGui::SameLine();

	if (ImGui::SmallButton("Clear"))
		EditorTerrain::FillKind(document, chosen, false);

	ImGui::SameLine();

	if (ImGui::SmallButton("Remove"))
	{
		EditorTerrain::RemoveKind(document, chosen);
		m_kind.reset();

		return;
	}

	if (!m_kind || m_kindName != chosen || !ImGui::IsAnyItemActive())
	{
		m_kind = **found;
		m_kindName = chosen;
	}

	FoliagePaintKind& kind = *m_kind;
	bool isDone = false;

	const auto drag = [&](const char* label, float* value, float speed, float low, float high, const char* format)
		{
			ImGui::DragFloat(label, value, speed, low, high, format, ImGuiSliderFlags_AlwaysClamp);
			isDone |= ImGui::IsItemDeactivatedAfterEdit();
		};

	ImGui::PushItemWidth(-90.0f);
	ImGui::InputText("name##kind", &kind.name);
	isDone |= ImGui::IsItemDeactivatedAfterEdit();
	drag("per m2", &kind.density, 0.02f, 0.01f, PaintedFoliage::maxDensity, "%.2f");

	ImGui::DragFloatRange2("size", &kind.minScale, &kind.maxScale, 0.02f, 0.05f, 20.0f, "%.2f", "%.2f", ImGuiSliderFlags_AlwaysClamp);
	isDone |= ImGui::IsItemDeactivatedAfterEdit();

	ImGui::ColorEdit3("foot", &kind.baseColor.x);
	isDone |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::ColorEdit3("tip", &kind.tipColor.x);
	isDone |= ImGui::IsItemDeactivatedAfterEdit();

	drag("max slope", &kind.maxSlope, 1.0f, 0.0f, 90.0f, "%.0f deg");
	// the ends of the range mean no limit
	drag("lowest", &kind.minHeight, 0.5f, -TerrainTileData::maxHeight, TerrainTileData::maxHeight,
		kind.minHeight <= -TerrainTileData::maxHeight ? "any" : "%.1f m");
	drag("highest", &kind.maxHeight, 0.5f, -TerrainTileData::maxHeight, TerrainTileData::maxHeight,
		kind.maxHeight >= TerrainTileData::maxHeight ? "any" : "%.1f m");

	const Entity entity = GetTile(document);

	if (!entity.IsNull() && ImGui::BeginCombo("on layer", kind.layer.empty() ? "all ground" : kind.layer.c_str()))
	{
		if (ImGui::Selectable("all ground", kind.layer.empty()))
		{
			kind.layer.clear();
			isDone = true;
		}

		for (const TerrainLayer& layer : document.GetScene().GetRegistry().Get<TerrainComponent>(entity).tile->layers)
			if (ImGui::Selectable(layer.name.c_str(), kind.layer == layer.name))
			{
				kind.layer = layer.name;
				isDone = true;
			}

		ImGui::EndCombo();
	}

	drag("seen to", &kind.drawDistance, 1.0f, 5.0f, 2000.0f, "%.0f m");
	ImGui::PopItemWidth();

	if (isDone)
	{
		const std::string old = chosen;

		if (EditorTerrain::ChangeKind(document, old, kind) && !kind.name.empty()
			&& std::ranges::none_of(kinds, [&](const auto& other) { return other->name == kind.name; }))
			chosen = kind.name;

		m_kind.reset();
	}
}

void EditorTerrainPanel::DrawTiles(EditorDocument& document)
{
	const Entity entity = GetTile(document);

	if (entity.IsNull())
		return;

	ImGui::Text("%zu tiles, beside %s:", EditorTerrain::GetTiles(document).size(), document.GetScene().GetDisplayName(entity).c_str());

	const std::uint64_t id = document.GetScene().GetRegistry().Get<IdComponent>(entity).id;
	const std::pair<TerrainEdge, const char*> sides[] = { { TerrainEdge::LowX, "-X" }, { TerrainEdge::HighX, "+X" }, { TerrainEdge::LowZ, "-Z" },
		{ TerrainEdge::HighZ, "+Z" } };

	for (const auto& [side, label] : sides)
	{
		ImGui::BeginDisabled(EditorTerrain::HasNeighbor(document, entity, side));

		if (ImGui::Button(std::format("Add tile {}", label).c_str()))
			EditorTerrain::AddBeside(document, id, side);

		ImGui::EndDisabled();
		ImGui::SameLine();
	}

	ImGui::NewLine();
}

void EditorTerrainPanel::DrawDialog(EditorDocument& document)
{
	if (!m_ask)
		return;

	if (m_isAskNew)
		ImGui::OpenPopup(dialogName);

	m_isAskNew = false;

	if (!ImGui::BeginPopupModal(dialogName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::PushItemWidth(180.0f);

	const auto combo = [](const char* label, std::uint32_t& value, std::initializer_list<std::uint32_t> values, const std::function<std::string(std::uint32_t)>& text)
		{
			if (!ImGui::BeginCombo(label, text(value).c_str()))
				return;

			for (const std::uint32_t option : values)
				if (ImGui::Selectable(text(option).c_str(), option == value))
					value = option;

			ImGui::EndCombo();
		};

	ImGui::DragFloat("tile size", &m_options.size, 1.0f, 16.0f, 2048.0f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
	combo("samples", m_options.heightSamples, { 65u, 129u, 257u, 513u, 1025u },
		[&](std::uint32_t value) { return std::format("{} ({:.2f} m apart)", value, m_options.size / static_cast<float>(value - 1)); });
	combo("paint detail", m_options.weightResolution, { 128u, 256u, 512u, 1024u }, [](std::uint32_t value) { return std::format("{}", value); });
	ImGui::DragFloat("depth below", &m_options.depth, 0.5f, 0.0f, 10000.0f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
	ImGui::DragFloat("height above", &m_options.height, 0.5f, 1.0f, 10000.0f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);

	int tiles[2] = { static_cast<int>(m_options.tilesX), static_cast<int>(m_options.tilesZ) };

	if (ImGui::SliderInt2("tiles", tiles, 1, 8, "%d", ImGuiSliderFlags_AlwaysClamp))
	{
		m_options.tilesX = static_cast<std::uint32_t>(tiles[0]);
		m_options.tilesZ = static_cast<std::uint32_t>(tiles[1]);
	}

	ImGui::PopItemWidth();
	ImGui::Checkbox("collider for physics", &m_options.hasBody);

	bool isClosed = false;

	if (ImGui::Button("Create"))
	{
		if (EditorTerrain::Create(document, m_options, *m_ask))
			Show();

		isClosed = true;
	}

	ImGui::SameLine();

	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		isClosed = true;

	if (isClosed)
	{
		m_ask.reset();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}
