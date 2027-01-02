// the part of the check which operates menus and dialogs with mouse messages posted to the window, so that the mouse of
// whoever runs it is not moved
#include "EditorCheck.h"

#include "EditorApplication.h"
#include "EditorObjects.h"
#include "EditorSceneSettings.h"

#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/PointLightComponent.h"

#include <imgui.h>
#include <imgui_internal.h> // the windows and the hovered item, to find where to click

#include <format>

namespace
{
	constexpr unsigned int framesAfterClick = 15;

	// whether the item under the mouse is the one with the label in the window, as menu items and buttons hash it
	bool IsHovered(const ImGuiWindow& window, const char* label)
	{
		// of the items which were drawn in this frame
		const ImGuiID hovered = ImGui::GetCurrentContext()->HoveredId;

		if (hovered == 0)
			return false;

		// any item
		if (*label == '\0')
			return true;

		for (const ImGuiID seed : { window.ID, ImHashStr("##MenuBar", 0, window.ID), ImHashStr("##menubar", 0, window.ID) })
		{
			const ImGuiID id = ImHashStr(label, 0, seed);

			if (hovered == id || hovered == ImHashStr("", 0, id))
				return true;
		}

		return false;
	}

	// the popup which is on top, or the first window whose name starts with the text
	ImGuiWindow* FindTarget(const std::string& name)
	{
		const ImGuiContext& context = *ImGui::GetCurrentContext();

		if (name.empty())
			return context.OpenPopupStack.empty() ? nullptr : context.OpenPopupStack.back().Window;

		for (ImGuiWindow* window : context.Windows)
			if (window->Active && std::string_view(window->Name).starts_with(name))
				return window;

		return nullptr;
	}
}

void EditorCheck::Do(std::function<void()> action)
{
	m_actions.push_back([action = std::move(action)]()
		{
			action();
			return true;
		});
}

void EditorCheck::Wait(unsigned int frames)
{
	m_actions.push_back([frames]() mutable { return frames-- == 0; });
}

void EditorCheck::Picture(const char* name)
{
	Wait(framesAfterClick);
	Do([this, name]() { TakePicture(name); });
	Wait(2);
}

void EditorCheck::Click(std::string windowName, std::string label)
{
	struct State
	{
		int x = 0;
		int y = 0;
		int frame = 0;
		int pressed = 0;
		// kept from the first frame on: a submenu which opens on the way would be the topmost popup then
		ImGuiWindow* target = nullptr;
	};

	Wait(framesAfterClick);

	m_actions.push_back([this, windowName = std::move(windowName), label = std::move(label), state = State()]() mutable
		{
			const HWND hWnd = m_application.window.GetHWnd();
			if (state.target == nullptr)
				state.target = FindTarget(windowName);

			ImGuiWindow* target = state.target;
			const auto point = [&]() { return MAKELPARAM(state.x, state.y); };

			if (state.pressed > 0)
			{
				if (state.pressed++ == 1)
				{
					PostMessageW(hWnd, WM_LBUTTONUP, ImguiLayer::postedMouseMark, point());
					return false;
				}

				return state.pressed > 4;
			}

			// where the mouse was sent in the last frame
			if (state.frame > 1 && target != nullptr && IsHovered(*target, label.c_str()))
			{
				PostMessageW(hWnd, WM_LBUTTONDOWN, MK_LBUTTON | ImguiLayer::postedMouseMark, point());
				state.pressed = 1;
				return false;
			}

			if (target == nullptr)
			{
				if (++state.frame < 60)
					return false;

				Expect(false, std::format("found the window of {}", label));
				return true;
			}

			// rows from the top, in each from the left
			const int left = static_cast<int>(target->Pos.x) + 14;
			const int right = static_cast<int>(target->Pos.x + target->Size.x);

			if (state.frame++ == 0)
			{
				state.x = left;
				state.y = static_cast<int>(target->Pos.y) + 6;
			}
			else if (state.frame > 2)
			{
				state.x += 45;

				if (state.x >= right)
				{
					state.x = left;
					state.y += 9;
				}
			}

			if (state.y >= static_cast<int>(target->Pos.y + target->Size.y))
			{
				Expect(false, std::format("found {} to click", label));
				return true;
			}

			PostMessageW(hWnd, WM_MOUSEMOVE, ImguiLayer::postedMouseMark, point());
			return false;
		});
}

void EditorCheck::PressKey(unsigned int key)
{
	Do([this, key]() { PostMessageW(m_application.window.GetHWnd(), WM_KEYDOWN, key, 0); });
	Wait(2);
	Do([this, key]() { PostMessageW(m_application.window.GetHWnd(), WM_KEYUP, key, static_cast<LPARAM>(0xC0000001u)); });
	Wait(framesAfterClick);
}

