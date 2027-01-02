// the window of materials
#include "EditorAssetTools.h"

#include "EditorMaterials.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>

namespace
{
	constexpr const char* removeName = "Delete a material which is used";

	std::string GetEnumLabel(const std::string& value)
	{
		if (value == "metalnessRoughness")
			return "Metalness and roughness";

		if (value == "specularGlossiness")
			return "Specular and glossiness";

		return value;
	}
}

void EditorAssetTools::DrawMaterials()
{
	if (std::exchange(m_isMaterialShown, false))
		ImGui::SetNextWindowFocus();

	const EditorDocument& document = m_host.document();

	if (ImGui::Begin(materialsName, nullptr, ImGuiWindowFlags_NoFocusOnAppearing))
	{
		// counting the users passes over all entities
		if (m_materialsRevision != document.GetRevision())
		{
			m_materials = MaterialAccess::GetMaterials(document.GetScene());
			m_materialsRevision = document.GetRevision();
		}

		const std::vector<MaterialAccess::Info>& materials = m_materials;

		DrawMaterialList(materials);

		const auto chosen = std::ranges::find(materials, m_material, &MaterialAccess::Info::name);

		ImGui::Separator();

		if (chosen != materials.end())
		{
			if (ImGui::BeginChild("fields"))
				DrawMaterialFields(*chosen);

			ImGui::EndChild();
		}
		else
			ImGui::TextDisabled("Choose a material. Drag one onto an object to give it to the mesh under the mouse");

		DrawRemoveQuestion(materials);
	}

	ImGui::End();
}

void EditorAssetTools::DrawMaterialList(const std::vector<MaterialAccess::Info>& materials)
{
	const auto chosen = std::ranges::find(materials, m_material, &MaterialAccess::Info::name);
	const bool isChosen = chosen != materials.end();
	const bool isOfScene = isChosen && chosen->origin == MaterialAccess::Origin::Scene;

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##search", "Search", &m_materialSearch);

	if (ImGui::SmallButton("Add"))
		Change([this]()
			{
				if (const std::string name = EditorMaterials::Add(m_host.document()); !name.empty())
					ShowMaterial(name);
			});

	ImGui::SameLine();
	ImGui::BeginDisabled(!isChosen);

	if (ImGui::SmallButton("Duplicate"))
		Change([this, name = m_material]()
			{
				if (const std::string copy = EditorMaterials::Duplicate(m_host.document(), name); !copy.empty())
					ShowMaterial(copy);
			});

	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!isOfScene);

	if (ImGui::SmallButton("Rename"))
	{
		m_isRenaming = true;
		m_isRenameNew = true;
		m_rename = m_material;
	}

	ImGui::SameLine();

	if (ImGui::SmallButton("Delete"))
	{
		if (chosen->userCount == 0)
			Change([this, name = m_material]() { EditorMaterials::Remove(m_host.document(), name); });
		else
		{
			m_removed = m_material;
			m_replacement.clear();
		}
	}

	ImGui::EndDisabled();
	ImGui::BeginDisabled(!isChosen || chosen->userCount == 0);

	if (ImGui::SmallButton("Select users"))
		Change([this, name = m_material]()
			{
				std::vector<std::uint64_t> ids = EditorMaterials::GetUserIds(m_host.document(), name);
				const std::optional<std::uint64_t> first = ids.empty() ? std::nullopt : std::optional(ids.front());
				m_host.document().SetSelection(std::move(ids));

				if (first)
					m_host.reveal(*first);
			});

	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!isChosen || m_host.document().GetSelection().empty());

	if (ImGui::SmallButton("Apply to selection"))
		Change([this, name = m_material]()
			{
				EditorDocument& document = m_host.document();
				std::vector<std::uint64_t> ids;

				for (const Entity entity : document.GetSelectedEntities())
					for (const std::uint64_t id : EditorMaterials::GetDressed(document, entity))
						ids.push_back(id);

				EditorMaterials::Assign(document, ids, std::nullopt, name);
			});

	ImGui::EndDisabled();

	// dragged larger or smaller at its lower border
	if (ImGui::BeginChild("list", ImVec2(0.0f, 8.0f * ImGui::GetTextLineHeightWithSpacing()), ImGuiChildFlags_ResizeY))
		for (const MaterialAccess::Info& material : materials)
		{
			const std::string label = EditorMaterials::GetLabel(material.name);

			// models bring materials which none of their meshes has
			if (material.origin == MaterialAccess::Origin::Model && material.userCount == 0)
				continue;

			if (!m_materialSearch.empty() && !ContainsText(label, m_materialSearch))
				continue;

			ImGui::PushID(material.name.c_str());

			const std::string text = std::format("{}  ({} used){}", label, material.userCount,
				material.origin == MaterialAccess::Origin::Model ? "  of a model" : "");

			if (ImGui::Selectable(text.c_str(), material.name == m_material))
			{
				m_material = material.name;
				m_isRenaming = false;
				m_editedPath.clear();
			}

			if (ImGui::BeginDragDropSource())
			{
				const EditorAssets::Payload payload = EditorAssets::MakeMaterialPayload(material.name);
				ImGui::SetDragDropPayload(dragType, &payload, sizeof(payload));
				ImGui::TextUnformatted(label.c_str());
				ImGui::EndDragDropSource();
			}

			ImGui::PopID();
		}

	ImGui::EndChild();
}

