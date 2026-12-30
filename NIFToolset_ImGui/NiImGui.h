#pragma once
// Dear ImGui (docking) on Win32 and Direct3D 9, with what a tool needs around it: the fonts and the style, notifications
// that fade away and message boxes. This header asks nothing of Gamebryo, so a tool without a 3D scene can use it with its
// own device; NiImGuiRenderer.h makes it from a NiDX9Renderer.
//
// A frame: BeginFrame, the windows, EndFrame, all three between BeginScene and EndScene of the device.
#include "NiImGuiMessages.h"
#include <string>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN	// Gamebryo includes winsock2.h
#endif
#include <windows.h>

struct IDirect3DDevice9;

namespace NiImGui
{
	struct SDesc
	{
		HWND m_hWnd = nullptr;
		IDirect3DDevice9* m_pkDevice = nullptr;
		std::string m_kLayoutFile;		// where the places of the windows are kept; empty: nowhere
		float m_fFontSize = 16.0f;		// at 100 %, scaled by the DPI of the window
		bool m_bDocking = true;
	};

	bool Create(const SDesc& kDesc);
	void Shutdown();
	bool IsCreated();

	// To call first in the window procedure. True: ImGui used the message, the program should ignore it.
	bool HandleMessage(HWND hWnd, UINT uiMessage, WPARAM wParam, LPARAM lParam);

	void BeginFrame();
	// Draws the notifications and the message box over the windows, then all of it on the device.
	void EndFrame();

	// Around IDirect3DDevice9::Reset.
	void OnBeforeReset();
	void OnAfterReset();
}
