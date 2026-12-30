#include "NiImGui.h"

#include <d3d9.h>
#include <imgui_impl_dx9.h>
#include <imgui_impl_win32.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT uiMessage, WPARAM wParam, LPARAM lParam);

namespace NiImGui
{
namespace
{
	bool g_bCreated = false;
	std::string g_kLayoutFile;

	std::string FontFile(const char* pcName)
	{
		char acWindows[MAX_PATH];
		const UINT uiLength = GetWindowsDirectoryA(acWindows, MAX_PATH);
		if (uiLength == 0 || uiLength >= MAX_PATH)
			return {};
		const std::string kPath = std::string(acWindows) + "\\Fonts\\" + pcName;
		return GetFileAttributesA(kPath.c_str()) == INVALID_FILE_ATTRIBUTES ? std::string() : kPath;
	}

	// The font of Windows, then one with the Chinese characters for what it lacks. The glyphs are made when they are used.
	void AddFonts(float fSize)
	{
		ImGuiIO& kIO = ImGui::GetIO();
		const std::string kMain = FontFile("segoeui.ttf");
		if (kMain.empty() || !kIO.Fonts->AddFontFromFileTTF(kMain.c_str(), fSize))
			kIO.Fonts->AddFontDefault();
		ImFontConfig kMerge;
		kMerge.MergeMode = true;
		for (const char* pcName : {"msjh.ttc", "msyh.ttc", "seguisym.ttf"})
		{
			const std::string kPath = FontFile(pcName);
			if (!kPath.empty())
				kIO.Fonts->AddFontFromFileTTF(kPath.c_str(), fSize, &kMerge);
		}
	}

	void SetStyle(float fScale)
	{
		ImGui::StyleColorsDark();
		ImGuiStyle& kStyle = ImGui::GetStyle();
		kStyle.WindowRounding = 4.0f;
		kStyle.ChildRounding = 4.0f;
		kStyle.FrameRounding = 3.0f;
		kStyle.PopupRounding = 4.0f;
		kStyle.GrabRounding = 3.0f;
		kStyle.TabRounding = 3.0f;
		kStyle.FramePadding = ImVec2(8.0f, 4.0f);
		kStyle.ItemSpacing = ImVec2(8.0f, 5.0f);
		kStyle.WindowBorderSize = 1.0f;
		ImVec4* pkColors = kStyle.Colors;
		pkColors[ImGuiCol_WindowBg] = ImVec4(0.105f, 0.110f, 0.125f, 1.0f);
		pkColors[ImGuiCol_PopupBg] = ImVec4(0.125f, 0.130f, 0.150f, 1.0f);
		pkColors[ImGuiCol_FrameBg] = ImVec4(0.170f, 0.180f, 0.210f, 1.0f);
		pkColors[ImGuiCol_TitleBg] = ImVec4(0.080f, 0.085f, 0.095f, 1.0f);
		pkColors[ImGuiCol_TitleBgActive] = ImVec4(0.080f, 0.085f, 0.095f, 1.0f);
		pkColors[ImGuiCol_MenuBarBg] = ImVec4(0.080f, 0.085f, 0.095f, 1.0f);
		kStyle.ScaleAllSizes(fScale);
		kStyle.FontScaleDpi = fScale;
	}
}

bool Create(const SDesc& kDesc)
{
	if (g_bCreated || !kDesc.m_hWnd || !kDesc.m_pkDevice)
		return false;
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& kIO = ImGui::GetIO();
	kIO.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	if (kDesc.m_bDocking)
		kIO.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	g_kLayoutFile = kDesc.m_kLayoutFile;
	kIO.IniFilename = g_kLayoutFile.empty() ? nullptr : g_kLayoutFile.c_str();
	SetStyle(ImGui_ImplWin32_GetDpiScaleForHwnd(kDesc.m_hWnd));
	AddFonts(kDesc.m_fFontSize);
	if (!ImGui_ImplWin32_Init(kDesc.m_hWnd))
	{
		ImGui::DestroyContext();
		return false;
	}
	if (!ImGui_ImplDX9_Init(kDesc.m_pkDevice))
	{
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		return false;
	}
	g_bCreated = true;
	return true;
}

void Shutdown()
{
	if (!g_bCreated)
		return;
	g_bCreated = false;
	ImGui_ImplDX9_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
	ClearMessages();
}

bool IsCreated()
{
	return g_bCreated;
}

bool HandleMessage(HWND hWnd, UINT uiMessage, WPARAM wParam, LPARAM lParam)
{
	if (!g_bCreated)
		return false;
	if (ImGui_ImplWin32_WndProcHandler(hWnd, uiMessage, wParam, lParam))
		return true;
	const ImGuiIO& kIO = ImGui::GetIO();
	if (uiMessage >= WM_MOUSEFIRST && uiMessage <= WM_MOUSELAST)
		return kIO.WantCaptureMouse;
	if (uiMessage == WM_KEYDOWN || uiMessage == WM_KEYUP || uiMessage == WM_CHAR)
		return kIO.WantCaptureKeyboard;
	return false;
}

void BeginFrame()
{
	ImGui_ImplDX9_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
}

void EndFrame()
{
	DrawMessages();
	ImGui::Render();
	ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
}

void OnBeforeReset()
{
	if (g_bCreated)
		ImGui_ImplDX9_InvalidateDeviceObjects();
}

void OnAfterReset()
{
	if (g_bCreated)
		ImGui_ImplDX9_CreateDeviceObjects();
}
}