void EditorAssetTools::DrawMaterialFields(const MaterialAccess::Info& material)
{
	const std::string& name = material.name;

	if (m_isRenaming)
	{
		if (std::exchange(m_isRenameNew, false))
			ImGui::SetKeyboardFocusHere();

		if (ImGui::InputText("##rename", &m_rename, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
		{
			Change([this, name, newName = m_rename]()
				{
					if (EditorMaterials::Rename(m_host.document(), name, newName))
						m_material = newName;
				});

			m_isRenaming = false;
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_Escape))
			m_isRenaming = false;
	}
	else
		ImGui::TextUnformatted(EditorMaterials::GetLabel(name).c_str());

	const bool isOfModel = material.origin == MaterialAccess::Origin::Model;

	if (isOfModel)
	{
		ImGui::TextWrapped("It comes with its model and is not saved with the scene.");

		if (ImGui::Button("Change it (makes one of the scene)"))
			Change([this, name]()
				{
					if (const std::string copy = EditorMaterials::MakeOfScene(m_host.document(), name); !copy.empty())
						ShowMaterial(copy);
				});
	}

	std::vector<MaterialAccess::Field> fields;

	try
	{
		fields = MaterialAccess::GetFields(m_host.document().GetScene(), name);
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		ImGui::TextWrapped("%s", exception.GetErrorString().c_str());
		return;
	}

	ImGui::BeginDisabled(isOfModel);

	if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_Resizable))
	{
		ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.4f);
		ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.6f);

		std::optional<unsigned int> closedBelow;

		for (const MaterialAccess::Field& field : fields)
		{
			if (closedBelow && field.depth > *closedBelow)
				continue;

			closedBelow.reset();

			const std::string label = EditorMaterials::GetFieldLabel(field.path, field.name);

			ImGui::PushID(field.path.c_str());
			ImGui::TableNextRow();
			ImGui::TableNextColumn();

			const float indent = ImGui::GetStyle().IndentSpacing * static_cast<float>(field.depth);

			if (indent > 0.0f)
				ImGui::Indent(indent);

			if (field.value.kind == ValueKind::Struct)
			{
				if (!ImGui::TreeNodeEx(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAllColumns))
					closedBelow = field.depth;

				ImGui::TableNextColumn();
			}
			else
			{
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(label.c_str());
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				DrawMaterialField(name, field);
			}

			if (indent > 0.0f)
				ImGui::Unindent(indent);

			ImGui::PopID();
		}

		ImGui::EndTable();
	}

	ImGui::EndDisabled();
}