void EditorCheck::OperateMenus()
{
	const auto document = [this]() -> EditorDocument& { return *m_application.m_document; };

	// how many of the listed entities have the component
	const auto count = [this]<class T>(T*)
		{
			size_t result = 0;

			m_application.scene.GetRegistry().ForEach<T>([&](Entity entity, const T&)
				{
					if (m_application.m_document->IsListed(entity))
						result++;
				});

			return result;
		};

	Do([this]() { m_application.graphics.GetRenderer().GetImguiLayer().SetPostedInput(true); });
	PressKey(VK_ESCAPE);

	// the Create menu of the bar
	{
		const std::shared_ptr<size_t> before = std::make_shared<size_t>(0);

		Do([before, count]() { *before = count(static_cast<PointLightComponent*>(nullptr)); });
		Click("##MainMenuBar", "Create");
		Picture("create-menu.png");
		Click("", "Lights");
		Click("", "Point light");
		Wait(framesAfterClick);
		Do([this, before, count]()
			{
				Expect(count(static_cast<PointLightComponent*>(nullptr)) == *before + 1, "the Create menu made a point light");
			});
	}

	// the question about what an undo of a delete would lose
	{
		const std::shared_ptr<std::uint64_t> id = std::make_shared<std::uint64_t>(0);

		Do([this, id, document]()
			{
				*id = document().GetSelection().empty() ? 0 : document().GetSelection().front();
				m_application.m_deleteLosses = { "nothing, the check asks this by itself" };
			});
		Picture("delete-question.png");
		Click("Delete", "Delete anyway");
		Wait(framesAfterClick);
		Do([this, id, document]() { Expect(*id != 0 && document().Find(*id).IsNull(), "the question of the delete deletes"); });
	}

	// the question about what a save would lose
	{
		Do([this, document]()
			{
				const std::filesystem::path path = m_folder / "map.scene";

				Expect(document().Restore(path, path, { "a sound whose clip is gone" }), "opened the map as unsaved work");
				m_application.Save();
			});
		Picture("loss-question.png");
		Click("Saving loses", "Cancel");
		Do([this, document]()
			{
				Expect(!m_application.m_lossPath && !document().GetSaveLosses().empty() && document().IsModified(), "cancel saves nothing");
				m_application.Save();
			});
		Click("Saving loses", "Save anyway");
		Wait(framesAfterClick);
		Do([this, document]() { Expect(document().GetSaveLosses().empty() && !document().IsModified(), "save anyway saves"); });
	}

	// the picker of assets, through the menu
	{
		const std::shared_ptr<size_t> before = std::make_shared<size_t>(0);

		Do([before, count]() { *before = count(static_cast<ModelComponent*>(nullptr)); });
		Click("##MainMenuBar", "Create");
		Click("", "Assets");
		Click("", "Model...");
		Picture("asset-picker.png");
		// its first row
		Click("Choose an asset/assets", "");
		Wait(3 * framesAfterClick);
		Do([this, before, count]()
			{
				Expect(count(static_cast<ModelComponent*>(nullptr)) > *before, "the asset picker made a model");
			});
	}

	// what is offered at a start
	{
		Do([this]()
			{
				EditorRecovery recovery;
				recovery.copy = m_folder / "none.autosave";
				recovery.original = m_folder / "map.scene";
				recovery.time = std::filesystem::file_time_type::clock::now() - std::chrono::minutes(3);
				m_application.m_recoveries = { recovery };
			});
		Picture("recovery-question.png");
		Click("Unsaved work", "Later");
		Do([this]() { m_application.m_lastScene = m_folder / "map.scene"; });
		Picture("last-scene-question.png");
		Click("Last scene", "New scene");
		Wait(framesAfterClick);
		Do([this]() { Expect(m_application.m_recoveries.empty() && m_application.m_lastScene.empty(), "the start questions close"); });
	}

	Do([this]() { m_application.graphics.GetRenderer().GetImguiLayer().SetPostedInput(false); });
}

void EditorCheck::ShowPanels()
{
	// the endpoints and the settings, with one endpoint which is warned about
	Do([this]()
		{
			EditorDocument& document = *m_application.m_document;
			Scene& scene = m_application.scene;

			Expect(document.Open(m_folder / "map.scene"), "opened the map again");

			for (const Entity entity : scene.GetRootEntities())
				if (document.IsListed(entity) && scene.GetDisplayName(entity).starts_with("Spawn point"))
				{
					document.Select(scene.GetRegistry().Get<IdComponent>(entity).id);
					document.AddComponent("Endpoints");
					document.SetCount("Endpoints", "endpoints", 1);
					document.SetField("Endpoints", "endpoints[0].name", DynamicValue::Make(std::string("spawn")));
				}

			ImGui::SetWindowFocus(EditorEndpointsPanel::name);

			Expect(EditorSettingsAccess::Change(document, "environment.fog.enabled", DynamicValue::Make(true)), "switched the fog on");
		});
	// one frame later, each focus selects the tab of its side
	Wait(2);
	Do([]() { ImGui::SetWindowFocus(EditorSettingsPanel::name); });
	Picture("panels.png");
	Do([this]()
		{
			m_application.m_document->Undo();
			m_application.ViewAlong(EditorAxisView::Top);
			m_application.ChangeCameraSpeed(2.0f);
		});
	Picture("view-top.png");

	Do([this]()
		{
			m_application.m_document->New();
			m_application.m_speedShownFor = 0.0f;
		});
	Wait(framesAfterClick);
	Picture("new-scene.png");

	// a floor whose top is at height 0, which the grid lies on
	Do([this]()
		{
			EditorDocument& document = *m_application.m_document;

			Expect(EditorObjects::Create(document, "Box", { 0.0f, -0.1f, 0.0f }), "created a floor");

			EditorTransform floor;
			floor.id = document.GetSelection().front();
			floor.position = DirectX::XMFLOAT3{ 0.0f, -0.1f, 0.0f };
			floor.scale = DirectX::XMFLOAT3{ 24.0f, 0.2f, 24.0f };
			document.SetTransforms({ floor });
			document.ClearSelection();
		});
	Picture("grid-floor.png");
}
