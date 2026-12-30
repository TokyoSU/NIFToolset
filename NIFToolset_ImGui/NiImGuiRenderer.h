#pragma once
// NiImGui on the device of a NiDX9Renderer: it follows the resets and the losses of the device by itself.
// In a frame of the renderer: after the scene is drawn, BeginFrame, the windows, EndFrame, then EndUsingRenderTargetGroup.
#include "NiImGui.h"
#include <NiDX9Renderer.h>

namespace NiImGui
{
	bool Create(NiDX9Renderer* pkRenderer, HWND hWnd, const std::string& kLayoutFile = {}, float fFontSize = 16.0f);
	// In place of Shutdown, before the renderer is deleted.
	void Shutdown(NiDX9Renderer* pkRenderer);
}