void EditorAssetTools::DrawMaterialField(const std::string& material, const MaterialAccess::Field& field)
{
	const std::string& path = field.path;

	// changes while the mouse is held are one step
	const auto set = [&](DynamicValue value, bool isDragged = false)
		{
			const std::uint64_t key = isDragged ? (std::hash<std::string>()(material + '\n' + path) ^ (m_gesture << 1)) | 1 : 0;

			Change([this, material, path, value = std::move(value), key]() { EditorMaterials::Set(m_host.document(), material, path, value, key); });
		};

	switch (field.value.kind)
	{
		case ValueKind::Bool:
		{
			bool value = field.value.integer != 0;

			if (ImGui::Checkbox("##value", &value))
				set(DynamicValue::Make(value));
			break;
		}

		case ValueKind::Float:
		{
			float value = field.value.Get<float>().value_or(0.0f);

			if (ImGui::SliderFloat("##value", &value, static_cast<float>(field.minimum.value_or(0.0)),
				static_cast<float>(field.maximum.value_or(1.0)), "%.2f", ImGuiSliderFlags_AlwaysClamp))
				set(DynamicValue::Make(value), true);
			break;
		}

		case ValueKind::Float3:
		{
			DirectX::XMFLOAT3 value = field.value.Get<DirectX::XMFLOAT3>().value_or(DirectX::XMFLOAT3());

			if (ImGui::ColorEdit3("##value", &value.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
				set(DynamicValue::Make(DirectX::XMFLOAT3((std::max)(value.x, 0.0f), (std::max)(value.y, 0.0f), (std::max)(value.z, 0.0f))), true);
			break;
		}

		case ValueKind::Float4:
		{
			DirectX::XMFLOAT4 value = field.value.Get<DirectX::XMFLOAT4>().value_or(DirectX::XMFLOAT4());

			if (ImGui::DragFloat4("##value", &value.x, 0.01f))
				set(DynamicValue::Make(value), true);
			break;
		}

		case ValueKind::Enum:
			if (ImGui::BeginCombo("##value", GetEnumLabel(field.value.text).c_str()))
			{
				for (const std::string& value : field.enumValues)
					if (ImGui::Selectable(GetEnumLabel(value).c_str(), value == field.value.text))
						set(DynamicValue::MakeEnum(value));

				ImGui::EndCombo();
			}
			break;

		case ValueKind::String:
		{
			if (EditorMaterials::IsTextureField(path))
			{
				DrawTextureField(material, field);
				break;
			}

			std::string current = field.value.text;
			const std::string key = material + '\n' + path;
			std::string& text = m_editedPath == key ? m_editedText : current;

			ImGui::InputText("##value", &text);

			if (ImGui::IsItemActivated())
			{
				m_editedPath = key;
				m_editedText = current;
			}

			if (ImGui::IsItemDeactivatedAfterEdit())
				set(DynamicValue::Make(m_editedText));

			if (ImGui::IsItemDeactivated())
				m_editedPath.clear();
			break;
		}

		default:
			break;
	}
}

void EditorAssetTools::DrawTextureField(const std::string& material, const MaterialAccess::Field& field)
{
	const std::string& path = field.path;
	const std::string& current = field.value.text;
	const bool isAnySetting = path.starts_with("shader.");
	const AssetSettings wanted = EditorMaterials::GetMapSettings(path);
	const float side = ImGui::GetFrameHeight();

	const std::span<const AssetInfo> assets = m_host.assets();
	const auto shown = std::ranges::find_if(assets, [&](const AssetInfo& asset)
		{
			return asset.type == AssetType::Texture && GetAssetPathKey(asset.path) == GetAssetPathKey(current);
		});

	if (shown != assets.end())
		DrawPicture(*shown, side);
	else
		ImGui::Dummy(ImVec2(side, side));

	ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
	ImGui::SetNextItemWidth(-FLT_MIN);

	const std::string preview = current.empty() ? "None" : current.substr(current.find_last_of('/') + 1);

	if (!ImGui::BeginCombo("##value", preview.c_str(), ImGuiComboFlags_HeightLarge))
	{
		if (!current.empty() && ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", current.c_str());

		return;
	}

	if (ImGui::IsWindowAppearing())
	{
		m_pickerSearch.clear();
		ImGui::SetKeyboardFocusHere();
	}

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##search", "Search", &m_pickerSearch);

	const auto set = [&](const std::string& value)
		{
			Change([this, material, path, value]() { EditorMaterials::Set(m_host.document(), material, path, DynamicValue::Make(value)); });
		};

	if (ImGui::Selectable("None"))
		set({});

	for (const EditorAssets::Folder& folder : EditorAssets::Group(assets, m_pickerSearch, AssetType::Texture))
		for (const EditorAssets::Entry& entry : folder.entries)
		{
			const bool isImported = isAnySetting
				|| std::ranges::any_of(entry.variants, [&](const AssetInfo* asset) { return asset->settings == wanted; });

			ImGui::PushID(entry.path.c_str());

			const ImVec2 start = ImGui::GetCursorPos();
			const std::string label = isImported ? entry.path : entry.path + "  (is imported for this use first)";

			if (ImGui::Selectable("##pick", entry.path == current, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, side * 1.5f)))
			{
				if (isImported)
					set(entry.path);
				else
					Change([this, material, path, wanted, file = entry.path]()
						{
							Import(m_host.project().root, { file }, wanted, [this, material, path, file]()
								{
									EditorMaterials::Set(m_host.document(), material, path, DynamicValue::Make(file));
								});
						});
			}

			const bool isSeen = ImGui::IsItemVisible();
			ImGui::SetCursorPos(start);

			if (isSeen)
				DrawPicture(*entry.variants.front(), side * 1.5f);
			else
				ImGui::Dummy(ImVec2(side * 1.5f, side * 1.5f));

			ImGui::SameLine();
			ImGui::TextUnformatted(label.c_str());
			ImGui::PopID();
		}

	ImGui::EndCombo();
}

void EditorAssetTools::DrawRemoveQuestion(const std::vector<MaterialAccess::Info>& materials)
{
	if (!m_removed.empty() && !ImGui::IsPopupOpen(removeName))
		ImGui::OpenPopup(removeName);

	if (!ImGui::BeginPopupModal(removeName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	const auto removed = std::ranges::find(materials, m_removed, &MaterialAccess::Info::name);
	bool isClosed = removed == materials.end();

	if (!isClosed)
	{
		ImGui::Text("%s is used by %zu objects. Which material do they get?", EditorMaterials::GetLabel(m_removed).c_str(), removed->userCount);
		ImGui::SetNextItemWidth(320.0f);

		if (ImGui::BeginCombo("##replacement", m_replacement.empty() ? "Choose" : EditorMaterials::GetLabel(m_replacement).c_str()))
		{
			for (const MaterialAccess::Info& material : materials)
				if (material.name != m_removed && material.isSkinned == removed->isSkinned)
					if (ImGui::Selectable(EditorMaterials::GetLabel(material.name).c_str(), material.name == m_replacement))
						m_replacement = material.name;

			ImGui::EndCombo();
		}

		ImGui::BeginDisabled(m_replacement.empty());

		if (ImGui::Button("Delete"))
		{
			Change([this, name = m_removed, replacement = m_replacement]()
				{
					if (EditorMaterials::Remove(m_host.document(), name, replacement))
						m_material = replacement;
				});

			isClosed = true;
		}

		ImGui::EndDisabled();
		ImGui::SameLine();

		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
			isClosed = true;
	}

	if (isClosed)
	{
		m_removed.clear();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}
