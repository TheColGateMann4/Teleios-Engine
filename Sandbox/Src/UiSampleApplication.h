#pragma once
#include "Application.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

// a menu with settings, a HUD and an inventory with drag and drop over a small scene. "Sandbox.exe -ui"
// "-screen menu|settings|hud|inventory|list" starts with that screen, "-ui-scale <number>" sets the interface scale
class UiSampleApplication : public Application
{
public:
	UiSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

public:
	// numbers of the interface, for "-report"
	std::string GetReportDetails();

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private:
	struct Item
	{
		int kind = -1; // none
		int count = 0;
	};

	enum class Screen
	{
		Hud,
		Menu,
		Settings,
		Inventory,
		List
	};

private: // setup
	void CreateWorld();
	void CreateImages();
	void CreateModels();
	void CreateDocuments();
	void CreateInventory();

private: // update
	void Open(Screen screen);
	void FillSlot(size_t slot);
	void MoveItem(size_t from, size_t to);
	void UpdateHud(float deltaTime);
	void AddMessage();

private:
	std::vector<Entity> m_cubes;

	UiDataModel m_menuModel;
	UiDataModel m_hudModel;

	UiDocument m_menu;
	UiDocument m_hud;
	UiDocument m_inventory;
	UiDocument m_list;
	std::shared_ptr<UiVirtualList> m_rows;

	std::vector<Item> m_items; // of both containers
	std::vector<UiElement> m_slots; // same

	std::string m_startScreen;
	float m_scale = 1.0f;
	float m_time = 0.0f;
	float m_messageTime = 0.0f;
	unsigned int m_messageCount = 0;
	Screen m_screen = Screen::Hud;
};
