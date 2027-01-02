#include "ImguiLayer.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/Pipeline.h"
#include "ImguiManager.h"

#include "Macros/ErrorMacros.h"

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>

#include <bitset>

void ImguiLayer::Initialize(Graphics& graphics)
{
	m_imguiManager = graphics.GetImguiManager();
}

void ImguiLayer::Render()
{
	ImGui::Render();
}

void ImguiLayer::GetImguiCommands(Graphics& graphics, ID3D12GraphicsCommandList* pDirectCommandList)
{
	ID3D12DescriptorHeap* imguiHeaps[] = { graphics.GetImguiManager()->GetDescriptorHeap() };
	THROW_INFO_ERROR(pDirectCommandList->SetDescriptorHeaps(_countof(imguiHeaps), imguiHeaps));

	ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), pDirectCommandList);

	ID3D12DescriptorHeap* engineHeaps[] = { graphics.GetDescriptorHeap().Get() };
	THROW_INFO_ERROR(pDirectCommandList->SetDescriptorHeaps(_countof(engineHeaps), engineHeaps));
}

void ImguiLayer::Draw(Graphics& graphics, CommandList* commandList)
{
	GetImguiCommands(graphics, commandList->Get());
}

void ImguiLayer::ToggleCaptureInput(bool captureInput)
{
	m_isInputCaptured = captureInput;

	ApplySettings();
}

void ImguiLayer::ApplySettings()
{
	// ImGui is only there after the scene was initialized
	if (ImGui::GetCurrentContext() == nullptr)
		return;

	ImGuiIO& io = ImGui::GetIO();

	// ImGui keeps the pointer, and is destroyed before this layer
	if (!m_iniFile.empty())
		io.IniFilename = m_iniFile.c_str();

	const int inputFlags = ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;

	if (m_isInputCaptured)
		io.ConfigFlags &= ~inputFlags;
	else
		io.ConfigFlags |= inputFlags;

	if (m_isDockingEnabled)
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	else
		io.ConfigFlags &= ~ImGuiConfigFlags_DockingEnable;
}


void ImguiLayer::ToggleVisibility(bool newVisibility)
{
	m_isVisible = newVisibility;
}

void ImguiLayer::ToggleDemoVisibility(bool newDemoVisibility)
{
	m_isDemoVisible = newDemoVisibility;
}

void ImguiLayer::SetPostedInput(bool isPosted)
{
	ImguiManager::SetPostedInput(isPosted);
}

void ImguiLayer::SetIniFile(std::string path)
{
	m_iniFile = std::move(path);
}

void ImguiLayer::SetDocking(bool isEnabled)
{
	// applied before the next frame: a layout of imgui.ini is lost if the first one starts without it
	m_isDockingEnabled = isEnabled;
}

bool ImguiLayer::IsDockingEnabled() const
{
	return m_isDockingEnabled;
}

unsigned int ImguiLayer::DrawDockSpace()
{
	// enabled during this frame, it starts with the next one
	if ((ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable) == 0)
	{
		m_dockSpaceId = 0;
		return 0;
	}

	// while hidden it is only kept, otherwise windows would lose their places
	ImGuiDockNodeFlags flags = ImGuiDockNodeFlags_PassthruCentralNode;

	if (!m_isVisible)
		flags |= ImGuiDockNodeFlags_KeepAliveOnly;

	m_dockSpaceId = ImGui::DockSpaceOverViewport(0, nullptr, flags);

	return m_dockSpaceId;
}

unsigned int ImguiLayer::GetDockSpaceId() const
{
	return m_dockSpaceId;
}

void ImguiLayer::DrawDemoWindow()
{
	if (!m_isVisible || !m_isDemoVisible)
		return;

	ImGui::ShowDemoWindow(&m_isDemoVisible);
}

bool ImguiLayer::IsDemoVisible() const
{
	return m_isDemoVisible;
}

bool ImguiLayer::IsVisible() const
{
	return m_isVisible;
}